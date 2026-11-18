/* junk.c - see junk.h: the Safe and Blocked Senders lists, mail sorted by them as it comes
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "junk.h"
#include "imap.h"
#include "header.h"

#define MAXADDR 254

static const char *key_of(int list) { return list == DN_JUNK_SAFE ? "junk.safe" : "junk.blocked"; }

int dn_junk_entry(const char *text, char *out, size_t cap)
{
  size_t n, i, at = (size_t)-1;
  const char *p;
  if (!text || cap < 2) return DN_EINVAL;
  while (*text == ' ' || *text == '\t') text++;
  n = strlen(text);
  while (n && (text[n - 1] == ' ' || text[n - 1] == '\t' || text[n - 1] == '\r' || text[n - 1] == '\n')) n--;
  if (n >= 2 && text[0] == '<' && text[n - 1] == '>') { text++; n -= 2; }
  if (n >= 2 && text[0] == '*' && text[1] == '@') { text++; n--; }
  if (!n || n > MAXADDR || n + 2 > cap) return DN_EINVAL;
  for (p = text, i = 0; i < n; i++) {
    unsigned char c = (unsigned char)p[i];
    if (c <= ' ' || c == 127 || strchr("<>,;:\"()[]\\/?#", c)) return DN_EINVAL;
    if (c == '@') at = i;
  }
  i = 0;
  if (at == (size_t)-1) out[i++] = '@';                       /* "example.org": the domain */
  memcpy(out + i, text, n);
  out[i + n] = 0;
  for (p = out; *p; p++) out[p - out] = (char)dn_lower((unsigned char)*p);
  /* the domain: something with a dot or at least a label, no empty labels at its ends */
  {
    const char *d = strrchr(out, '@') + 1;
    size_t dl = strlen(d);
    if (!dl || d[0] == '.' || strstr(d, "..")) return DN_EINVAL;
    if (d[dl - 1] == '.') out[strlen(out) - 1] = 0;           /* a fully qualified name's dot */
    if (!d[0]) return DN_EINVAL;
  }
  return DN_OK;
}

