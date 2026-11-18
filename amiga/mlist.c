/* mlist.c - see mlist.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "mlist.h"
#include "../core/datetime.h"
#include "../core/charset.h"
#include "cs_lang.h"

void ml_init(MlView *v)
{
  memset(v, 0, sizeof *v);
  v->sort = DN_SORT_DATE; v->descending = 1; v->grouped = 1; v->pinned_first = 1;
  v->h_msg = 36; v->h_child = 18; v->h_group = 18;
  v->focus = v->anchor = -1;
}
static void free_build(MlView *v)
{
  dn_free(v->conv); dn_free(v->cfirst); dn_free(v->cn); dn_free(v->cmember); dn_free(v->cunread);
  v->conv = v->cfirst = v->cn = v->cmember = v->cunread = NULL; v->ncv = 0;
}
void ml_free(MlView *v)
{
  free_build(v);
  dn_free(v->item); dn_free(v->group); dn_free(v->row); dn_free(v->y); dn_free(v->sel); dn_free(v->open);
  memset(v, 0, sizeof *v);
}
void ml_clear_sources(MlView *v) { v->nsrc = 0; }
int ml_add_source(MlView *v, DnMsg *msg, int n, u32 folder)
{
  if (v->nsrc >= ML_MAXSRC) return 0;
  v->src[v->nsrc].msg = msg; v->src[v->nsrc].n = n; v->src[v->nsrc].folder = folder;
  v->nsrc++;
  return 1;
}
u32 ml_folder_of(const MlView *v, const DnMsg *m)
{
  int i;
  for (i = 0; i < v->nsrc; i++) if (m >= v->src[i].msg && m < v->src[i].msg + v->src[i].n) return v->src[i].folder;
  return 0;
}

/* ---- filtering */
static int to_me(const MlView *v, const DnMsg *m)
{
  const char *p = v->me;
  if (!p || !*p || !m->rcpt) return 0;
  while (*p) {
    const char *e = strchr(p, ',');
    size_t n = e ? (size_t)(e - p) : strlen(p);
    while (n && *p == ' ') { p++; n--; }
    if (n && dn_memcasemem(m->rcpt, strlen(m->rcpt), p, n)) return 1;
    if (!e) break;
    p = e + 1;
  }
  return 0;
}
static int passes(const MlView *v, const DnMsg *m, u32 folder)
{
  if (m->flags & MF_GONE) return 0;
  if (m->snooze && m->snooze > v->now) return 0;
  switch (v->filter) {
  case ML_FILT_UNREAD: if (m->flags & MF_READ) return 0; break;
  case ML_FILT_FLAGGED: if (!(m->flags & MF_FLAGGED) || (m->flags & MF_COMPLETE)) return 0; break;
  case ML_FILT_ATTACH: if (!(m->flags & MF_ATTACH)) return 0; break;
  case ML_FILT_IMPORTANT: if (DN_MSG_IMP(m) != DN_IMP_HIGH) return 0; break;
  case ML_FILT_TOME: if (!to_me(v, m)) return 0; break;
  case ML_FILT_CATEGORIZED: if (!m->cats) return 0; break;
  }
  return !v->keep || v->keep(v->keep_ctx, m, folder);
}

