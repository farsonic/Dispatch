/* thread.c - see thread.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdlib.h>
#include "thread.h"
#include "summary.h"
#include "charset.h"
#include "datetime.h"

/* ---- a hash table from DnHash to a node of the union-find */
typedef struct { DnHash *k; int *v; u32 cap; int n; } Map;
static int map_init(Map *m, int want)
{
  u32 cap = 16;
  while (cap < (u32)want * 2 + 2) cap *= 2;
  m->k = (DnHash *)dn_calloc(cap, sizeof *m->k);
  m->v = (int *)dn_alloc(cap * sizeof *m->v);
  m->cap = cap;
  m->n = 0;
  return m->k && m->v ? DN_OK : DN_ENOMEM;
}
static void map_free(Map *m) { dn_free(m->k); dn_free(m->v); }
/* the slot for k: its value (-1 if new: then *slot is where it goes) */
static int map_get(Map *m, DnHash k, u32 *slot)
{
  u32 i = (k.a ^ (k.b * 0x9E3779B1u)) & (m->cap - 1);
  while (!dn_hash_zero(m->k[i])) {
    if (dn_hash_eq(m->k[i], k)) { *slot = i; return m->v[i]; }
    i = (i + 1) & (m->cap - 1);
  }
  *slot = i;
  return -1;
}

static int find(int *par, int x)
{
  int r = x;
  while (par[r] != r) r = par[r];
  while (par[x] != r) { int nx = par[x]; par[x] = r; x = nx; }
  return r;
}
static void unite(int *par, int a, int b)
{
  a = find(par, a);
  b = find(par, b);
  if (a != b) { if (a < b) par[b] = a; else par[a] = b; }
}

static int node(Map *m, int *nnodes, DnHash h)
{
  u32 slot;
  int v = map_get(m, h, &slot);
  if (v >= 0) return v;
  m->k[slot] = h;
  m->v[slot] = (*nnodes)++;
  m->n++;
  return m->v[slot];
}

typedef struct { const DnMsg *m; int conv; int idx; } Ent;
static DnTime when(const DnMsg *m) { return m->received ? m->received : m->date; }
static DnConv *sort_convs;
static int cmp_order(const void *a, const void *b)
{
  const Ent *x = (const Ent *)a, *y = (const Ent *)b;
  DnTime tx, ty;
  if (x->conv != y->conv) {
    DnTime lx = sort_convs[x->conv].latest, ly = sort_convs[y->conv].latest;
    if (lx != ly) return lx > ly ? -1 : 1;
    return x->conv - y->conv;
  }
  tx = x->m->date ? x->m->date : when(x->m);
  ty = y->m->date ? y->m->date : when(y->m);
  if (tx != ty) return tx < ty ? -1 : 1;
  return x->idx - y->idx;
}

