/* mailtools.c - see mailtools.h: removing an attachment, the mailbox saved as .mbox files
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "mailtools.h"
#include "mbox.h"
#include "charset.h"

int dn_mime_remove_part(const char *raw, size_t n, int part, DnBuf *out)
{
  DnMime m;
  int r;
  size_t a, b, x;
  if ((r = dn_mime_parse(raw, n, &m))) return r;
  if (part <= 0 || part >= m.np || m.p[part].parent < 0) { dn_mime_free(&m); return DN_EINVAL; }
  a = m.p[part].hoff;
  b = m.p[part].boff + m.p[part].blen;
  dn_mime_free(&m);
  if (a > n || b > n || b < a || !a) return DN_EFORMAT;
  /* back over the line end before the part's header, to the start of its "--boundary" line, and
     the line end before that, which belongs to the delimiter (RFC 2046) */
  x = a;
  if (x && raw[x - 1] == '\n') x--;
  if (x && raw[x - 1] == '\r') x--;
  while (x && raw[x - 1] != '\n') x--;
  if (x + 2 > n || raw[x] != '-' || raw[x + 1] != '-') return DN_EFORMAT;     /* not after a delimiter */
  if (x && raw[x - 1] == '\n') x--;
  if (x && raw[x - 1] == '\r') x--;
  dn_buf_add(out, raw, x);
  dn_buf_add(out, raw + b, n - b);
  return out->oom ? DN_ENOMEM : DN_OK;
}

char *dn_path_join(const char *dir, const char *name)
{
  DnBuf b;
  size_t n = strlen(dir);
  dn_buf_init(&b);
  dn_buf_adds(&b, dir);
  if (n && dir[n - 1] != ':' && dir[n - 1] != '/') dn_buf_addc(&b, '/');
  dn_buf_adds(&b, name);
  return b.oom ? NULL : dn_buf_take(&b);
}

static void add_clean(char *out, size_t cap, const char *s)
{
  size_t n = strlen(out);
  for (; s && *s && n + 1 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    out[n++] = (char)(c < 32 || strchr(":/\\*?\"<>|#", c) ? '_' : c);
  }
  out[n] = 0;
}
void dn_folder_file_name(const DnStore *s, const DnFolder *f, char *out, size_t cap)
{
  const DnFolder *chain[16];
  int n = 0, i;
  const DnAccount *a = dn_account_get(s, f->account);
  char buf[160];
  const DnFolder *p = f;
  buf[0] = 0;
  while (p && n < 16) { chain[n++] = p; p = p->parent ? dn_folder_get(s, p->parent) : NULL; }
  if (a && a->name) { add_clean(buf, sizeof buf, a->name); add_clean(buf, sizeof buf, " - "); }
  for (i = n - 1; i >= 0; i--) {
    add_clean(buf, sizeof buf, chain[i]->name && chain[i]->name[0] ? chain[i]->name : dn_folder_kind_title(chain[i]->kind));
    if (i) add_clean(buf, sizeof buf, " - ");
  }
  {
    /* the Amiga's file names are Latin-1 */
    DnBuf l1;
    dn_buf_init(&l1);
    dn_utf8_to_latin1(buf, strlen(buf), &l1);
    if (!l1.oom) { strncpy(buf, dn_buf_str(&l1), sizeof buf - 1); buf[sizeof buf - 1] = 0; }
    dn_buf_free(&l1);
  }
  if (strlen(buf) > 94) buf[94] = 0;
  if (cap) { strncpy(out, buf, cap - 1); out[cap - 1] = 0; }
  if (strlen(out) + 6 <= cap) strcat(out, ".mbox");
}

int dn_mbox_export_all(DnStore *s, const char *dir, int *folders, int *messages)
{
  int i, r = DN_OK;
  if (folders) *folders = 0;
  if (messages) *messages = 0;
  for (i = 0; i < s->nfold && !r; i++) {
    DnFolder *f = s->fold[i];
    char nm[128], *path;
    int count = 0, k;
    if (f->kind == FK_SEARCH || (f->fflags & DN_FF_NOSELECT)) continue;
    dn_folder_file_name(s, f, nm, sizeof nm);
    /* two folders with one name (in two accounts named alike): a number after the second */
    for (k = 0; k < i; k++) {
      char other[128];
      if (s->fold[k]->kind == FK_SEARCH) continue;
      dn_folder_file_name(s, s->fold[k], other, sizeof other);
      if (!strcmp(other, nm)) { size_t l = strlen(nm); if (l > 5 && l + 8 < sizeof nm) snprintf(nm + l - 5, sizeof nm - (l - 5), " %d.mbox", i); break; }
    }
    if (!(path = dn_path_join(dir, nm))) return DN_ENOMEM;
    r = dn_mbox_export(s, f, path, &count);
    dn_free(path);
    if (!r) { if (folders) (*folders)++; if (messages) *messages += count; }
  }
  return r;
}