/* ---- the open conversations and closed groups */
static DnHash conv_key(const MlView *v, int c)
{
  const DnMsg *m = v->item[v->cmember[v->cfirst[c]]];
  return dn_hash_zero(m->root) ? m->msgid : m->root;
}
static int find_open(const MlView *v, DnHash h)
{
  int i;
  for (i = 0; i < v->nopen; i++) if (dn_hash_eq(v->open[i], h)) return i;
  return -1;
}
int ml_is_open_conv(const MlView *v, int c) { return c >= 0 && c < v->ncv && find_open(v, conv_key(v, c)) >= 0; }
static int set_open(MlView *v, DnHash h, int open)
{
  int i = find_open(v, h);
  if (open && i < 0) {
    if (v->nopen == v->capopen) {
      int cap = v->capopen ? v->capopen * 2 : 16;
      DnHash *n = (DnHash *)dn_realloc(v->open, (size_t)cap * sizeof *n);
      if (!n) return DN_ENOMEM;
      v->open = n; v->capopen = cap;
    }
    v->open[v->nopen++] = h;
  } else if (!open && i >= 0) v->open[i] = v->open[--v->nopen];
  return DN_OK;
}
/* a group's text compared by hash (the text points into a folder's strings, which come and go) */
static int group_eq(const DnGroup *a, const DnGroup *b)
{
  if (a->kind != b->kind || a->arg != b->arg) return 0;
  if (a->kind == DN_GRP_TEXT) return (unsigned long)(size_t)a->text == (unsigned long)(size_t)b->text;
  return 1;
}
static DnGroup closed_key(const DnGroup *g)
{
  DnGroup k = *g;
  if (g->kind == DN_GRP_TEXT) {
    /* the text's hash in place of its pointer, case folded as dn_group_same compares */
    char buf[64];
    size_t i, n = g->text ? strlen(g->text) : 0;
    DnHash h;
    if (n > sizeof buf) n = sizeof buf;
    for (i = 0; i < n; i++) buf[i] = (char)dn_lower((unsigned char)g->text[i]);
    h = dn_hash(buf, n);
    k.text = (const char *)(size_t)(h.a ^ h.b);
  }
  return k;
}
static int is_closed(const MlView *v, const DnGroup *g)
{
  DnGroup k = closed_key(g);
  int i;
  for (i = 0; i < v->nclosed; i++) if (group_eq(&v->closed[i], &k)) return 1;
  return 0;
}
static void set_closed(MlView *v, const DnGroup *g, int closed)
{
  DnGroup k = closed_key(g);
  int i;
  for (i = 0; i < v->nclosed; i++) if (group_eq(&v->closed[i], &k)) break;
  if (closed && i == v->nclosed && v->nclosed < (int)(sizeof v->closed / sizeof v->closed[0])) v->closed[v->nclosed++] = k;
  else if (!closed && i < v->nclosed) v->closed[i] = v->closed[--v->nclosed];
}

/* ---- building */
static int grow(void **p, int *cap, int want, size_t size)
{
  void *n;
  int c;
  if (want <= *cap) return DN_OK;
  c = *cap ? *cap : 64;
  while (c < want) c *= 2;
  if (!(n = dn_realloc(*p, (size_t)c * size))) return DN_ENOMEM;
  *p = n; *cap = c;
  return DN_OK;
}
static int head_of(const MlView *v, int i) { return v->conv ? v->cmember[v->cfirst[v->conv[i]]] : i; }

int ml_rows(MlView *v)
{
  int i, r = 0, g = -1;
  DnGroup cur;
  long y = 0;
  DnMsg *focus = v->focus >= 0 && v->focus < v->nrow ? ml_row_msg(v, v->focus) : NULL;
  int focus_group = -1;
  if (v->focus >= 0 && v->focus < v->nrow && v->row[v->focus].kind == ML_GROUP) focus_group = v->row[v->focus].ref;
  /* rows: at most one per message plus one per group; groups at most one per message */
  if (grow((void **)&v->group, &v->capgroup, v->nitem + 1, sizeof *v->group)) return DN_ENOMEM;
  v->ngroup = 0;
  memset(&cur, 0, sizeof cur);
  for (i = 0; i < v->nitem; i++) {
    int c, k;
    MlGroup *gp = g >= 0 ? &v->group[g] : NULL;
    if (v->conv && head_of(v, i) != i) continue;          /* shown under its conversation's head */
    if (v->grouped) {
      DnGroup gg;
      dn_group_of(v->item[i], v->sort, v->pinned_first, v->now, v->tzoff, v->week_start, &gg);
      if (g < 0 || !dn_group_same(&gg, &cur)) {
        if (grow((void **)&v->row, &v->caprow, r + 2, sizeof *v->row)) return DN_ENOMEM;
        g = v->ngroup++;
        gp = &v->group[g];
        memset(gp, 0, sizeof *gp);
        gp->g = cur = gg; gp->first = r; gp->collapsed = is_closed(v, &gg);
        v->row[r].kind = ML_GROUP; v->row[r].flags = gp->collapsed ? 0 : ML_F_EXPANDED; v->row[r].depth = 0; v->row[r].ref = g;
        r++;
      }
      gp->count++;
      if (v->conv) gp->unread += v->cunread[v->conv[i]] ? 1 : 0;
      else if (!(v->item[i]->flags & MF_READ)) gp->unread++;
      if (gp->collapsed) continue;
    }
    c = v->conv ? v->conv[i] : -1;
    if (grow((void **)&v->row, &v->caprow, r + 1 + (c >= 0 ? v->cn[c] : 0), sizeof *v->row)) return DN_ENOMEM;
    v->row[r].kind = ML_MSG; v->row[r].flags = 0; v->row[r].depth = 0; v->row[r].ref = i;
    if (c >= 0 && v->cn[c] > 1) {
      int open = ml_is_open_conv(v, c);
      v->row[r].flags = (unsigned char)(ML_F_CONV | (open ? ML_F_EXPANDED : 0));
      r++;
      if (open)
        for (k = 1; k < v->cn[c]; k++) {
          v->row[r].kind = ML_CHILD; v->row[r].flags = k == v->cn[c] - 1 ? ML_F_LASTCHILD : 0;
          v->row[r].ref = v->cmember[v->cfirst[c] + k];
          v->row[r].depth = 1;
          r++;
        }
    } else r++;
  }
  v->nrow = r;
  {
    long *ny = (long *)dn_realloc(v->y, (size_t)(r + 1) * sizeof *ny);
    if (!ny) return DN_ENOMEM;
    v->y = ny;
  }
  for (i = 0; i < r; i++) {
    v->y[i] = y;
    y += v->row[i].kind == ML_GROUP ? v->h_group : v->row[i].kind == ML_CHILD ? v->h_child : v->h_msg;
  }
  v->y[r] = y;
  /* the focus back on its message (or heading) */
  v->focus = -1;
  if (focus) v->focus = ml_row_of_msg(v, focus);
  else if (focus_group >= 0 && focus_group < v->ngroup) v->focus = v->group[focus_group].first;
  if (v->anchor >= r) v->anchor = -1;
  return DN_OK;
}