int dn_thread(DnMsg *const *msgs, int n, int subject_merge, DnThreads *out)
{
  Map map, subj;
  int *par = NULL, *mnode = NULL, nnodes = 0, i, r = DN_ENOMEM, *rootconv = NULL;
  Ent *ent = NULL;
  memset(out, 0, sizeof *out);
  if (n <= 0) return DN_OK;
  memset(&subj, 0, sizeof subj);
  if (map_init(&map, n * 3) || (subject_merge && map_init(&subj, n))) goto done;
  par = (int *)dn_alloc((size_t)n * 3 * sizeof *par + sizeof *par);
  mnode = (int *)dn_alloc((size_t)n * sizeof *mnode);
  out->conv = (int *)dn_alloc((size_t)n * sizeof *out->conv);
  out->depth = (int *)dn_calloc((size_t)n, sizeof *out->depth);
  out->order = (int *)dn_alloc((size_t)n * sizeof *out->order);
  ent = (Ent *)dn_alloc((size_t)n * sizeof *ent);
  if (!par || !mnode || !out->conv || !out->depth || !out->order || !ent) goto done;
  for (i = 0; i < n * 3 + 1; i++) par[i] = i;
  /* each message's own id, the one it answers and its thread's first, all one set */
  for (i = 0; i < n; i++) {
    const DnMsg *m = msgs[i];
    DnHash own = m->msgid;
    if (dn_hash_zero(own)) { own.a = 0xFFFFFFFFu; own.b = (u32)i + 1; }   /* no Message-ID: a set of its own */
    mnode[i] = node(&map, &nnodes, own);
    if (!dn_hash_zero(m->parent)) unite(par, mnode[i], node(&map, &nnodes, m->parent));
    if (!dn_hash_zero(m->root)) unite(par, mnode[i], node(&map, &nnodes, m->root));
  }
  /* replies whose program left out the references: by subject */
  if (subject_merge) {
    for (i = 0; i < n; i++) {
      const DnMsg *m = msgs[i];
      const char *base = dn_subject_base(m->subject);
      DnBuf f;
      DnHash h;
      u32 slot;
      int v;
      if (!*base) continue;
      dn_buf_init(&f);
      dn_fold(base, strlen(base), &f);
      h = dn_hash(dn_buf_str(&f), f.n);
      dn_buf_free(&f);
      if (dn_hash_zero(h)) continue;
      v = map_get(&subj, h, &slot);
      if (v < 0) { subj.k[slot] = h; subj.v[slot] = i; continue; }
      /* only a reply without references joins; the first with that subject stays where it is */
      if (base != m->subject && dn_hash_zero(m->parent)) unite(par, mnode[i], mnode[v]);
    }
  }
  /* number the sets */
  if (!(rootconv = (int *)dn_alloc((size_t)nnodes * sizeof *rootconv))) goto done;
  for (i = 0; i < nnodes; i++) rootconv[i] = -1;
  for (i = 0; i < n; i++) {
    int root = find(par, mnode[i]);
    if (rootconv[root] < 0) rootconv[root] = out->nconv++;
    out->conv[i] = rootconv[root];
  }
  if (!(out->c = (DnConv *)dn_calloc((size_t)out->nconv, sizeof *out->c))) goto done;
  for (i = 0; i < n; i++) {
    DnConv *c = &out->c[out->conv[i]];
    const DnMsg *m = msgs[i];
    if (when(m) > c->latest) c->latest = when(m);
    c->n++;
    if (!(m->flags & MF_READ)) c->unread++;
    if ((m->flags & MF_FLAGGED) && !(m->flags & MF_COMPLETE)) c->flagged++;
    if (m->flags & MF_ATTACH) c->attach++;
    ent[i].m = m;
    ent[i].conv = out->conv[i];
    ent[i].idx = i;
  }
  sort_convs = out->c;
  qsort(ent, (size_t)n, sizeof *ent, cmp_order);
  /* conversations renumbered newest first, as the order now has them */
  {
    int *ren = (int *)dn_alloc((size_t)out->nconv * sizeof *ren), k = 0;
    DnConv *nc = (DnConv *)dn_calloc((size_t)out->nconv, sizeof *nc);
    if (!ren || !nc) { dn_free(ren); dn_free(nc); goto done; }
    for (i = 0; i < out->nconv; i++) ren[i] = -1;
    for (i = 0; i < n; i++) {
      int c = ent[i].conv;
      if (ren[c] < 0) { ren[c] = k; nc[k] = out->c[c]; nc[k].first = i; k++; }
      out->order[i] = ent[i].idx;
    }
    for (i = 0; i < n; i++) out->conv[i] = ren[out->conv[i]];
    dn_free(out->c);
    out->c = nc;
    dn_free(ren);
  }
  /* depth: one more than the message it answers, when that is here (in date order, so it has its own) */
  {
    Map ids;
    if (map_init(&ids, n)) goto done;
    for (i = 0; i < n; i++) {
      int mi = out->order[i];
      const DnMsg *m = msgs[mi];
      u32 slot;
      int p;
      if (!dn_hash_zero(m->parent) && (p = map_get(&ids, m->parent, &slot)) >= 0 && out->conv[p] == out->conv[mi])
        out->depth[mi] = out->depth[p] < 30 ? out->depth[p] + 1 : 30;
      if (!dn_hash_zero(m->msgid) && map_get(&ids, m->msgid, &slot) < 0) { ids.k[slot] = m->msgid; ids.v[slot] = mi; }
    }
    map_free(&ids);
  }
  r = DN_OK;
done:
  map_free(&map);
  if (subject_merge) map_free(&subj);
  dn_free(par); dn_free(mnode); dn_free(ent); dn_free(rootconv);
  if (r) dn_threads_free(out);
  return r;
}

void dn_threads_free(DnThreads *t)
{
  dn_free(t->conv); dn_free(t->depth); dn_free(t->order); dn_free(t->c);
  memset(t, 0, sizeof *t);
}

