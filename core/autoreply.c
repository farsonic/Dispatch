/* autoreply.c - see autoreply.h: Automatic Replies while Dispatch runs (RFC 3834)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdlib.h>
#include "autoreply.h"
#include "header.h"
#include "compose.h"
#include "smtp.h"
#include "junk.h"
#include "datetime.h"

static DnTime kv_time(const DnStore *s, const char *key)
{
  const char *v = dn_kv_get(&s->kv, key);
  DnTime t = 0;
  if (v && v[0] && dn_date_iso_parse(v, &t)) t = 0;
  return t;
}
int dn_autoreply_active(const DnStore *s, DnTime now)
{
  DnTime a, b;
  if (dn_kv_int(&s->kv, "autoreply.on", 0) != 1) return 0;
  a = kv_time(s, "autoreply.start"); b = kv_time(s, "autoreply.end");
  if (a && now < a) return 0;
  if (b && now >= b) return 0;
  return 1;
}
int dn_autoreply_set(DnStore *s, int on, const char *text, DnTime start, DnTime end)
{
  char iso[40];
  int was = dn_kv_int(&s->kv, "autoreply.on", 0) == 1, r = DN_OK;
  if (on && !was) r = dn_kv_set(&s->kv, "autoreply.sent", NULL);
  if (!r) r = dn_kv_set(&s->kv, "autoreply.on", on ? "1" : NULL);
  if (!r && text) r = dn_kv_set(&s->kv, "autoreply.text", text[0] ? text : NULL);
  if (!r) { if (start) dn_date_iso(start, iso); r = dn_kv_set(&s->kv, "autoreply.start", start ? iso : NULL); }
  if (!r) { if (end) dn_date_iso(end, iso); r = dn_kv_set(&s->kv, "autoreply.end", end ? iso : NULL); }
  dn_store_touch(s);
  return r;
}

/* the addresses in To and Cc include one of the owner's */
static int to_me(const DnStore *s, const DnFields *f)
{
  static const char *const names[] = { "To", "Cc" };
  int k, i, hit = 0;
  for (k = 0; k < 2 && !hit; k++) {
    char *v = dn_field_raw(f, names[k]);
    DnAddrList l = { NULL, 0 };
    if (!v) continue;
    if (!dn_addr_parse(v, strlen(v), &l)) for (i = 0; i < l.n && !hit; i++) hit = dn_junk_own(s, l.a[i].addr);
    dn_addrlist_free(&l);
    dn_free(v);
  }
  return hit;
}
static int has(const DnFields *f, const char *name) { return dn_field_find(f, name, 0) != NULL; }
/* the value of a field contains word (case ignored) */
static int field_has(const DnFields *f, const char *name, const char *word)
{
  char *v = dn_field_raw(f, name);
  int r = v && dn_casestr(v, word) != NULL;
  dn_free(v);
  return r;
}
static int robot(const char *addr)
{
  static const char *const local[] = { "mailer-daemon", "postmaster", "noreply", "no-reply", "no_reply", "donotreply", "do-not-reply",
                                       "listserv", "majordomo", "bounce", "bounces", NULL };
  const char *at = strrchr(addr, '@');
  size_t n = at ? (size_t)(at - addr) : strlen(addr);
  int i;
  for (i = 0; local[i]; i++) if (strlen(local[i]) == n && !dn_ncasecmp(addr, local[i], n)) return 1;
  if (n > 6 && !dn_ncasecmp(addr, "owner-", 6)) return 1;
  if (n > 8 && !dn_ncasecmp(addr + n - 8, "-request", 8)) return 1;
  return 0;
}
int dn_autoreply_wants(const DnStore *s, const char *raw, size_t n, char *sender, size_t cap)
{
  DnFields f;
  size_t body;
  int ok = 0;
  sender[0] = 0;
  memset(&f, 0, sizeof f);
  if (dn_fields_parse(raw, n, &f, &body)) return 0;
  do {
    char *v;
    DnAddrList l = { NULL, 0 };
    if ((v = dn_field_raw(&f, "Auto-Submitted"))) { int no = !dn_casecmp(v, "no"); dn_free(v); if (!no) break; }
    if (field_has(&f, "Precedence", "bulk") || field_has(&f, "Precedence", "list") || field_has(&f, "Precedence", "junk")) break;
    if (has(&f, "List-Id") || has(&f, "List-Unsubscribe") || has(&f, "List-Post")) break;
    if (field_has(&f, "X-Auto-Response-Suppress", "OOF") || field_has(&f, "X-Auto-Response-Suppress", "All")) break;
    if ((v = dn_field_raw(&f, "Return-Path"))) { int empty = !strcmp(v, "<>") || !v[0]; dn_free(v); if (empty) break; }
    if (!to_me(s, &f)) break;
    v = dn_field_raw(&f, "Reply-To");
    if (!v) v = dn_field_raw(&f, "From");
    if (!v) break;
    if (!dn_addr_parse(v, strlen(v), &l) && l.n == 1 && strchr(l.a[0].addr, '@') && strlen(l.a[0].addr) < cap
        && !robot(l.a[0].addr) && !dn_junk_own(s, l.a[0].addr) && dn_junk_verdict(s, l.a[0].addr) != DN_JUNK_BLOCKED) {
      strcpy(sender, l.a[0].addr);
      ok = 1;
    }
    /* the From too must be a person's, not a robot's, when the reply goes to Reply-To */
    dn_addrlist_free(&l);
    dn_free(v);
    if (ok && (v = dn_field_raw(&f, "From"))) {
      DnAddrList fl = { NULL, 0 };
      if (!dn_addr_parse(v, strlen(v), &fl) && fl.n && (robot(fl.a[0].addr) || dn_junk_own(s, fl.a[0].addr))) ok = 0;
      dn_addrlist_free(&fl);
      dn_free(v);
    }
  } while (0);
  dn_fields_free(&f);
  if (!ok) sender[0] = 0;
  return ok;
}