static int cmp_ptr(const void *a, const void *b)
{
  size_t x = (size_t)*(DnMsg *const *)a, y = (size_t)*(DnMsg *const *)b;
  return x < y ? -1 : x > y;
}
int ml_build(MlView *v)
{
  int s, i, n = 0, total = 0, err;
  DnMsg **sel = NULL, *focus;
  int nsel = 0;
  DnThreads th;
  /* the selection and focus by message, to put back */
  focus = v->focus >= 0 && v->focus < v->nrow ? ml_row_msg(v, v->focus) : NULL;
  if (v->sel && v->nitem) {
    for (i = 0; i < v->nitem; i++) if (v->sel[i]) nsel++;
    if (nsel && !(sel = (DnMsg **)dn_alloc((size_t)nsel * sizeof *sel))) return DN_ENOMEM;
    nsel = 0;
    for (i = 0; i < v->nitem; i++) if (v->sel[i]) sel[nsel++] = v->item[i];
  }
  for (s = 0; s < v->nsrc; s++) total += v->src[s].n;
  if ((err = grow((void **)&v->item, &v->capitem, total + 1, sizeof *v->item))) { dn_free(sel); return err; }
  for (s = 0; s < v->nsrc; s++)
    for (i = 0; i < v->src[s].n; i++) {
      DnMsg *m = &v->src[s].msg[i];
      if (passes(v, m, v->src[s].folder)) v->item[n++] = m;
    }
  v->nitem = n;
  dn_sort(v->item, n, v->sort, v->descending, v->pinned_first);
  free_build(v);
  if (v->convs && n) {
    int c;
    if ((err = dn_thread(v->item, n, 1, &th))) { dn_free(sel); return err; }
    v->ncv = th.nconv;
    v->conv = th.conv; th.conv = NULL;
    v->cfirst = (int *)dn_calloc((size_t)v->ncv + 1, sizeof(int));
    v->cn = (int *)dn_calloc((size_t)v->ncv + 1, sizeof(int));
    v->cunread = (int *)dn_calloc((size_t)v->ncv + 1, sizeof(int));
    v->cmember = (int *)dn_alloc((size_t)n * sizeof(int));
    if (!v->cfirst || !v->cn || !v->cunread || !v->cmember) { dn_threads_free(&th); free_build(v); dn_free(sel); return DN_ENOMEM; }
    /* members in sorted order, so a conversation's head is its first message in the list's order */
    for (i = 0; i < n; i++) { v->cn[v->conv[i]]++; if (!(v->item[i]->flags & MF_READ)) v->cunread[v->conv[i]]++; }
    for (c = 1; c < v->ncv; c++) v->cfirst[c] = v->cfirst[c - 1] + v->cn[c - 1];
    for (c = 0; c < v->ncv; c++) v->cn[c] = 0;
    for (i = 0; i < n; i++) { c = v->conv[i]; v->cmember[v->cfirst[c] + v->cn[c]++] = i; }
    dn_threads_free(&th);
  }
  /* the selection again */
  {
    unsigned char *ns = (unsigned char *)dn_calloc((size_t)n + 1, 1);
    if (!ns) { dn_free(sel); return DN_ENOMEM; }
    dn_free(v->sel);
    v->sel = ns;
    if (nsel) {
      /* a pass over the list with a sorted lookup (select all of 10,000 stays quick) */
      qsort(sel, (size_t)nsel, sizeof *sel, cmp_ptr);
      for (i = 0; i < n; i++) if (bsearch(&v->item[i], sel, (size_t)nsel, sizeof *sel, cmp_ptr)) ns[i] = 1;
    }
  }
  dn_free(sel);
  v->focus = -1;
  v->nrow = 0;
  if ((err = ml_rows(v))) return err;
  if (focus) v->focus = ml_row_of_msg(v, focus);
  return DN_OK;
}

