/* fpane.c - see fpane.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdlib.h>
#include "fpane.h"
#include "../core/charset.h"
#include "cs_lang.h"

void fp_init(FpView *v) { memset(v, 0, sizeof *v); v->rowh = 18; }
void fp_free(FpView *v) { dn_free(v->row); memset(v, 0, sizeof *v); }

static int add(FpView *v, int kind, u32 id, int depth, int kids, int open)
{
  if (v->nrow == v->cap) {
    int cap = v->cap ? v->cap * 2 : 32;
    FpRow *n = (FpRow *)dn_realloc(v->row, (size_t)cap * sizeof *n);
    if (!n) return DN_ENOMEM;
    v->row = n; v->cap = cap;
  }
  v->row[v->nrow].kind = kind; v->row[v->nrow].id = id; v->row[v->nrow].depth = depth;
  v->row[v->nrow].kids = kids; v->row[v->nrow].open = open;
  v->nrow++;
  return DN_OK;
}
/* the order of the standard folders, as Outlook lists them */
static int kind_rank(int k)
{
  switch (k) {
  case FK_INBOX: return 0; case FK_DRAFTS: return 1; case FK_SENT: return 2; case FK_DELETED: return 3;
  case FK_ARCHIVE: return 4; case FK_JUNK: return 5; case FK_OUTBOX: return 6; case FK_SEARCH: return 8;
  }
  return 7;
}
static const DnStore *sort_store;
static int cmp_folders(const void *a, const void *b)
{
  const DnFolder *x = dn_folder_get(sort_store, *(const u32 *)a), *y = dn_folder_get(sort_store, *(const u32 *)b);
  int rx = kind_rank(x->kind), ry = kind_rank(y->kind);
  if (rx != ry) return rx - ry;
  {
    int c = dn_casecmp(x->name ? x->name : "", y->name ? y->name : "");
    if (c) return c;
  }
  return x->id < y->id ? -1 : x->id > y->id;
}
/* the children of parent in account acc, sorted, into out (at most max): how many */
static int children(const DnStore *s, u32 acc, u32 parent, u32 *out, int max)
{
  int i, n = 0;
  for (i = 0; i < s->nfold && n < max; i++)
    if (s->fold[i]->account == acc && s->fold[i]->parent == parent) out[n++] = s->fold[i]->id;
  sort_store = s;
  if (n > 1) qsort(out, (size_t)n, sizeof *out, cmp_folders);
  return n;
}
static int has_children(const DnStore *s, u32 acc, u32 id)
{
  int i;
  for (i = 0; i < s->nfold; i++) if (s->fold[i]->account == acc && s->fold[i]->parent == id) return 1;
  return 0;
}
#define MAXKIDS 512
static int tree(FpView *v, const DnStore *s, u32 acc, u32 parent, int depth)
{
  u32 *kids;
  int n, i, err = DN_OK;
  if (depth > 32) return DN_OK;                          /* (a loop in a damaged store) */
  if (!(kids = (u32 *)dn_alloc(MAXKIDS * sizeof *kids))) return DN_ENOMEM;
  n = children(s, acc, parent, kids, MAXKIDS);
  for (i = 0; i < n && !err; i++) {
    const DnFolder *f = dn_folder_get(s, kids[i]);
    int k = has_children(s, acc, f->id), open = k && (f->fflags & DN_FF_EXPANDED);
    err = add(v, FP_FOLDER, f->id, depth, k, open);
    if (!err && open) err = tree(v, s, acc, f->id, depth + 1);
  }
  dn_free(kids);
  return err;
}
static int acc_closed(const FpView *v, u32 id)
{
  int i;
  for (i = 0; i < v->nclosed; i++) if (v->closed_acc[i] == id) return 1;
  return 0;
}
int fp_build(FpView *v, const DnStore *s)
{
  int a, i, err = DN_OK, nfav = 0;
  v->nrow = 0;
  for (i = 0; i < s->nfold; i++) if (s->fold[i]->fflags & DN_FF_FAVORITE) nfav++;
  if (nfav) {
    if ((err = add(v, FP_FAVHEAD, 0, 0, 1, !v->fav_closed))) return err;
    if (!v->fav_closed) {
      /* favourites in the order of the account trees, deep ones too */
      u32 *all = (u32 *)dn_alloc((size_t)(s->nfold + 1) * sizeof *all);
      int na, k;
      if (!all) return DN_ENOMEM;
      na = fp_all_folders(s, all, s->nfold);
      for (k = 0, err = DN_OK; k < na && !err; k++) {
        const DnFolder *f = dn_folder_get(s, all[k]);
        if (f && (f->fflags & DN_FF_FAVORITE)) err = add(v, FP_FAV, f->id, 1, 0, 0);
      }
      dn_free(all);
      if (err) return err;
    }
  }
  for (a = 0; a < s->nacc; a++) {
    int closed = acc_closed(v, s->acc[a]->id);
    if ((err = add(v, FP_ACCOUNT, s->acc[a]->id, 0, 1, !closed))) return err;
    if (!closed && (err = tree(v, s, s->acc[a]->id, 0, 1))) return err;
  }
  return DN_OK;
}
int fp_toggle(FpView *v, DnStore *s, int r)
{
  FpRow *row;
  if (r < 0 || r >= v->nrow) return 0;
  row = &v->row[r];
  if (!row->kids) return 0;
  if (row->kind == FP_FAVHEAD) v->fav_closed = !v->fav_closed;
  else if (row->kind == FP_ACCOUNT) {
    int i;
    for (i = 0; i < v->nclosed; i++) if (v->closed_acc[i] == row->id) break;
    if (i < v->nclosed) v->closed_acc[i] = v->closed_acc[--v->nclosed];
    else if (v->nclosed < 16) v->closed_acc[v->nclosed++] = row->id;
  } else {
    DnFolder *f = dn_folder_get(s, row->id);
    if (!f) return 0;
    f->fflags ^= DN_FF_EXPANDED;
    dn_store_touch(s);
  }
  fp_build(v, s);
  return 1;
}
int fp_row_of_folder(const FpView *v, u32 folder)
{
  int r, fav = -1;
  for (r = 0; r < v->nrow; r++) {
    if (v->row[r].id != folder) continue;
    if (v->row[r].kind == FP_FOLDER) return r;
    if (v->row[r].kind == FP_FAV && fav < 0) fav = r;
  }
  return fav;
}
int fp_row_at(const FpView *v, long y)
{
  long r = v->rowh > 0 ? y / v->rowh : -1;
  return y < 0 || r >= v->nrow ? -1 : (int)r;
}
const char *fp_folder_title(const DnFolder *f, char *buf, int cap)
{
  const char *def = f->kind != FK_CUSTOM ? dn_folder_kind_title(f->kind) : NULL;
  if (def && (!f->name || !f->name[0] || !strcmp(f->name, def))) dn_strlcpy(buf, tr(def), (size_t)cap);
  else {
    DnBuf b;
    dn_buf_init(&b);
    dn_utf8_to_latin1(f->name ? f->name : "", f->name ? strlen(f->name) : 0, &b);
    dn_strlcpy(buf, dn_buf_str(&b), (size_t)cap);
    dn_buf_free(&b);
  }
  return buf;
}
u32 fp_count(const DnFolder *f) { return f->kind == FK_DRAFTS || f->kind == FK_OUTBOX ? f->total : f->unread; }
const char *fp_folder_path(const DnStore *s, const DnFolder *f, char *buf, int cap)
{
  const DnFolder *chain[16];
  int n = 0, i;
  char t[96];
  buf[0] = 0;
  while (f && n < 16) { chain[n++] = f; f = f->parent ? dn_folder_get(s, f->parent) : NULL; }
  for (i = n - 1; i >= 0; i--) {
    fp_folder_title(chain[i], t, sizeof t);
    if (buf[0]) dn_strlcpy(buf + strlen(buf), " > ", (size_t)cap - strlen(buf));
    dn_strlcpy(buf + strlen(buf), t, (size_t)cap - strlen(buf));
  }
  return buf;
}
static int walk(const DnStore *s, u32 acc, u32 parent, u32 *out, int n, int max, int depth)
{
  u32 kids[MAXKIDS / 4];
  int k, i;
  if (depth > 32) return n;
  k = children(s, acc, parent, kids, MAXKIDS / 4);
  for (i = 0; i < k && n < max; i++) { out[n++] = kids[i]; n = walk(s, acc, kids[i], out, n, max, depth + 1); }
  return n;
}
int fp_all_folders(const DnStore *s, u32 *out, int max)
{
  int a, n = 0;
  for (a = 0; a < s->nacc && n < max; a++) n = walk(s, s->acc[a]->id, 0, out, n, max, 0);
  return n;
}