/* sender is on the list of those answered */
static int answered(const DnStore *s, const char *addr)
{
  const char *p = dn_kv_get(&s->kv, "autoreply.sent");
  size_t n = strlen(addr);
  while (p && *p) {
    const char *nl = strchr(p, '\n');
    size_t l = nl ? (size_t)(nl - p) : strlen(p);
    if (l == n && !dn_ncasecmp(p, addr, n)) return 1;
    p = nl ? nl + 1 : NULL;
  }
  return 0;
}
static int note_answered(DnStore *s, const char *addr)
{
  const char *old = dn_kv_get(&s->kv, "autoreply.sent");
  DnBuf b;
  int r, lines = 0;
  const char *p = old;
  dn_buf_init(&b);
  while (p && *p) { const char *nl = strchr(p, '\n'); lines++; p = nl ? nl + 1 : NULL; }
  p = old;
  /* the oldest forgotten when the list is full */
  while (p && *p && lines >= DN_AUTOREPLY_MAX) { const char *nl = strchr(p, '\n'); lines--; p = nl ? nl + 1 : NULL; }
  if (p && *p) { dn_buf_adds(&b, p); dn_buf_addc(&b, '\n'); }
  dn_buf_adds(&b, addr);
  if (b.oom) return DN_ENOMEM;
  r = dn_kv_set(&s->kv, "autoreply.sent", dn_buf_str(&b));
  dn_buf_free(&b);
  dn_store_touch(s);
  return r;
}

int dn_autoreply_run(DnStore *s, DnFolder *f, u32 after, DnTime now, int tzoff, int *queued)
{
  DnAccount *a;
  const char *text;
  u32 *ids;
  int i, n = 0, r = DN_OK, k;
  if (queued) *queued = 0;
  if (!f || f->kind != FK_INBOX || !dn_autoreply_active(s, now)) return DN_OK;
  if (!(a = dn_account_get(s, f->account)) || !a->address || !a->address[0] || !dn_folder_of_kind(s, a->id, FK_OUTBOX)) return DN_OK;
  text = dn_kv_get(&s->kv, "autoreply.text");
  if (!text || !text[0]) return DN_OK;
  if ((r = dn_folder_load(s, f))) return r;
  if (!f->nmsg) return DN_OK;
  if (!(ids = (u32 *)dn_alloc((size_t)f->nmsg * sizeof *ids))) return DN_ENOMEM;
  for (i = 0; i < f->nmsg; i++) if (f->msg[i].id > after && !(f->msg[i].flags & MF_GONE)) ids[n++] = f->msg[i].id;
  for (k = 0; k < n && !r; k++) {
    DnBuf raw;
    char who[300];
    dn_buf_init(&raw);
    if (dn_msg_get(f, ids[k]) && !dn_msg_read(s, f, ids[k], &raw) && dn_autoreply_wants(s, raw.p, raw.n, who, sizeof who) && !answered(s, who)) {
      DnCompose c;
      DnAddrList me = { NULL, 0 };
      DnBuf subj;
      u32 id;
      dn_compose_init(&c);
      dn_compose_set(&c.from.name, a->fullname ? a->fullname : "");
      dn_compose_set(&c.from.addr, a->address);
      dn_addrlist_add(&me, "", a->address);
      r = dn_compose_respond(&c, raw.p, raw.n, DN_REPLY, DN_QUOTE_HEADER, &me, tzoff);
      dn_addrlist_free(&me);
      if (!r) {
        /* to the sender alone, the owner's words only, "Automatic reply: " before the subject */
        dn_addrlist_free(&c.to); memset(&c.to, 0, sizeof c.to); dn_addrlist_add(&c.to, "", who);
        dn_addrlist_free(&c.cc); memset(&c.cc, 0, sizeof c.cc);
        dn_compose_set(&c.text, text);
        dn_buf_init(&subj);
        {
          const char *o = c.subject ? c.subject : "";
          if (!dn_ncasecmp(o, "RE: ", 4)) o += 4;
          dn_buf_adds(&subj, "Automatic reply: "); dn_buf_adds(&subj, o);
        }
        dn_compose_set(&c.subject, dn_buf_str(&subj));
        dn_buf_free(&subj);
        for (i = 0; i < c.natt; i++) { dn_free(c.att[i].name); dn_free(c.att[i].type); dn_free(c.att[i].data); dn_free(c.att[i].cid); }
        c.natt = 0;
        dn_kv_set(&c.extra, "Auto-Submitted", "auto-replied");
        dn_kv_set(&c.extra, "X-Auto-Response-Suppress", "All");
        c.date = now; c.tzoff = tzoff;
        r = dn_outbox_add(s, a->id, &c, &id);
        if (!r) r = note_answered(s, who);
        if (!r && queued) (*queued)++;
      }
      dn_compose_free(&c);
    }
    dn_buf_free(&raw);
  }
  dn_free(ids);
  return r;
}