DnMsg *ml_row_msg(const MlView *v, int r)
{
  if (r < 0 || r >= v->nrow || v->row[r].kind == ML_GROUP) return NULL;
  return v->item[v->row[r].ref];
}
int ml_row_of_msg(const MlView *v, const DnMsg *m)
{
  int r;
  for (r = 0; r < v->nrow; r++) if (v->row[r].kind != ML_GROUP && v->item[v->row[r].ref] == m) return r;
  return -1;
}

long ml_height(const MlView *v) { return v->nrow && v->y ? v->y[v->nrow] : 0; }
long ml_row_y(const MlView *v, int r) { return r < 0 ? 0 : r >= v->nrow ? ml_height(v) : v->y[r]; }
int  ml_row_h(const MlView *v, int r) { return r < 0 || r >= v->nrow ? 0 : (int)(v->y[r + 1] - v->y[r]); }
int ml_row_at(const MlView *v, long y)
{
  int lo = 0, hi = v->nrow - 1;
  if (y < 0 || !v->nrow || y >= ml_height(v)) return -1;
  while (lo < hi) {
    int mid = (lo + hi + 1) / 2;
    if (v->y[mid] <= y) lo = mid; else hi = mid - 1;
  }
  return lo;
}
void ml_visible(const MlView *v, long top, long h, int *first, int *last)
{
  if (!v->nrow) { *first = 0; *last = -1; return; }
  *first = ml_row_at(v, top < 0 ? 0 : top);
  if (*first < 0) { *first = v->nrow; *last = v->nrow - 1; return; }
  *last = ml_row_at(v, top + h - 1);
  if (*last < 0) *last = v->nrow - 1;
}
long ml_scroll_to(const MlView *v, int r, long top, long h)
{
  long y0 = ml_row_y(v, r), y1 = y0 + ml_row_h(v, r);
  if (y0 < top) return y0;
  if (y1 > top + h) return y1 - h > 0 ? y1 - h : 0;
  return top;
}

int ml_toggle(MlView *v, int r)
{
  MlRow *row;
  if (r < 0 || r >= v->nrow) return 0;
  row = &v->row[r];
  if (row->kind == ML_GROUP) {
    set_closed(v, &v->group[row->ref].g, !v->group[row->ref].collapsed);
    v->focus = r;
  } else if (row->kind == ML_MSG && (row->flags & ML_F_CONV)) {
    int c = v->conv[row->ref];
    if (set_open(v, conv_key(v, c), !(row->flags & ML_F_EXPANDED))) return 0;
  } else return 0;
  ml_rows(v);
  return 1;
}
void ml_expand_all(MlView *v, int open)
{
  int g;
  if (open) v->nclosed = 0;
  else for (g = 0; g < v->ngroup; g++) set_closed(v, &v->group[g].g, 1);
  ml_rows(v);
}