/* ---- sorting */
static int skey, sdesc, spin;
static int cmp_text(const char *a, const char *b)
{
  /* case ignored, accents too for the Latin letters */
  DnBuf x, y;
  int c;
  dn_buf_init(&x);
  dn_buf_init(&y);
  dn_fold(a, strlen(a), &x);
  dn_fold(b, strlen(b), &y);
  c = strcmp(dn_buf_str(&x), dn_buf_str(&y));
  dn_buf_free(&x);
  dn_buf_free(&y);
  return c;
}
static int flag_rank(const DnMsg *m) { return (m->flags & MF_FLAGGED) ? ((m->flags & MF_COMPLETE) ? 1 : 2) : 0; }
static int cmp_msgs(const void *a, const void *b)
{
  const DnMsg *x = *(const DnMsg *const *)a, *y = *(const DnMsg *const *)b;
  int c = 0;
  if (spin) {
    int px = (x->flags & MF_PINNED) != 0, py = (y->flags & MF_PINNED) != 0;
    if (px != py) return py - px;
  }
  switch (skey) {
  case DN_SORT_DATE: c = when(x) < when(y) ? -1 : when(x) > when(y); break;
  case DN_SORT_SENT: c = x->date < y->date ? -1 : x->date > y->date; break;
  case DN_SORT_FROM: c = cmp_text(x->from_name[0] ? x->from_name : x->from_addr, y->from_name[0] ? y->from_name : y->from_addr); break;
  case DN_SORT_TO: c = cmp_text(x->rcpt, y->rcpt); break;
  case DN_SORT_SUBJECT: c = cmp_text(dn_subject_base(x->subject), dn_subject_base(y->subject)); break;
  case DN_SORT_SIZE: c = x->len < y->len ? -1 : x->len > y->len; break;
  case DN_SORT_IMPORTANCE: {
    static const int rank[4] = { 1, 0, 2, 1 };
    c = rank[DN_MSG_IMP(x)] - rank[DN_MSG_IMP(y)];
    break;
  }
  case DN_SORT_FLAG: c = flag_rank(x) - flag_rank(y); break;
  case DN_SORT_CATEGORY: {
    int i = 0, j = 0;
    while (i < 32 && !(x->cats & (1u << i))) i++;
    while (j < 32 && !(y->cats & (1u << j))) j++;
    c = i - j;     /* by the first category's index; none last when ascending */
    break;
  }
  case DN_SORT_ATTACH: c = ((x->flags & MF_ATTACH) != 0) - ((y->flags & MF_ATTACH) != 0); break;
  case DN_SORT_READ: c = ((x->flags & MF_READ) != 0) - ((y->flags & MF_READ) != 0); break;
  }
  if (!c) c = when(x) < when(y) ? -1 : when(x) > when(y);
  if (!c) c = x->id < y->id ? -1 : x->id > y->id;
  return sdesc ? -c : c;
}
void dn_sort(DnMsg **v, int n, int key, int descending, int pinned_first)
{
  skey = key;
  sdesc = descending;
  spin = pinned_first;
  if (n > 1) qsort(v, (size_t)n, sizeof *v, cmp_msgs);
}