/* the line of list text equal to e (an entry), or NULL */
static const char *find_line(const char *list, const char *e)
{
  size_t n = strlen(e);
  const char *p = list;
  while (p && *p) {
    const char *nl = strchr(p, '\n');
    size_t l = nl ? (size_t)(nl - p) : strlen(p);
    /* entries written by older versions may be untidy (no '@' before a domain, capitals) */
    if (l == n && !dn_ncasecmp(p, e, n)) return p;
    if (l + 1 == n && e[0] == '@' && !dn_ncasecmp(p, e + 1, l)) return p;
    p = nl ? nl + 1 : NULL;
  }
  return NULL;
}
static int on_list(const DnStore *s, int list, const char *addr_key, const char *dom_key)
{
  const char *l = dn_kv_get(&s->kv, key_of(list));
  if (!l || !l[0]) return 0;
  return find_line(l, addr_key) != NULL || find_line(l, dom_key) != NULL;
}
int dn_junk_verdict(const DnStore *s, const char *addr)
{
  char a[MAXADDR + 4], d[MAXADDR + 4];
  const char *at;
  if (!addr || !strchr(addr, '@') || dn_junk_entry(addr, a, sizeof a) || a[0] == '@') return DN_JUNK_NONE;
  at = strrchr(a, '@');
  strcpy(d, at);
  if (on_list(s, DN_JUNK_SAFE, a, d)) return DN_JUNK_SAFE;
  if (on_list(s, DN_JUNK_BLOCKED, a, d)) return DN_JUNK_BLOCKED;
  return DN_JUNK_NONE;
}
int dn_junk_own(const DnStore *s, const char *addr)
{
  int i;
  if (!addr || !addr[0]) return 0;
  for (i = 0; i < s->nacc; i++) if (s->acc[i]->address && s->acc[i]->address[0] && !dn_casecmp(s->acc[i]->address, addr)) return 1;
  return 0;
}
/* list without the line equal to e; DN_OK if one went, DN_ENOTFOUND */
static int take_off(DnStore *s, int list, const char *e)
{
  const char *l = dn_kv_get(&s->kv, key_of(list)), *p;
  DnBuf b;
  int gone = 0;
  if (!l) return DN_ENOTFOUND;
  dn_buf_init(&b);
  for (p = l; p && *p;) {
    const char *nl = strchr(p, '\n');
    size_t len = nl ? (size_t)(nl - p) : strlen(p);
    char tmp[MAXADDR + 4], k[MAXADDR + 4];
    int same = 0;
    if (len < sizeof tmp) { memcpy(tmp, p, len); tmp[len] = 0; same = !dn_junk_entry(tmp, k, sizeof k) && !strcmp(k, e); }
    if (same) gone = 1;
    else if (len) { if (b.n) dn_buf_addc(&b, '\n'); dn_buf_add(&b, p, len); }
    p = nl ? nl + 1 : NULL;
  }
  if (b.oom) return DN_ENOMEM;
  if (gone) { dn_kv_set(&s->kv, key_of(list), b.n ? dn_buf_str(&b) : NULL); dn_store_touch(s); }
  dn_buf_free(&b);
  return gone ? DN_OK : DN_ENOTFOUND;
}
int dn_junk_count(const DnStore *s, int list)
{
  const char *p = dn_kv_get(&s->kv, key_of(list));
  int n = 0;
  while (p && *p) { const char *nl = strchr(p, '\n'); if (nl != p) n++; p = nl ? nl + 1 : NULL; }
  return n;
}
int dn_junk_add(DnStore *s, int list, const char *text)
{
  char e[MAXADDR + 4];
  const char *l;
  DnBuf b;
  int r;
  if (list != DN_JUNK_SAFE && list != DN_JUNK_BLOCKED) return DN_EINVAL;
  if (dn_junk_entry(text, e, sizeof e)) return DN_EINVAL;
  if (list == DN_JUNK_BLOCKED && e[0] != '@' && dn_junk_own(s, e)) return DN_EINVAL;   /* your own mail isn't blocked */
  l = dn_kv_get(&s->kv, key_of(list));
  if (l && find_line(l, e)) { take_off(s, list == DN_JUNK_SAFE ? DN_JUNK_BLOCKED : DN_JUNK_SAFE, e); return DN_OK; }
  if (dn_junk_count(s, list) >= DN_JUNK_MAX) return DN_ELIMIT;
  r = take_off(s, list == DN_JUNK_SAFE ? DN_JUNK_BLOCKED : DN_JUNK_SAFE, e);
  if (r == DN_ENOMEM) return r;
  l = dn_kv_get(&s->kv, key_of(list));
  dn_buf_init(&b);
  if (l && l[0]) { dn_buf_adds(&b, l); dn_buf_addc(&b, '\n'); }
  dn_buf_adds(&b, e);
  if (b.oom) return DN_ENOMEM;
  r = dn_kv_set(&s->kv, key_of(list), dn_buf_str(&b));
  dn_buf_free(&b);
  dn_store_touch(s);
  return r;
}
int dn_junk_remove(DnStore *s, int list, const char *text)
{
  char e[MAXADDR + 4];
  if (dn_junk_entry(text, e, sizeof e)) return DN_ENOTFOUND;
  return take_off(s, list, e);
}
int dn_junk_sort(DnStore *s, DnFolder *f, u32 after, int *moved)
{
  DnFolder *junk;
  u32 *ids;
  int i, n = 0, r = DN_OK, k;
  if (moved) *moved = 0;
  if (!f || f->kind == FK_JUNK || f->kind == FK_SENT || f->kind == FK_DRAFTS || f->kind == FK_OUTBOX) return DN_OK;
  if (!dn_kv_get(&s->kv, "junk.blocked")) return DN_OK;
  if (!(junk = dn_folder_of_kind(s, f->account, FK_JUNK))) return DN_OK;
  if ((r = dn_folder_load(s, f))) return r;
  if (!f->nmsg) return DN_OK;
  if (!(ids = (u32 *)dn_alloc((size_t)f->nmsg * sizeof *ids))) return DN_ENOMEM;
  /* the ids first: moving changes the folder's array */
  for (i = 0; i < f->nmsg; i++) {
    DnMsg *m = &f->msg[i];
    if (m->id <= after || (m->flags & MF_GONE)) continue;
    if (dn_junk_own(s, m->from_addr)) continue;
    if (dn_junk_verdict(s, m->from_addr) == DN_JUNK_BLOCKED) ids[n++] = m->id;
  }
  for (k = 0; k < n && !r; k++) {
    if (!dn_msg_get(f, ids[k])) continue;
    r = dn_imap_folder_synced(s, f) ? dn_imap_move(s, f, ids[k], junk, NULL) : dn_msg_move(s, f, ids[k], junk, NULL);
    if (!r && moved) (*moved)++;
  }
  dn_free(ids);
  return r;
}