/* ---- selection */
static void sel_row(MlView *v, int r, int on)
{
  int i, g;
  if (r < 0 || r >= v->nrow) return;
  if (v->row[r].kind != ML_GROUP) { v->sel[v->row[r].ref] = (unsigned char)on; return; }
  /* a heading: every message under it, shown or closed away */
  g = v->row[r].ref;
  for (i = 0; i < v->nitem; i++) {
    DnGroup gg;
    if (v->conv && head_of(v, i) != i) continue;
    dn_group_of(v->item[i], v->sort, v->pinned_first, v->now, v->tzoff, v->week_start, &gg);
    if (dn_group_same(&gg, &v->group[g].g)) v->sel[i] = (unsigned char)on;
  }
}
void ml_select_none(MlView *v) { if (v->sel) memset(v->sel, 0, (size_t)v->nitem); }
void ml_select(MlView *v, int r, int how)
{
  int a, b, k;
  if (r < 0 || r >= v->nrow) return;
  switch (how) {
  case ML_SEL_ONLY: ml_select_none(v); sel_row(v, r, 1); v->anchor = r; break;
  case ML_SEL_TOGGLE: sel_row(v, r, !ml_is_selected(v, r)); v->anchor = r; break;
  case ML_SEL_RANGE: case ML_SEL_ADDRANGE:
    if (how == ML_SEL_RANGE) ml_select_none(v);
    a = v->anchor >= 0 && v->anchor < v->nrow ? v->anchor : r;
    b = r;
    if (a > b) { k = a; a = b; b = k; }
    for (k = a; k <= b; k++) if (v->row[k].kind != ML_GROUP) sel_row(v, k, 1);
    if (v->anchor < 0) v->anchor = r;
    break;
  }
  v->focus = r;
}
void ml_select_all(MlView *v) { if (v->sel) memset(v->sel, 1, (size_t)v->nitem); }
int ml_is_selected(const MlView *v, int r)
{
  if (r < 0 || r >= v->nrow) return 0;
  if (v->row[r].kind == ML_GROUP) return 0;
  return v->sel[v->row[r].ref];
}
int ml_selected(const MlView *v, DnMsg **out, int max)
{
  int i, n = 0, r;
  unsigned char *shown = (unsigned char *)dn_calloc((size_t)v->nitem + 1, 1);
  /* rows first (in their order), then those selected but closed away (in the list's order) */
  for (r = 0; r < v->nrow; r++)
    if (v->row[r].kind != ML_GROUP) {
      if (shown) shown[v->row[r].ref] = 1;
      if (v->sel[v->row[r].ref]) { if (out && n < max) out[n] = v->item[v->row[r].ref]; n++; }
    }
  for (i = 0; i < v->nitem && shown; i++) {
    if (!v->sel[i] || shown[i]) continue;
    if (out && n < max) out[n] = v->item[i];
    n++;
  }
  dn_free(shown);
  return out && n > max ? max : n;
}
int ml_key(MlView *v, int key, int page, int extend)
{
  int f = v->focus, r;
  if (!v->nrow) return -1;
  switch (key) {
  case ML_KEY_UP: f = f <= 0 ? 0 : f - 1; break;
  case ML_KEY_DOWN: f = f < 0 ? 0 : f + 1 < v->nrow ? f + 1 : f; break;
  case ML_KEY_PGUP: f = f - (page > 1 ? page - 1 : 1); if (f < 0) f = 0; break;
  case ML_KEY_PGDN: f = (f < 0 ? 0 : f) + (page > 1 ? page - 1 : 1); if (f >= v->nrow) f = v->nrow - 1; break;
  case ML_KEY_HOME: f = 0; break;
  case ML_KEY_END: f = v->nrow - 1; break;
  case ML_KEY_LEFT:
    if (f < 0) return f;
    if (v->row[f].kind == ML_CHILD) { while (f > 0 && v->row[f].kind == ML_CHILD) f--; break; }
    if ((v->row[f].kind == ML_GROUP || (v->row[f].flags & ML_F_CONV)) && (v->row[f].flags & ML_F_EXPANDED)) { DnMsg *m = ml_row_msg(v, f); ml_toggle(v, f); f = m ? ml_row_of_msg(v, m) : v->focus; break; }
    if (v->row[f].kind == ML_MSG) for (r = f; r >= 0; r--) if (v->row[r].kind == ML_GROUP) { f = r; break; }
    break;
  case ML_KEY_RIGHT:
    if (f >= 0 && (v->row[f].kind == ML_GROUP || (v->row[f].flags & ML_F_CONV)) && !(v->row[f].flags & ML_F_EXPANDED)) {
      DnMsg *m = ml_row_msg(v, f);
      ml_toggle(v, f);
      f = m ? ml_row_of_msg(v, m) : v->focus;
    }
    break;
  }
  if (f < 0 || f >= v->nrow) return v->focus;
  if (extend) ml_select(v, f, ML_SEL_RANGE);
  else ml_select(v, f, ML_SEL_ONLY);
  return f;
}