/* ---- groups */
void dn_group_of(const DnMsg *m, int key, int pinned_first, DnTime now, int tzoff, int week_start, DnGroup *g)
{
  memset(g, 0, sizeof *g);
  if (pinned_first && (m->flags & MF_PINNED)) { g->kind = DN_GRP_PINNED; return; }
  switch (key) {
  case DN_SORT_DATE: case DN_SORT_SENT: {
    DnTime t = key == DN_SORT_DATE ? when(m) : m->date;
    long day = dn_local_day(t, tzoff), today = dn_local_day(now, tzoff), week;
    DnTm tm, mt;
    dn_time_split(now, tzoff, &tm);
    week = today - ((tm.wday - week_start + 7) % 7);     /* the first day of this week */
    if (day > today) g->kind = DN_GRP_FUTURE;
    else if (day == today) g->kind = DN_GRP_TODAY;
    else if (day == today - 1) g->kind = DN_GRP_YESTERDAY;
    else if (day >= week) { g->kind = DN_GRP_WEEKDAY; dn_time_split(t, tzoff, &mt); g->arg = mt.wday; }
    else if (day >= week - 7) g->kind = DN_GRP_LAST_WEEK;
    else if (day >= week - 14) g->kind = DN_GRP_TWO_WEEKS;
    else if (day >= week - 21) g->kind = DN_GRP_THREE_WEEKS;
    else {
      int y = tm.month == 1 ? tm.year - 1 : tm.year, mo = tm.month == 1 ? 12 : tm.month - 1;
      long lm = dn_days_from_civil(y, mo, 1);
      g->kind = day >= lm ? DN_GRP_LAST_MONTH : DN_GRP_OLDER;
    }
    break;
  }
  case DN_SORT_FROM: g->kind = DN_GRP_TEXT; g->text = m->from_name[0] ? m->from_name : m->from_addr; break;
  case DN_SORT_TO: g->kind = DN_GRP_TEXT; g->text = m->rcpt; break;
  case DN_SORT_SUBJECT: g->kind = DN_GRP_TEXT; g->text = dn_subject_base(m->subject); break;
  case DN_SORT_IMPORTANCE: g->kind = DN_MSG_IMP(m) == DN_IMP_HIGH ? DN_GRP_HIGH : DN_MSG_IMP(m) == DN_IMP_LOW ? DN_GRP_LOW : DN_GRP_NORMAL; break;
  case DN_SORT_FLAG: g->kind = (m->flags & MF_FLAGGED) ? ((m->flags & MF_COMPLETE) ? DN_GRP_COMPLETED : DN_GRP_FLAGGED) : DN_GRP_NOFLAG; break;
  case DN_SORT_SIZE:
    g->kind = m->len < 10240 ? DN_GRP_TINY : m->len < 25600 ? DN_GRP_SMALL : m->len < 102400 ? DN_GRP_MEDIUM :
              m->len < 512000 ? DN_GRP_LARGE : m->len < 1048576 ? DN_GRP_VERYLARGE : DN_GRP_HUGE;
    break;
  case DN_SORT_ATTACH: g->kind = (m->flags & MF_ATTACH) ? DN_GRP_WITH_ATTACH : DN_GRP_NO_ATTACH; break;
  case DN_SORT_READ: g->kind = (m->flags & MF_READ) ? DN_GRP_READ : DN_GRP_UNREAD; break;
  case DN_SORT_CATEGORY: {
    int i = 0;
    while (i < 32 && !(m->cats & (1u << i))) i++;
    if (i < 32) { g->kind = DN_GRP_CATEGORY; g->arg = i; } else g->kind = DN_GRP_NOCATEGORY;
    break;
  }
  default: g->kind = DN_GRP_NONE;
  }
}

int dn_group_same(const DnGroup *a, const DnGroup *b)
{
  if (a->kind != b->kind || a->arg != b->arg) return 0;
  if (a->kind == DN_GRP_TEXT) return !dn_casecmp(a->text ? a->text : "", b->text ? b->text : "");
  return 1;
}

const char *dn_group_label(const DnGroup *g)
{
  static const char *const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
  switch (g->kind) {
  case DN_GRP_PINNED: return "Pinned";
  case DN_GRP_FUTURE: return "Later";
  case DN_GRP_TODAY: return "Today";
  case DN_GRP_YESTERDAY: return "Yesterday";
  case DN_GRP_WEEKDAY: return days[g->arg >= 0 && g->arg < 7 ? g->arg : 0];
  case DN_GRP_LAST_WEEK: return "Last Week";
  case DN_GRP_TWO_WEEKS: return "Two Weeks Ago";
  case DN_GRP_THREE_WEEKS: return "Three Weeks Ago";
  case DN_GRP_LAST_MONTH: return "Last Month";
  case DN_GRP_OLDER: return "Older";
  case DN_GRP_TEXT: return g->text && g->text[0] ? g->text : "(none)";
  case DN_GRP_HIGH: return "Importance: High";
  case DN_GRP_NORMAL: return "Importance: Normal";
  case DN_GRP_LOW: return "Importance: Low";
  case DN_GRP_FLAGGED: return "Flagged";
  case DN_GRP_COMPLETED: return "Completed";
  case DN_GRP_NOFLAG: return "No Flag";
  case DN_GRP_TINY: return "Tiny (< 10 KB)";
  case DN_GRP_SMALL: return "Small (10 - 25 KB)";
  case DN_GRP_MEDIUM: return "Medium (25 - 100 KB)";
  case DN_GRP_LARGE: return "Large (100 - 500 KB)";
  case DN_GRP_VERYLARGE: return "Very Large (500 KB - 1 MB)";
  case DN_GRP_HUGE: return "Huge (> 1 MB)";
  case DN_GRP_WITH_ATTACH: return "With Attachments";
  case DN_GRP_NO_ATTACH: return "Without Attachments";
  case DN_GRP_READ: return "Read";
  case DN_GRP_UNREAD: return "Unread";
  case DN_GRP_CATEGORY: return "Category";
  case DN_GRP_NOCATEGORY: return "(none)";
  }
  return "";
}