/* ---- columns */
static const char *const coltitle[MLC_N] = { "", "", "", "From", "Subject", "Received", "Size", "Categories", "" };
static const int colsort[MLC_N] = { DN_SORT_IMPORTANCE, DN_SORT_READ, DN_SORT_ATTACH, DN_SORT_FROM, DN_SORT_SUBJECT, DN_SORT_DATE, DN_SORT_SIZE, DN_SORT_CATEGORY, DN_SORT_FLAG };
const char *ml_column_title(int c) { return c >= 0 && c < MLC_N ? coltitle[c] : ""; }
int ml_column_sort(int c) { return c >= 0 && c < MLC_N ? colsort[c] : -1; }
void ml_columns(int width, long (*textw)(void *ctx, const char *s), void *ctx, MlCols *c)
{
  int i, x, rest, wdate, wsize, wcats;
  char sample[32];
  memset(c, 0, sizeof *c);
  ml_format_date(dn_time_make(2026, 12, 28, 23, 58, 0, 0), dn_time_make(2027, 1, 30, 0, 0, 0, 0), 0, 1, sample);
  wdate = (int)textw(ctx, sample) + 10;
  if (wdate < (int)textw(ctx, tr("Received")) + 10) wdate = (int)textw(ctx, tr("Received")) + 10;
  wsize = (int)textw(ctx, "999 KB") + 10;
  if (wsize < (int)textw(ctx, tr("Size")) + 10) wsize = (int)textw(ctx, tr("Size")) + 10;
  wcats = (int)textw(ctx, tr("Categories")) + 10;
  c->w[MLC_IMP] = 10; c->w[MLC_ICON] = 18; c->w[MLC_ATTACH] = 12; c->w[MLC_FLAG] = 18;
  c->w[MLC_DATE] = wdate; c->w[MLC_SIZE] = wsize; c->w[MLC_CATS] = wcats;
  /* the text columns get what is left, From two fifths of it; narrow: categories go, then the size,
     then the importance column */
  for (;;) {
    rest = width - 4;
    for (i = 0; i < MLC_N; i++) if (i != MLC_FROM && i != MLC_SUBJECT) rest -= c->w[i];
    if (rest >= 200) break;
    if (c->w[MLC_CATS]) c->w[MLC_CATS] = 0;
    else if (c->w[MLC_SIZE]) c->w[MLC_SIZE] = 0;
    else if (c->w[MLC_IMP]) c->w[MLC_IMP] = 0;
    else break;
  }
  if (rest < 60) rest = 60;
  c->w[MLC_FROM] = rest * 2 / 5;
  c->w[MLC_SUBJECT] = rest - c->w[MLC_FROM];
  x = 2;
  for (i = 0; i < MLC_N; i++) { c->x[i] = x; x += c->w[i]; }
}

/* ---- dates and sizes */
static const char *const wdays[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static void day_text(const DnTm *tm, char *buf)
{
  /* German writes days with points, the others (and Outlook's English for most of the world) with slashes */
  if (cs_lang_current() == CS_LANG_DE) sprintf(buf, "%02d.%02d.%04d", tm->day, tm->month, tm->year);
  else sprintf(buf, "%02d/%02d/%04d", tm->day, tm->month, tm->year);
}
void ml_format_date(DnTime t, DnTime now, int tzoff, int week_start, char *buf)
{
  DnTm tm, nt;
  long day, today;
  if (!t) { strcpy(buf, ""); return; }
  dn_time_split(t, tzoff, &tm);
  dn_time_split(now, tzoff, &nt);
  day = dn_local_day(t, tzoff); today = dn_local_day(now, tzoff);
  if (day == today) sprintf(buf, "%02d:%02d", tm.hour, tm.min);
  else if (day < today && day >= today - ((nt.wday - week_start + 7) % 7)) sprintf(buf, "%s %02d:%02d", tr(wdays[tm.wday]), tm.hour, tm.min);
  else day_text(&tm, buf);
}
void ml_format_full_date(DnTime t, int tzoff, char *buf)
{
  DnTm tm;
  char d[16];
  if (!t) { strcpy(buf, ""); return; }
  dn_time_split(t, tzoff, &tm);
  day_text(&tm, d);
  sprintf(buf, "%s %s %02d:%02d", tr(wdays[tm.wday]), d, tm.hour, tm.min);
}
void ml_format_size(u32 b, char *buf)
{
  if (b < 1024) sprintf(buf, "%u B", b);
  else if (b < 1024u * 1024u) sprintf(buf, "%u KB", (b + 512) / 1024);
  else { u32 t = (u32)((b / 1024u * 10u + 512u) / 1024u); sprintf(buf, "%u.%u MB", t / 10, t % 10); }
}
