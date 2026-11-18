/* calendar.c - see calendar.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "calendar.h"
#include "charset.h"
#include "datetime.h"

#define MAX_INST 20000
#define MAX_PER_ITEM 5000

/* ---- files */
static char *pim_path(const DnStore *s, const char *base, const char *ext)
{
  char name[80];
  if (strlen(base) + strlen(ext) + 2 > sizeof name) return NULL;
  sprintf(name, "%s.%s", base, ext);
  return dn_store_path(s, name);
}
static int slurp(const char *path, char **data, size_t *n)
{
  FILE *fp;
  long len;
  char *p;
  if (!path) return DN_ENOMEM;
  if (!(fp = fopen(path, "rb"))) return DN_ENOTFOUND;
  if (fseek(fp, 0, SEEK_END) || (len = ftell(fp)) < 0 || fseek(fp, 0, SEEK_SET)) { fclose(fp); return DN_EIO; }
  if (!(p = (char *)dn_alloc((size_t)len + 1))) { fclose(fp); return DN_ENOMEM; }
  if (len && fread(p, 1, (size_t)len, fp) != (size_t)len) { fclose(fp); dn_free(p); return DN_EIO; }
  fclose(fp);
  p[len] = 0;
  *data = p;
  *n = (size_t)len;
  return DN_OK;
}
int dn_pim_file_read(const DnStore *s, const char *base, const char *ext, char **data, size_t *n)
{
  const char *exts[3];
  int i, r = DN_ENOTFOUND;
  exts[0] = ext; exts[1] = "new"; exts[2] = "old";
  *data = NULL;
  *n = 0;
  for (i = 0; i < 3; i++) {
    char *p = pim_path(s, base, exts[i]);
    if (!p) return DN_ENOMEM;
    r = slurp(p, data, n);
    dn_free(p);
    if (r != DN_ENOTFOUND) return r;
  }
  return r;
}
int dn_pim_file_write(const DnStore *s, const char *base, const char *ext, const char *data, size_t n)
{
  char *path = pim_path(s, base, ext), *tmp = pim_path(s, base, "new"), *old = pim_path(s, base, "old");
  FILE *fp;
  int r = DN_OK;
  if (!path || !tmp || !old) { r = DN_ENOMEM; goto done; }
  if (!(fp = fopen(tmp, "wb"))) { r = DN_EIO; goto done; }
  if ((n && fwrite(data, 1, n, fp) != n) | fclose(fp)) { remove(tmp); r = DN_EIO; goto done; }
  remove(old);
  rename(path, old);
  if (rename(tmp, path)) r = DN_EIO;
done:
  dn_free(path); dn_free(tmp); dn_free(old);
  return r;
}
int dn_pim_file_remove(const DnStore *s, const char *base, const char *ext)
{
  const char *exts[3];
  int i;
  exts[0] = ext; exts[1] = "new"; exts[2] = "old";
  for (i = 0; i < 3; i++) {
    char *p = pim_path(s, base, exts[i]);
    if (!p) return DN_ENOMEM;
    remove(p);
    dn_free(p);
  }
  return DN_OK;
}
char *dn_pim_uid(const char *domain)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_buf_printf(&b, "%08x-%04x-%04x-%08x@%s", dn_random(), dn_random() & 0xFFFF, dn_random() & 0xFFFF, dn_random(), domain && *domain ? domain : "dispatch.invalid");
  return dn_buf_take(&b);
}
int dn_pim_words(const char *q, char ***words, int *n)
{
  DnBuf f;
  char **w = NULL;
  int k = 0;
  const char *p;
  *words = NULL;
  *n = 0;
  dn_buf_init(&f);
  if (dn_fold(q ? q : "", q ? strlen(q) : 0, &f)) { dn_buf_free(&f); return DN_ENOMEM; }
  p = dn_buf_str(&f);
  while (*p) {
    const char *e;
    char **nw;
    while (*p == ' ' || *p == '\t' || *p == '\n') p++;
    if (!*p) break;
    for (e = p; *e && *e != ' ' && *e != '\t' && *e != '\n'; e++) ;
    if (k >= 16) break;
    if (!(nw = (char **)dn_realloc(w, (size_t)(k + 1) * sizeof *nw)) || !(nw[k] = dn_strndup(p, (size_t)(e - p)))) {
      if (nw) w = nw;
      dn_ic_strings_free(w, k);
      dn_buf_free(&f);
      return DN_ENOMEM;
    }
    w = nw;
    k++;
    p = e;
  }
  dn_buf_free(&f);
  *words = w;
  *n = k;
  return DN_OK;
}
int dn_pim_match(const char *const *words, int nwords, const char *hay)
{
  DnBuf f;
  int i, ok = 1;
  if (!nwords) return 1;
  dn_buf_init(&f);
  if (dn_fold(hay, strlen(hay), &f)) { dn_buf_free(&f); return 0; }
  for (i = 0; i < nwords && ok; i++) if (!strstr(dn_buf_str(&f), words[i])) ok = 0;
  dn_buf_free(&f);
  return ok;
}

/* ---- collections */
static const char *const kind_names[DN_CAL_KINDS] = { "events", "tasks", "notes", "journal" };
static const char *const kind_titles[DN_CAL_KINDS] = { "Calendar", "Tasks", "Notes", "Journal" };
const char *dn_cal_kind_title(int kind) { return kind >= 0 && kind < DN_CAL_KINDS ? kind_titles[kind] : ""; }
static void base_of(u32 id, char *b) { sprintf(b, "cal%u", id); }

static void cal_free(DnCal *c)
{
  int i;
  if (!c) return;
  for (i = 0; i < c->n; i++) dn_item_free(c->item[i]);
  dn_free(c->item);
  dn_free(c->name);
  dn_free(c);
}
static int cal_append(DnCal *c, DnItem *it)
{
  if (c->n >= DN_ITEMS_MAX) return DN_ELIMIT;
  if (c->n == c->cap) {
    int nc = c->cap ? c->cap * 2 : 16;
    DnItem **ni = (DnItem **)dn_realloc(c->item, (size_t)nc * sizeof *ni);
    if (!ni) return DN_ENOMEM;
    c->item = ni;
    c->cap = nc;
  }
  it->id = ++c->nextid;
  c->item[c->n++] = it;
  return DN_OK;
}
static int set_append(DnCalSet *set, DnCal *c)
{
  DnCal **nc = (DnCal **)dn_realloc(set->cal, (size_t)(set->ncal + 1) * sizeof *nc);
  if (!nc) return DN_ENOMEM;
  set->cal = nc;
  nc[set->ncal++] = c;
  return DN_OK;
}
static int write_section(DnCalSet *set, DnCal *c, const char *source)
{
  DnSection *sec = dn_section_add(set->store, "calendar", c->id);
  char col[8];
  if (!sec) return DN_ENOMEM;
  sprintf(col, "%06x", c->rgb & 0xFFFFFF);
  if (dn_kv_set(&sec->kv, "name", c->name) || dn_kv_set(&sec->kv, "kind", kind_names[c->kind]) || dn_kv_set(&sec->kv, "color", col) ||
      dn_kv_setint(&sec->kv, "visible", c->visible) || dn_kv_setint(&sec->kv, "readonly", c->readonly) || (source && dn_kv_set(&sec->kv, "source", source)))
    return DN_ENOMEM;
  dn_store_touch(set->store);
  return DN_OK;
}
static int load_cal(DnCalSet *set, DnCal *c)
{
  char base[24], *data;
  size_t n;
  DnIcal ic;
  int r, i;
  base_of(c->id, base);
  r = dn_pim_file_read(set->store, base, "ics", &data, &n);
  if (r == DN_ENOTFOUND) return DN_OK;
  if (r) return r;
  r = dn_ical_read(data, n, &ic);
  dn_free(data);
  if (r) return r;
  for (i = 0; i < ic.n; i++) {
    if (ic.item[i]->kind == DN_ITEM_FREEBUSY || cal_append(c, ic.item[i])) dn_item_free(ic.item[i]);
    ic.item[i] = NULL;
  }
  ic.n = 0;
  dn_ical_free(&ic);
  return DN_OK;
}
static DnCal *new_cal(int kind, const char *name)
{
  DnCal *c = (DnCal *)dn_calloc(1, sizeof *c);
  if (!c) return NULL;
  if (!(c->name = dn_strdup(name ? name : kind_titles[kind]))) { dn_free(c); return NULL; }
  c->kind = kind;
  c->visible = 1;
  c->rgb = kind == DN_CAL_EVENTS ? 0x4f81bd : 0x808080;
  return c;
}
DnCal *dn_cal_add(DnCalSet *set, int kind, const char *name)
{
  DnSection *sec;
  DnCal *c;
  u32 id;
  if (kind < 0 || kind >= DN_CAL_KINDS) return NULL;
  if (!(sec = dn_section_add(set->store, "calendar", 0))) return NULL;
  id = sec->id;
  if (!(c = new_cal(kind, name))) { dn_section_remove(set->store, "calendar", id); return NULL; }
  c->id = id;
  c->dirty = 1;
  if (write_section(set, c, NULL) || set_append(set, c)) { dn_section_remove(set->store, "calendar", id); cal_free(c); return NULL; }
  return c;
}
int dn_cals_open(DnStore *s, DnCalSet *set)
{
  int i, k, r = DN_OK;
  memset(set, 0, sizeof *set);
  set->store = s;
  set->view = dn_zone_utc();
  for (i = 0; i < s->nsec && !r; i++) {
    DnSection *sec = &s->sec[i];
    const char *kn, *col;
    DnCal *c;
    if (strcmp(sec->type, "calendar")) continue;
    kn = dn_kv_get(&sec->kv, "kind");
    for (k = 0; k < DN_CAL_KINDS; k++) if (kn && !strcmp(kn, kind_names[k])) break;
    if (k == DN_CAL_KINDS) k = DN_CAL_EVENTS;
    if (!(c = new_cal(k, dn_kv_get(&sec->kv, "name")))) { r = DN_ENOMEM; break; }
    c->id = sec->id;
    if ((col = dn_kv_get(&sec->kv, "color"))) c->rgb = (u32)strtoul(col, NULL, 16) & 0xFFFFFF;
    c->visible = (int)dn_kv_int(&sec->kv, "visible", 1) != 0;
    c->readonly = (int)dn_kv_int(&sec->kv, "readonly", 0) != 0;
    if ((r = load_cal(set, c)) || (r = set_append(set, c))) cal_free(c);
  }
  for (k = 0; k < DN_CAL_KINDS && !r; k++)
    if (!dn_cal_default(set, k) && !dn_cal_add(set, k, NULL)) r = DN_ENOMEM;
  if (r) { set->store = NULL; dn_cals_close(set); memset(set, 0, sizeof *set); }
  return r;
}
int dn_cal_save(DnCalSet *set, DnCal *c)
{
  DnBuf b;
  char base[24];
  int r;
  dn_buf_init(&b);
  if ((r = dn_ical_write(c->item, c->n, NULL, c->name, &b))) { dn_buf_free(&b); return r; }
  base_of(c->id, base);
  r = dn_pim_file_write(set->store, base, "ics", b.p, b.n);
  dn_buf_free(&b);
  if (!r) c->dirty = 0;
  return r;
}
int dn_cals_save(DnCalSet *set)
{
  int i, r = DN_OK, e;
  for (i = 0; i < set->ncal; i++) if (set->cal[i]->dirty && (e = dn_cal_save(set, set->cal[i]))) r = e;
  if (set->store && (e = dn_store_save(set->store))) r = e;
  return r;
}
void dn_cals_close(DnCalSet *set)
{
  int i;
  if (set->store) dn_cals_save(set);
  for (i = 0; i < set->ncal; i++) cal_free(set->cal[i]);
  dn_free(set->cal);
  set->cal = NULL;
  set->ncal = 0;
}
DnCal *dn_cal_get(const DnCalSet *set, u32 id)
{
  int i;
  for (i = 0; i < set->ncal; i++) if (set->cal[i]->id == id) return set->cal[i];
  return NULL;
}
DnCal *dn_cal_default(const DnCalSet *set, int kind)
{
  int i;
  for (i = 0; i < set->ncal; i++) if (set->cal[i]->kind == kind && !set->cal[i]->readonly) return set->cal[i];
  return NULL;
}
int dn_cal_remove(DnCalSet *set, u32 id)
{
  int i;
  char base[24];
  for (i = 0; i < set->ncal; i++)
    if (set->cal[i]->id == id) {
      base_of(id, base);
      dn_pim_file_remove(set->store, base, "ics");
      dn_section_remove(set->store, "calendar", id);
      cal_free(set->cal[i]);
      memmove(set->cal + i, set->cal + i + 1, (size_t)(set->ncal - i - 1) * sizeof *set->cal);
      set->ncal--;
      return DN_OK;
    }
  return DN_ENOTFOUND;
}
int dn_cal_rename(DnCalSet *set, DnCal *c, const char *name)
{
  char *d = dn_strdup(name);
  if (!d) return DN_ENOMEM;
  dn_free(c->name);
  c->name = d;
  c->dirty = 1;
  return write_section(set, c, NULL);
}
int dn_cal_set_color(DnCalSet *set, DnCal *c, u32 rgb) { c->rgb = rgb & 0xFFFFFF; return write_section(set, c, NULL); }
int dn_cal_set_visible(DnCalSet *set, DnCal *c, int visible) { c->visible = visible != 0; return write_section(set, c, NULL); }

/* ---- items */
int dn_cal_put(DnCalSet *set, DnCal *c, DnItem *it, DnTime now, u32 *id)
{
  int r;
  if (!it->uid && !(it->uid = dn_pim_uid(NULL))) { dn_item_free(it); return DN_ENOMEM; }
  if (!it->stamp) it->stamp = now;
  if (!it->created) it->created = now;
  if (!it->modified) it->modified = now;
  if ((r = cal_append(c, it))) { dn_item_free(it); return r; }
  c->dirty = 1;
  if (id) *id = it->id;
  return DN_OK;
}
DnItem *dn_cal_item(const DnCal *c, u32 id)
{
  int i;
  for (i = 0; i < c->n; i++) if (c->item[i]->id == id) return c->item[i];
  return NULL;
}
static int same_time(const DnCalTime *a, const DnCalTime *b, const DnZone *view)
{
  if (a->kind == DN_CT_NONE || b->kind == DN_CT_NONE) return a->kind == b->kind;
  if (a->kind == DN_CT_DATE || b->kind == DN_CT_DATE) return dn_ct_wall(a, view).day == dn_ct_wall(b, view).day;
  return dn_ct_time(a, view) == dn_ct_time(b, view);
}
DnItem *dn_cal_find(const DnCal *c, const char *uid, const DnCalTime *rid)
{
  int i;
  DnCalTime none;
  memset(&none, 0, sizeof none);
  if (!uid) return NULL;
  if (!rid) rid = &none;
  for (i = 0; i < c->n; i++)
    if (c->item[i]->uid && !strcmp(c->item[i]->uid, uid) && same_time(&c->item[i]->rid, rid, NULL)) return c->item[i];
  return NULL;
}
int dn_cal_changed(DnCalSet *set, DnCal *c, DnItem *it, DnTime now)
{
  it->modified = now;
  it->stamp = now;
  c->dirty = 1;
  return DN_OK;
}
static void remove_at(DnCal *c, int i)
{
  dn_item_free(c->item[i]);
  memmove(c->item + i, c->item + i + 1, (size_t)(c->n - i - 1) * sizeof *c->item);
  c->n--;
  c->dirty = 1;
}
int dn_cal_delete(DnCalSet *set, DnCal *c, u32 id)
{
  DnItem *it = dn_cal_item(c, id);
  char *uid;
  int i, master;
  if (!it) return DN_ENOTFOUND;
  master = it->rid.kind == DN_CT_NONE;
  uid = it->uid && master ? dn_strdup(it->uid) : NULL;
  if (master && it->uid && !uid) return DN_ENOMEM;
  for (i = c->n - 1; i >= 0; i--)
    if (c->item[i]->id == id || (uid && c->item[i]->uid && !strcmp(c->item[i]->uid, uid) && c->item[i]->rid.kind != DN_CT_NONE)) remove_at(c, i);
  dn_free(uid);
  return DN_OK;
}
int dn_cal_move(DnCalSet *set, DnCal *from, u32 id, DnCal *to, u32 *newid)
{
  int i, r = DN_OK;
  DnItem *it = dn_cal_item(from, id);
  if (!it) return DN_ENOTFOUND;
  if (from == to) { if (newid) *newid = id; return DN_OK; }
  /* the series and its exceptions go together */
  for (i = 0; i < from->n && !r; ) {
    DnItem *x = from->item[i];
    if (x == it || (it->rid.kind == DN_CT_NONE && it->uid && x->uid && !strcmp(x->uid, it->uid))) {
      int self = x == it;
      if ((r = cal_append(to, x))) break;
      if (self && newid) *newid = x->id;
      memmove(from->item + i, from->item + i + 1, (size_t)(from->n - i - 1) * sizeof *from->item);
      from->n--;
    } else i++;
  }
  from->dirty = to->dirty = 1;
  return r;
}
int dn_cal_copy(DnCalSet *set, DnCal *from, u32 id, DnCal *to, DnTime now, u32 *newid)
{
  DnItem *it = dn_cal_item(from, id), *d;
  if (!it) return DN_ENOTFOUND;
  if (!(d = dn_item_dup(it))) return DN_ENOMEM;
  dn_free(d->uid);
  d->uid = NULL;
  d->rid.kind = DN_CT_NONE;
  d->stamp = d->created = d->modified = 0;
  return dn_cal_put(set, to, d, now, newid);
}

/* ---- instances */
void dn_insts_free(DnInstList *l) { dn_free(l->v); memset(l, 0, sizeof *l); }
/* the instant of a wall in the frame an item's start gives */
static DnTime frame_time(const DnCalTime *start, DnWall w, const DnZone *view)
{
  DnCalTime t = *start;
  t.w = w;
  return dn_ct_time(&t, view);
}
static int inst_add(DnInstList *l, DnItem *it, DnCal *cal, DnTime s, DnTime e, DnCalTime rid, const DnZone *view, int recurring)
{
  DnInst *x;
  if (l->n >= MAX_INST) { l->truncated = 1; return DN_ELIMIT; }
  if (l->n == l->cap) {
    int nc = l->cap ? l->cap * 2 : 32;
    DnInst *nv = (DnInst *)dn_realloc(l->v, (size_t)nc * sizeof *nv);
    if (!nv) return DN_ENOMEM;
    l->v = nv;
    l->cap = nc;
  }
  x = &l->v[l->n++];
  x->item = it;
  x->cal = cal;
  x->start = s;
  x->end = e < s ? s : e;
  x->rid = rid;
  x->recurring = recurring;
  x->all_day = it->start.kind == DN_CT_DATE;
  if (x->all_day) {
    DnWall w = dn_zone_wall(view, s);
    long days = it->end.kind == DN_CT_DATE ? it->end.w.day - it->start.w.day : 1;
    if (days < 1) days = 1;
    /* the date, whatever the instant (s is the view's midnight of it) */
    x->day0 = w.sec >= 43200 ? w.day + 1 : w.day;
    x->day1 = x->day0 + days - 1;
  } else {
    x->day0 = dn_zone_wall(view, s).day;
    x->day1 = x->end > s ? dn_zone_wall(view, x->end - 1).day : x->day0;
  }
  return DN_OK;
}
static int overlaps(DnTime s, DnTime e, DnTime from, DnTime to)
{
  if (s >= to) return 0;
  return e > from || (e == s && s >= from);
}
/* how long an item lasts: seconds (timed) or days (all-day, *days) */
static long item_len(const DnItem *it, const DnZone *view, long *days)
{
  DnTime s = dn_ct_time(&it->start, view), e = dn_ct_time(&it->end, view);
  *days = 0;
  if (it->start.kind == DN_CT_DATE) {
    *days = it->end.kind == DN_CT_DATE ? it->end.w.day - it->start.w.day : 1;
    if (*days < 1) *days = 1;
    return *days * 86400L;
  }
  return it->end.kind != DN_CT_NONE && e > s ? (long)(e - s) : 0;
}
static DnTime occ_end(const DnItem *it, DnWall w, DnTime s, long len, long days, const DnZone *view)
{
  if (it->start.kind == DN_CT_DATE) {
    DnWall e = w;
    e.day += days;
    return frame_time(&it->start, e, view);
  }
  return s + (DnTime)len;
}
static int excluded(const DnItem *it, DnWall w, DnTime s, const DnZone *view)
{
  int i;
  for (i = 0; i < it->nexdate; i++) {
    const DnCalTime *x = &it->exdate[i];
    if (x->kind == DN_CT_DATE || it->start.kind == DN_CT_DATE) { if (dn_ct_wall(x, view).day == w.day) return 1; }
    else if (dn_ct_time(x, view) == s) return 1;
  }
  return 0;
}
static int wall_cmp_q(const void *a, const void *b) { return dn_wall_cmp(*(const DnWall *)a, *(const DnWall *)b); }

int dn_item_instances(DnItem *it, DnCal *cal, DnItem *const *items, int nitems, const DnZone *view,
                      DnTime from, DnTime to, DnInstList *out)
{
  DnWall *walls = NULL;
  int nw = 0, cap = 0, i, r = DN_OK, nex = 0;
  DnItem *ex[64];
  int used[64];
  long len, days;
  const DnZone *frame;
  if (!view) view = dn_zone_utc();
  if (it->start.kind == DN_CT_NONE) return DN_OK;
  len = item_len(it, view, &days);
  if (!it->rrule && !it->nrdate) {
    DnTime s = dn_ct_time(&it->start, view), e = occ_end(it, it->start.w, s, len, days, view);
    if (overlaps(s, e, from, to)) return inst_add(out, it, cal, s, e, it->rid.kind != DN_CT_NONE ? it->rid : it->start, view, it->rid.kind != DN_CT_NONE);
    return DN_OK;
  }
  for (i = 0; i < nitems && nex < 64; i++)
    if (items[i] != it && items[i]->rid.kind != DN_CT_NONE && items[i]->uid && it->uid && !strcmp(items[i]->uid, it->uid)) { used[nex] = 0; ex[nex++] = items[i]; }
  frame = it->start.kind == DN_CT_ZONED ? it->start.zone : it->start.kind == DN_CT_UTC ? dn_zone_utc() : view;
  /* the candidate walls: DTSTART, the rule's, the RDATEs */
  {
    DnWall lo = dn_wall_add(dn_zone_wall(frame, from > (DnTime)len + 86400u * 2 ? from - (DnTime)len - 86400u * 2 : 0), 0);
    DnWall hi = dn_wall_add(dn_zone_wall(frame, to), 86400L * 2);
#define ADDW(x) do { if (nw == cap) { int nc_ = cap ? cap * 2 : 32; DnWall *nv_ = (DnWall *)dn_realloc(walls, (size_t)nc_ * sizeof *nv_); \
      if (!nv_) { r = DN_ENOMEM; goto done; } walls = nv_; cap = nc_; } walls[nw++] = (x); } while (0)
    if (dn_wall_cmp(it->start.w, lo) >= 0 && dn_wall_cmp(it->start.w, hi) <= 0) ADDW(it->start.w);
    if (it->rrule) {
      DnRecur rc;
      DnWall w;
      dn_recur_init(&rc, it->rrule, it->start.w, frame);
      dn_recur_skip(&rc, lo);
      while (nw < MAX_PER_ITEM && dn_recur_next(&rc, &w) == DN_OK) {
        if (dn_wall_cmp(w, hi) > 0) break;
        if (it->start.kind == DN_CT_DATE) w.sec = 0;
        ADDW(w);
      }
      dn_recur_free(&rc);
    }
    for (i = 0; i < it->nrdate && nw < MAX_PER_ITEM; i++) {
      DnWall w = it->rdate[i].kind == it->start.kind && (it->start.kind != DN_CT_ZONED || it->rdate[i].zone == it->start.zone)
                 ? it->rdate[i].w : dn_ct_wall(&it->rdate[i], frame);
      if (it->start.kind == DN_CT_DATE) w.sec = 0;
      else if (it->rdate[i].kind == DN_CT_DATE) w.sec = it->start.w.sec;
      if (dn_wall_cmp(w, lo) >= 0 && dn_wall_cmp(w, hi) <= 0) ADDW(w);
    }
#undef ADDW
  }
  if (nw > 1) qsort(walls, (size_t)nw, sizeof *walls, wall_cmp_q);
  for (i = 0; i < nw && !r; i++) {
    DnTime s, e;
    DnCalTime rid;
    int k;
    if (i && !dn_wall_cmp(walls[i], walls[i - 1])) continue;
    s = frame_time(&it->start, walls[i], view);
    if (s >= to) break;
    if (excluded(it, walls[i], s, view)) continue;
    rid = it->start;
    rid.w = walls[i];
    for (k = 0; k < nex; k++) if (!used[k] && same_time(&ex[k]->rid, &rid, view)) break;
    if (k < nex) {
      DnTime xs = dn_ct_time(&ex[k]->start, view), xe;
      long xd, xl = item_len(ex[k], view, &xd);
      used[k] = 1;
      xe = occ_end(ex[k], ex[k]->start.w, xs, xl, xd, view);
      if (overlaps(xs, xe, from, to)) r = inst_add(out, ex[k], cal, xs, xe, rid, view, 1);
      continue;
    }
    e = occ_end(it, walls[i], s, len, days, view);
    if (overlaps(s, e, from, to)) r = inst_add(out, it, cal, s, e, rid, view, 1);
  }
  /* exceptions moved into the window from an occurrence outside it */
  for (i = 0; i < nex && !r; i++) {
    DnTime xs, xe;
    long xd, xl;
    if (used[i] || ex[i]->start.kind == DN_CT_NONE) continue;
    xs = dn_ct_time(&ex[i]->start, view);
    xl = item_len(ex[i], view, &xd);
    xe = occ_end(ex[i], ex[i]->start.w, xs, xl, xd, view);
    {
      DnTime rs = dn_ct_time(&ex[i]->rid, view);
      if (rs >= from && rs < to) continue;    /* its occurrence was in the window: it was excluded or isn't one */
    }
    if (overlaps(xs, xe, from, to)) r = inst_add(out, ex[i], cal, xs, xe, ex[i]->rid, view, 1);
  }
done:
  dn_free(walls);
  return r == DN_ELIMIT ? DN_OK : r;
}
static int has_master(DnItem *const *items, int n, const DnItem *x)
{
  int i;
  for (i = 0; i < n; i++)
    if (items[i] != x && items[i]->rid.kind == DN_CT_NONE && items[i]->uid && x->uid && !strcmp(items[i]->uid, x->uid) && (items[i]->rrule || items[i]->nrdate)) return 1;
  return 0;
}
static int inst_cmp(const void *a, const void *b)
{
  const DnInst *x = (const DnInst *)a, *y = (const DnInst *)b;
  if (x->day0 != y->day0) return x->day0 < y->day0 ? -1 : 1;
  if (x->all_day != y->all_day) return x->all_day ? -1 : 1;
  if (x->start != y->start) return x->start < y->start ? -1 : 1;
  if (x->end != y->end) return x->end > y->end ? -1 : 1;
  return x->item->id < y->item->id ? -1 : x->item->id > y->item->id;
}
int dn_cal_instances(const DnCalSet *set, const DnCal *only, DnTime from, DnTime to, DnInstList *out)
{
  int i, j, r = DN_OK;
  memset(out, 0, sizeof *out);
  for (i = 0; i < set->ncal && !r; i++) {
    DnCal *c = set->cal[i];
    if (only ? c != only : (c->kind != DN_CAL_EVENTS || !c->visible)) continue;
    for (j = 0; j < c->n && !r; j++) {
      DnItem *it = c->item[j];
      if (it->kind != DN_ITEM_EVENT) continue;
      if (it->rid.kind != DN_CT_NONE && has_master(c->item, c->n, it)) continue;
      r = dn_item_instances(it, c, c->item, c->n, set->view, from, to, out);
    }
  }
  if (r == DN_ELIMIT) r = DN_OK;
  if (r) { dn_insts_free(out); return r; }
  if (out->n > 1) qsort(out->v, (size_t)out->n, sizeof *out->v, inst_cmp);
  return DN_OK;
}
int dn_item_next(const DnItem *it, const DnZone *view, DnTime t, DnCalTime *occ)
{
  DnInstList l;
  DnItem tmp = *it;
  int r, i;
  if (!view) view = dn_zone_utc();
  if (tmp.start.kind == DN_CT_NONE) tmp.start = tmp.end;     /* a to-do with only a due date repeats by it */
  if (tmp.start.kind == DN_CT_NONE) return DN_ENOTFOUND;
  tmp.end = tmp.start;
  memset(&l, 0, sizeof l);
  /* a window that grows until something is in it (up to 30 years) */
  {
    DnTime span = 86400u * 40;
    for (i = 0; i < 9; i++, span *= 2) {
      DnTime hi = t + span < t ? 0xFFFFFFFFu : t + span;
      if ((r = dn_item_instances(&tmp, NULL, NULL, 0, view, t, hi, &l))) { dn_insts_free(&l); return r; }
      if (l.n) break;
      if (hi == 0xFFFFFFFFu) break;
    }
  }
  r = DN_ENOTFOUND;
  {
    int best = -1;
    for (i = 0; i < l.n; i++) if (l.v[i].start >= t && (best < 0 || l.v[i].start < l.v[best].start)) best = i;
    if (best >= 0) { *occ = l.v[best].rid; r = DN_OK; }
  }
  dn_insts_free(&l);
  return r;
}

/* ---- occurrences */
int dn_cal_delete_occurrence(DnCalSet *set, DnCal *c, DnItem *master, DnCalTime occ, DnTime now)
{
  int i, r;
  if ((r = dn_item_add_exdate(master, occ))) return r;
  for (i = c->n - 1; i >= 0; i--)
    if (c->item[i] != master && c->item[i]->uid && master->uid && !strcmp(c->item[i]->uid, master->uid) && same_time(&c->item[i]->rid, &occ, set->view))
      remove_at(c, i);
  master->seq++;
  return dn_cal_changed(set, c, master, now);
}
DnItem *dn_cal_change_occurrence(DnCalSet *set, DnCal *c, DnItem *master, DnCalTime occ, DnTime now)
{
  DnItem *x = dn_cal_find(c, master->uid, &occ), *d;
  long len, days;
  if (x && x != master) return x;
  if (!(d = dn_item_dup(master))) return NULL;
  len = item_len(master, set->view, &days);
  dn_free(d->rrule); d->rrule = NULL;
  dn_free(d->rdate); d->rdate = NULL; d->nrdate = 0;
  dn_free(d->exdate); d->exdate = NULL; d->nexdate = 0;
  d->rid = occ;
  d->start = occ;
  d->end = occ;
  if (occ.kind == DN_CT_DATE) d->end.w.day += days;
  else d->end.w = dn_wall_add(occ.w, len);
  d->stamp = d->created = d->modified = 0;
  if (dn_cal_put(set, c, d, now, NULL)) return NULL;
  return d;
}
int dn_cal_split(DnCalSet *set, DnCal *c, DnItem *master, DnCalTime occ, DnTime now, DnItem **rest)
{
  DnItem *d;
  DnRRule r;
  long len, days, before = 0;
  int i;
  *rest = NULL;
  if (!master->rrule) return DN_EINVAL;
  r = *master->rrule;
  len = item_len(master, set->view, &days);
  if (r.count) {
    /* how many came before occ: the rest gets what is left of the COUNT */
    DnRecur rc;
    DnWall w;
    dn_recur_init(&rc, &r, master->start.w, NULL);
    while (dn_recur_next(&rc, &w) == DN_OK && dn_wall_cmp(w, occ.w) < 0) before++;
    dn_recur_free(&rc);
    if (dn_wall_cmp(master->start.w, occ.w) < 0) {
      /* dateutil's set leaves out a start that doesn't match; calendar.c counts it in */
      DnRecur rc2;
      DnWall w2;
      int first_matches = 0;
      dn_recur_init(&rc2, &r, master->start.w, NULL);
      if (dn_recur_next(&rc2, &w2) == DN_OK && !dn_wall_cmp(w2, master->start.w)) first_matches = 1;
      dn_recur_free(&rc2);
      if (!first_matches) before++;
    }
  }
  if (!(d = dn_item_dup(master))) return DN_ENOMEM;
  dn_free(d->uid);
  d->uid = NULL;
  d->start = occ;
  d->end = occ;
  if (occ.kind == DN_CT_DATE) d->end.w.day += days;
  else d->end.w = dn_wall_add(occ.w, len);
  if (r.count) { d->rrule->count = r.count - before > 0 ? r.count - before : 1; }
  d->stamp = d->created = d->modified = 0;
  /* the master ends just before occ */
  r.count = 0;
  r.has_until = 1;
  if (master->start.kind == DN_CT_DATE) { r.until = occ.w; r.until.day--; r.until.sec = 0; r.until_date = 1; r.until_utc = 0; }
  else if (master->start.kind == DN_CT_FLOAT) { r.until = dn_wall_add(occ.w, -1); r.until_date = 0; r.until_utc = 0; }
  else { r.until = dn_ct_utc(dn_ct_time(&occ, set->view) - 1).w; r.until_date = 0; r.until_utc = 1; }
  *master->rrule = r;
  /* EXDATEs from occ on go with the rest; the master keeps the earlier ones */
  {
    int k = 0;
    for (i = 0; i < master->nexdate; i++) if (dn_ct_time(&master->exdate[i], set->view) < dn_ct_time(&occ, set->view)) master->exdate[k++] = master->exdate[i];
    master->nexdate = k;
    k = 0;
    for (i = 0; i < d->nexdate; i++) if (dn_ct_time(&d->exdate[i], set->view) >= dn_ct_time(&occ, set->view)) d->exdate[k++] = d->exdate[i];
    d->nexdate = k;
  }
  if ((i = dn_cal_put(set, c, d, now, NULL))) return i;
  /* exceptions from occ on belong to the rest */
  for (i = 0; i < c->n; i++) {
    DnItem *x = c->item[i];
    if (x != master && x != d && x->uid && master->uid && !strcmp(x->uid, master->uid) && x->rid.kind != DN_CT_NONE &&
        dn_ct_time(&x->rid, set->view) >= dn_ct_time(&occ, set->view))
      dn_item_set(&x->uid, d->uid);
  }
  master->seq++;
  dn_cal_changed(set, c, master, now);
  *rest = d;
  return DN_OK;
}

/* ---- in and out */
static int kind_of_item(int ik) { return ik == DN_ITEM_TODO ? DN_CAL_TASKS : ik == DN_ITEM_JOURNAL ? DN_CAL_JOURNAL : DN_CAL_EVENTS; }
static int newer(const DnItem *a, const DnItem *b)   /* a is not older than b */
{
  if (a->seq != b->seq) return a->seq > b->seq;
  return a->modified >= b->modified;
}
int dn_cal_import(DnCalSet *set, DnCal *c, const char *ics, size_t n, DnTime now, int *added, int *updated)
{
  DnIcal ic;
  int i, r, a = 0, u = 0;
  if (added) *added = 0;
  if (updated) *updated = 0;
  if ((r = dn_ical_read(ics, n, &ic))) return r;
  for (i = 0; i < ic.n && !r; i++) {
    DnItem *it = ic.item[i], *old;
    DnCal *to = c;
    int k = kind_of_item(it->kind);
    ic.item[i] = NULL;
    if (it->kind == DN_ITEM_FREEBUSY) { dn_item_free(it); continue; }
    if (!(c->kind == k || (k == DN_CAL_JOURNAL && c->kind == DN_CAL_NOTES))) to = dn_cal_default(set, k);
    if (!to) to = c;
    if ((old = dn_cal_find(to, it->uid, &it->rid))) {
      int j;
      if (!newer(it, old)) { dn_item_free(it); continue; }
      for (j = 0; j < to->n; j++)
        if (to->item[j] == old) {
          it->id = old->id;
          dn_item_free(old);
          to->item[j] = it;
          to->dirty = 1;
          u++;
          break;
        }
      continue;
    }
    if (!(r = dn_cal_put(set, to, it, now, NULL))) a++;
  }
  for (; i < ic.n; i++) dn_item_free(ic.item[i]);
  ic.n = 0;
  dn_ical_free(&ic);
  if (added) *added = a;
  if (updated) *updated = u;
  return r == DN_ELIMIT ? DN_OK : r;
}
DnCal *dn_cal_open_file(DnCalSet *set, const char *name, const char *ics, size_t n, int writable)
{
  DnCal *c = dn_cal_add(set, DN_CAL_EVENTS, name);
  int i, r;
  DnIcal ic;
  if (!c) return NULL;
  if ((r = dn_ical_read(ics, n, &ic))) { dn_cal_remove(set, c->id); return NULL; }
  for (i = 0; i < ic.n; i++) {
    if (ic.item[i]->kind == DN_ITEM_FREEBUSY || cal_append(c, ic.item[i])) dn_item_free(ic.item[i]);
    ic.item[i] = NULL;
  }
  ic.n = 0;
  if (ic.name && !name) dn_cal_rename(set, c, ic.name);
  dn_ical_free(&ic);
  c->readonly = !writable;
  c->dirty = 1;
  write_section(set, c, NULL);
  return c;
}
int dn_cal_export(const DnCalSet *set, const DnCal *c, DnTime from, DnTime to, DnBuf *out)
{
  DnItem **pick;
  int i, k = 0, r;
  if (from >= to) return dn_ical_write(c->item, c->n, NULL, c->name, out);
  if (!(pick = (DnItem **)dn_alloc((size_t)(c->n ? c->n : 1) * sizeof *pick))) return DN_ENOMEM;
  for (i = 0; i < c->n; i++) {
    DnItem *it = c->item[i];
    DnInstList l;
    int any;
    if (it->rid.kind != DN_CT_NONE) continue;
    memset(&l, 0, sizeof l);
    if (it->kind == DN_ITEM_EVENT || it->kind == DN_ITEM_JOURNAL) {
      if ((r = dn_item_instances(it, (DnCal *)c, c->item, c->n, set->view, from, to, &l))) { dn_free(pick); return r; }
      any = l.n > 0;
      dn_insts_free(&l);
    } else {
      DnTime t = it->end.kind != DN_CT_NONE ? dn_ct_time(&it->end, set->view) : dn_ct_time(&it->start, set->view);
      any = t >= from && t < to;
    }
    if (!any) continue;
    pick[k++] = it;
    {
      /* its exceptions, each once (two series may share a UID in a file made badly) */
      int j, q;
      for (j = 0; j < c->n && k < c->n; j++)
        if (c->item[j]->rid.kind != DN_CT_NONE && c->item[j]->uid && it->uid && !strcmp(c->item[j]->uid, it->uid)) {
          for (q = 0; q < k; q++) if (pick[q] == c->item[j]) break;
          if (q == k) pick[k++] = c->item[j];
        }
    }
  }
  r = dn_ical_write(pick, k, NULL, c->name, out);
  dn_free(pick);
  return r;
}

/* ---- views */
int dn_view_days(int view, long anchor, int week_start, u32 workdays, long *days)
{
  long ws = anchor - ((dn_wday(anchor) - week_start + 7) % 7), first;
  int n = 0, i, y, m, d, weeks;
  if (!workdays) workdays = 0x3E;    /* Monday to Friday */
  switch (view) {
  case DN_VIEW_DAY: days[0] = anchor; return 1;
  case DN_VIEW_WEEK: for (i = 0; i < 7; i++) days[i] = ws + i; return 7;
  case DN_VIEW_WORKWEEK:
    for (i = 0; i < 7; i++) if (workdays & (1u << dn_wday(ws + i))) days[n++] = ws + i;
    if (!n) days[n++] = anchor;
    return n;
  default:
    dn_civil_from_days(anchor, &y, &m, &d);
    first = dn_days_from_civil(y, m, 1);
    ws = first - ((dn_wday(first) - week_start + 7) % 7);
    weeks = (int)((first - ws + dn_days_in_month(y, m) + 6) / 7);
    for (i = 0; i < weeks * 7; i++) days[i] = ws + i;
    return weeks * 7;
  }
}
long dn_view_step(int view, long anchor, int dir)
{
  int y, m, d;
  switch (view) {
  case DN_VIEW_DAY: return anchor + dir;
  case DN_VIEW_WEEK: case DN_VIEW_WORKWEEK: return anchor + 7L * dir;
  default:
    dn_civil_from_days(anchor, &y, &m, &d);
    m += dir;
    while (m < 1) { m += 12; y--; }
    while (m > 12) { m -= 12; y++; }
    if (d > dn_days_in_month(y, m)) d = dn_days_in_month(y, m);
    return dn_days_from_civil(y, m, d);
  }
}
DnTime dn_day_start(long day, const DnZone *view)
{
  DnWall w;
  w.day = day;
  w.sec = 0;
  return dn_zone_to_utc(view ? view : dn_zone_utc(), w);
}
void dn_layout_free(DnLayout *l) { dn_free(l->box); dn_free(l->band); memset(l, 0, sizeof *l); }

typedef struct Key { int idx; long a, b, c; } Key;    /* sort keys for boxes and bars */
static int key_cmp(const void *x, const void *y)
{
  const Key *p = (const Key *)x, *q = (const Key *)y;
  if (p->a != q->a) return p->a < q->a ? -1 : 1;
  if (p->b != q->b) return p->b < q->b ? -1 : 1;
  if (p->c != q->c) return p->c < q->c ? -1 : 1;
  return p->idx - q->idx;
}
#define MAX_LANES 64
static int lanes_of(DnDayBox *box, int n)
{
  /* boxes of one day sorted by top: lanes per cluster of overlapping boxes */
  int i = 0;
  while (i < n) {
    int j = i, k, used = 0;
    int end_of[MAX_LANES];
    int cluster_end = box[i].bottom;
    while (j < n && (j == i || box[j].top < cluster_end)) {
      if (box[j].bottom > cluster_end) cluster_end = box[j].bottom;
      for (k = 0; k < used; k++) if (end_of[k] <= box[j].top) break;
      if (k == used) { if (used < MAX_LANES) used++; else k = used - 1; }
      end_of[k] = box[j].bottom;
      box[j].lane = k;
      j++;
    }
    for (k = i; k < j; k++) box[k].nlanes = used;
    i = j;
  }
  return DN_OK;
}
int dn_layout_days(const DnInstList *in, const long *days, int ndays, const DnZone *view, DnLayout *out)
{
  int i, c, nb = 0, nbox = 0, capbox = 0;
  Key *keys = NULL;
  memset(out, 0, sizeof *out);
  if (!view) view = dn_zone_utc();
  if (!in->n) return DN_OK;
  if (!(out->band = (DnBandBox *)dn_alloc((size_t)in->n * sizeof *out->band))) return DN_ENOMEM;
  for (i = 0; i < in->n; i++) {
    const DnInst *x = &in->v[i];
    if (x->all_day || x->end - x->start >= 86400u) {
      int first = -1, last = -1;
      for (c = 0; c < ndays; c++) if (days[c] >= x->day0 && days[c] <= x->day1) { if (first < 0) first = c; last = c; }
      if (first < 0) continue;
      out->band[nb].inst = i;
      out->band[nb].week = 0;
      out->band[nb].first = first;
      out->band[nb].last = last;
      out->band[nb].cont_before = x->day0 < days[first];
      out->band[nb].cont_after = x->day1 > days[last];
      nb++;
      continue;
    }
    for (c = 0; c < ndays; c++) {
      DnDayBox *b;
      DnTime ds, de;
      if (days[c] < x->day0 || days[c] > x->day1) continue;
      if (nbox == capbox) {
        int ncap = capbox ? capbox * 2 : 32;
        DnDayBox *nv = (DnDayBox *)dn_realloc(out->box, (size_t)ncap * sizeof *nv);
        if (!nv) { dn_layout_free(out); return DN_ENOMEM; }
        out->box = nv;
        capbox = ncap;
      }
      b = &out->box[nbox++];
      memset(b, 0, sizeof *b);
      b->inst = i;
      b->col = c;
      ds = dn_day_start(days[c], view);
      de = dn_day_start(days[c] + 1, view);
      b->top = x->start > ds ? (int)((x->start - ds) / 60) : 0;
      b->bottom = x->end < de ? (int)((x->end - ds + 59) / 60) : (int)((de - ds) / 60);
      b->cont_before = x->start < ds;
      b->cont_after = x->end > de;
      if (b->bottom > 1440) b->bottom = 1440;
      if (b->top > 1440 - DN_LAYOUT_MIN) b->top = 1440 - DN_LAYOUT_MIN;
      if (b->bottom - b->top < DN_LAYOUT_MIN) b->bottom = b->top + DN_LAYOUT_MIN;
    }
  }
  out->nbox = nbox;
  out->nband = nb;
  /* the band's rows: longest first among those starting in the same column */
  if (nb) {
    int row_end[MAX_LANES], rows = 0;
    DnBandBox *sorted;
    if (!(keys = (Key *)dn_alloc((size_t)nb * sizeof *keys)) || !(sorted = (DnBandBox *)dn_alloc((size_t)nb * sizeof *sorted))) { dn_free(keys); dn_layout_free(out); return DN_ENOMEM; }
    for (i = 0; i < nb; i++) { keys[i].idx = i; keys[i].a = out->band[i].first; keys[i].b = -(out->band[i].last - out->band[i].first); keys[i].c = out->band[i].inst; }
    qsort(keys, (size_t)nb, sizeof *keys, key_cmp);
    for (i = 0; i < nb; i++) sorted[i] = out->band[keys[i].idx];
    for (i = 0; i < nb; i++) {
      int r;
      for (r = 0; r < rows; r++) if (row_end[r] < sorted[i].first) break;
      if (r == rows) { if (rows < MAX_LANES) rows++; else r = rows - 1; }
      row_end[r] = sorted[i].last;
      sorted[i].row = r;
    }
    dn_free(out->band);
    out->band = sorted;
    out->band_rows = rows;
    dn_free(keys);
    keys = NULL;
  }
  /* each day's boxes in lanes */
  if (nbox) {
    DnDayBox *sorted;
    int s;
    if (!(keys = (Key *)dn_alloc((size_t)nbox * sizeof *keys)) || !(sorted = (DnDayBox *)dn_alloc((size_t)nbox * sizeof *sorted))) { dn_free(keys); dn_layout_free(out); return DN_ENOMEM; }
    for (i = 0; i < nbox; i++) { keys[i].idx = i; keys[i].a = out->box[i].col; keys[i].b = out->box[i].top; keys[i].c = -out->box[i].bottom; }
    qsort(keys, (size_t)nbox, sizeof *keys, key_cmp);
    for (i = 0; i < nbox; i++) sorted[i] = out->box[keys[i].idx];
    dn_free(out->box);
    out->box = sorted;
    for (s = 0; s < nbox; ) {
      int e = s;
      while (e < nbox && sorted[e].col == sorted[s].col) e++;
      lanes_of(sorted + s, e - s);
      s = e;
    }
    dn_free(keys);
  }
  return DN_OK;
}
int dn_layout_month(const DnInstList *in, const long *days, int weeks, int max_lanes, DnLayout *out)
{
  int w, i, nb = 0, cap = 0;
  memset(out, 0, sizeof *out);
  if (weeks > 6) weeks = 6;
  if (max_lanes > MAX_LANES) max_lanes = MAX_LANES;
  for (w = 0; w < weeks; w++) {
    long ws = days[w * 7], we = days[w * 7 + 6];
    u8 occ[MAX_LANES][7];
    Key *keys;
    int nk = 0, k;
    memset(occ, 0, sizeof occ);
    if (!(keys = (Key *)dn_alloc((size_t)(in->n ? in->n : 1) * sizeof *keys))) { dn_layout_free(out); return DN_ENOMEM; }
    for (i = 0; i < in->n; i++) {
      const DnInst *x = &in->v[i];
      long a = x->day0 > ws ? x->day0 : ws, b = x->day1 < we ? x->day1 : we;
      if (a > b) continue;
      keys[nk].idx = i;
      keys[nk].a = a - ws;
      keys[nk].b = -(b - a);
      keys[nk].c = x->all_day ? -1 : (long)(x->start % 86400u);
      nk++;
    }
    qsort(keys, (size_t)nk, sizeof *keys, key_cmp);
    for (k = 0; k < nk; k++) {
      const DnInst *x = &in->v[keys[k].idx];
      int first = (int)keys[k].a, last = (int)(keys[k].a - keys[k].b), lane, col;
      for (lane = 0; lane < max_lanes; lane++) {
        for (col = first; col <= last; col++) if (occ[lane][col]) break;
        if (col > last) break;
      }
      if (lane >= max_lanes) {
        for (col = first; col <= last; col++) out->more[w * 7 + col]++;
        continue;
      }
      for (col = first; col <= last; col++) occ[lane][col] = 1;
      if (nb == cap) {
        int nc = cap ? cap * 2 : 32;
        DnBandBox *nv = (DnBandBox *)dn_realloc(out->band, (size_t)nc * sizeof *nv);
        if (!nv) { dn_free(keys); dn_layout_free(out); return DN_ENOMEM; }
        out->band = nv;
        cap = nc;
      }
      out->band[nb].inst = keys[k].idx;
      out->band[nb].week = w;
      out->band[nb].first = first;
      out->band[nb].last = last;
      out->band[nb].row = lane;
      out->band[nb].cont_before = x->day0 < ws;
      out->band[nb].cont_after = x->day1 > we;
      if (lane + 1 > out->band_rows) out->band_rows = lane + 1;
      nb++;
    }
    dn_free(keys);
  }
  out->nband = nb;
  return DN_OK;
}

/* ---- free/busy */
void dn_busy_free(DnBusyList *b) { dn_free(b->v); b->v = NULL; b->n = 0; }
static int rank_of(int type) { return type == DN_BUSY_OOF ? 4 : type == DN_BUSY_BUSY ? 3 : type == DN_BUSY_ELSEWHERE ? 2 : type == DN_BUSY_TENTATIVE ? 1 : 0; }
static const int type_of_rank[5] = { DN_BUSY_FREE, DN_BUSY_TENTATIVE, DN_BUSY_ELSEWHERE, DN_BUSY_BUSY, DN_BUSY_OOF };
typedef struct Edge { DnTime t; int d, rank; } Edge;
static int edge_cmp(const void *a, const void *b)
{
  const Edge *x = (const Edge *)a, *y = (const Edge *)b;
  if (x->t != y->t) return x->t < y->t ? -1 : 1;
  return x->d - y->d;     /* ends before starts at the same time */
}
static int declined(const DnItem *it, const char *const *me, int nme)
{
  int i, k;
  for (i = 0; i < it->natt; i++)
    for (k = 0; k < nme; k++)
      if (!dn_casecmp(it->att[i].addr, me[k])) return it->att[i].partstat == DN_PS_DECLINED;
  return 0;
}
int dn_cal_freebusy(const DnCalSet *set, DnTime from, DnTime to, const char *const *me, int nme, DnBusyList *out)
{
  DnInstList l;
  Edge *e;
  int i, ne = 0, r, cnt[5] = { 0, 0, 0, 0, 0 }, cur = 0, cap = 0;
  DnTime open_at = 0;
  memset(out, 0, sizeof *out);
  memset(&l, 0, sizeof l);
  for (i = 0; i < set->ncal; i++) {
    if (set->cal[i]->kind != DN_CAL_EVENTS) continue;
    {
      DnInstList one;
      int j;
      if ((r = dn_cal_instances(set, set->cal[i], from, to, &one))) { dn_insts_free(&l); return r; }
      for (j = 0; j < one.n; j++) {
        if (l.n == l.cap) {
          int nc = l.cap ? l.cap * 2 : 32;
          DnInst *nv = (DnInst *)dn_realloc(l.v, (size_t)nc * sizeof *nv);
          if (!nv) { dn_insts_free(&one); dn_insts_free(&l); return DN_ENOMEM; }
          l.v = nv;
          l.cap = nc;
        }
        l.v[l.n++] = one.v[j];
      }
      dn_insts_free(&one);
    }
  }
  if (!(e = (Edge *)dn_alloc((size_t)(l.n * 2 + 1) * sizeof *e))) { dn_insts_free(&l); return DN_ENOMEM; }
  for (i = 0; i < l.n; i++) {
    const DnInst *x = &l.v[i];
    int rk = rank_of(x->item->busy);
    DnTime s = x->start < from ? from : x->start, t = x->end > to ? to : x->end;
    if (!rk || x->item->status == DN_ST_CANCELLED || declined(x->item, me, nme) || t <= s) continue;
    e[ne].t = s; e[ne].d = 1; e[ne].rank = rk; ne++;
    e[ne].t = t; e[ne].d = -1; e[ne].rank = rk; ne++;
  }
  dn_insts_free(&l);
  qsort(e, (size_t)ne, sizeof *e, edge_cmp);
  for (i = 0; i < ne; i++) {
    int k, top;
    cnt[e[i].rank] += e[i].d;
    for (top = 4; top > 0 && cnt[top] <= 0; top--) ;
    if (top == cur) continue;
    if (cur && e[i].t > open_at) {
      /* close the period of rank cur */
      if (out->n && out->v[out->n - 1].end == open_at && out->v[out->n - 1].type == type_of_rank[cur]) out->v[out->n - 1].end = e[i].t;
      else {
        if (out->n == cap) {
          int nc = cap ? cap * 2 : 16;
          DnPeriod *nv = (DnPeriod *)dn_realloc(out->v, (size_t)nc * sizeof *nv);
          if (!nv) { dn_free(e); dn_busy_free(out); return DN_ENOMEM; }
          out->v = nv;
          cap = nc;
        }
        out->v[out->n].start = open_at;
        out->v[out->n].end = e[i].t;
        out->v[out->n].type = type_of_rank[cur];
        out->n++;
      }
    }
    k = top;
    cur = k;
    open_at = e[i].t;
  }
  dn_free(e);
  return DN_OK;
}
DnItem *dn_freebusy_item(const DnBusyList *b, DnTime from, DnTime to, const char *org, const char *attendee, DnTime now)
{
  DnItem *it = dn_item_new(DN_ITEM_FREEBUSY);
  if (!it) return NULL;
  it->start = dn_ct_utc(from);
  it->end = dn_ct_utc(to);
  it->stamp = now;
  if ((b->n && !(it->fb = (DnPeriod *)dn_alloc((size_t)b->n * sizeof *it->fb))) || (org && !(it->org_addr = dn_strdup(org))) ||
      (attendee && dn_item_add_attendee(it, attendee, NULL, DN_ROLE_REQ, DN_PS_ACCEPTED, 0))) { dn_item_free(it); return NULL; }
  if (b->n) memcpy(it->fb, b->v, (size_t)b->n * sizeof *it->fb);
  it->nfb = b->n;
  return it;
}
int dn_find_times(const DnBusyList *lists, int n, DnTime from, DnTime to, long len, int tentative_ok,
                  u32 workdays, int day_start, int day_end, int step, const DnZone *view, DnTime *out, int max)
{
  DnTime t;
  int k = 0;
  DnWall w;
  if (!view) view = dn_zone_utc();
  if (step < 5) step = 5;
  if (!workdays) workdays = 0x3E;
  if (len <= 0 || from >= to) return 0;
  /* the first step mark at or after from */
  w = dn_zone_wall(view, from);
  {
    long m = (w.sec + 59) / 60;
    m = (m + step - 1) / step * step;
    w.sec = 0;
    w = dn_wall_add(w, m * 60);
  }
  for (t = dn_zone_to_utc(view, w); t && t + (DnTime)len <= to && k < max; ) {
    DnWall lw = dn_zone_wall(view, t);
    int mins = (int)(lw.sec / 60), ok = 1, i, j;
    if (!(workdays & (1u << dn_wday(lw.day))) || mins < day_start || mins + len / 60 > day_end) ok = 0;
    for (i = 0; i < n && ok; i++)
      for (j = 0; j < lists[i].n && ok; j++) {
        const DnPeriod *p = &lists[i].v[j];
        if (p->type == DN_BUSY_FREE || (tentative_ok && p->type == DN_BUSY_TENTATIVE)) continue;
        if (p->start < t + (DnTime)len && p->end > t) ok = 0;
      }
    if (ok) out[k++] = t;
    lw = dn_wall_add(lw, (long)step * 60);
    t = dn_zone_to_utc(view, lw);
  }
  return k;
}

/* ---- reminders */
void dn_reminders_free(DnReminderList *l) { dn_free(l->v); l->v = NULL; l->n = 0; }
static int rem_add(DnReminderList *l, int *cap, DnItem *it, DnCal *c, DnTime when, DnTime start, int alarm)
{
  if (l->n >= 2000) return DN_OK;
  if (l->n == *cap) {
    int nc = *cap ? *cap * 2 : 16;
    DnReminder *nv = (DnReminder *)dn_realloc(l->v, (size_t)nc * sizeof *nv);
    if (!nv) return DN_ENOMEM;
    l->v = nv;
    *cap = nc;
  }
  l->v[l->n].item = it;
  l->v[l->n].cal = c;
  l->v[l->n].when = when;
  l->v[l->n].start = start;
  l->v[l->n].alarm = alarm;
  l->n++;
  return DN_OK;
}
static int rem_cmp(const void *a, const void *b)
{
  const DnReminder *x = (const DnReminder *)a, *y = (const DnReminder *)b;
  if (x->when != y->when) return x->when < y->when ? -1 : 1;
  return x->start < y->start ? -1 : x->start > y->start;
}
int dn_cal_reminders(const DnCalSet *set, DnTime after, DnTime until, DnReminderList *out)
{
  int i, j, a, r = DN_OK, cap = 0;
  memset(out, 0, sizeof *out);
  for (i = 0; i < set->ncal && !r; i++) {
    DnCal *c = set->cal[i];
    for (j = 0; j < c->n && !r; j++) {
      DnItem *it = c->item[j];
      long lo = 0, hi = 0;
      if (!it->nalarm || it->status == DN_ST_CANCELLED) continue;
      if (it->kind == DN_ITEM_TODO && (it->status == DN_ST_COMPLETED || it->completed)) continue;
      /* absolute ones */
      for (a = 0; a < it->nalarm && !r; a++) {
        DnAlarm *al = &it->alarm[a];
        if (al->at && al->at > after && al->at <= until && al->ack < al->at) r = rem_add(out, &cap, it, c, al->at, dn_ct_time(it->kind == DN_ITEM_TODO && it->end.kind ? &it->end : &it->start, set->view), a);
        if (!al->at) { if (al->offset < lo) lo = al->offset; if (al->offset > hi) hi = al->offset; }
      }
      if (r) break;
      if (it->kind == DN_ITEM_EVENT && (it->rid.kind == DN_CT_NONE || !has_master(c->item, c->n, it))) {
        DnInstList l;
        int k;
        DnTime f = after > (DnTime)hi + 86400u * 2 ? after - (DnTime)hi - 86400u * 2 : 0, t = until + (DnTime)(-lo) + 1;
        if (t < until) t = 0xFFFFFFFFu;
        memset(&l, 0, sizeof l);
        if ((r = dn_item_instances(it, c, c->item, c->n, set->view, f, t, &l))) break;
        for (k = 0; k < l.n && !r; k++) {
          DnItem *x = l.v[k].item;
          for (a = 0; a < x->nalarm && !r; a++) {
            const DnAlarm *al = &x->alarm[a];
            DnTime base, when;
            if (al->at) continue;
            base = al->related_end ? l.v[k].end : l.v[k].start;
            if (al->offset < 0 && base < (DnTime)(-al->offset)) continue;
            when = base + (DnTime)al->offset;
            if (when > after && when <= until && al->ack < when) r = rem_add(out, &cap, x, c, when, l.v[k].start, a);
          }
        }
        dn_insts_free(&l);
      } else if (it->kind == DN_ITEM_TODO) {
        for (a = 0; a < it->nalarm && !r; a++) {
          const DnAlarm *al = &it->alarm[a];
          const DnCalTime *bt = al->related_end || it->start.kind == DN_CT_NONE ? &it->end : &it->start;
          DnTime base, when;
          if (al->at || bt->kind == DN_CT_NONE) continue;
          base = dn_ct_time(bt, set->view);
          if (al->offset < 0 && base < (DnTime)(-al->offset)) continue;
          when = base + (DnTime)al->offset;
          if (when > after && when <= until && al->ack < when) r = rem_add(out, &cap, it, c, when, base, a);
        }
      }
    }
  }
  if (r) { dn_reminders_free(out); return r; }
  if (out->n > 1) qsort(out->v, (size_t)out->n, sizeof *out->v, rem_cmp);
  return DN_OK;
}
int dn_cal_dismiss(DnCalSet *set, DnCal *c, DnItem *it, DnTime upto)
{
  int a;
  for (a = 0; a < it->nalarm; a++) if (it->alarm[a].ack < upto) it->alarm[a].ack = upto;
  c->dirty = 1;
  return DN_OK;
}
int dn_cal_snooze(DnCalSet *set, DnCal *c, DnItem *it, DnTime until)
{
  int a, k = 0;
  DnTime ack = 0;
  /* snoozes already dismissed go */
  for (a = 0; a < it->nalarm; a++) if (it->alarm[a].ack > ack) ack = it->alarm[a].ack;
  for (a = 0; a < it->nalarm; a++) {
    if (it->alarm[a].at && it->alarm[a].at <= ack) { dn_free(it->alarm[a].text); continue; }
    it->alarm[k++] = it->alarm[a];
  }
  it->nalarm = k;
  if (it->nalarm >= 32) return DN_ELIMIT;
  {
    DnAlarm *na = (DnAlarm *)dn_realloc(it->alarm, (size_t)(it->nalarm + 1) * sizeof *na);
    if (!na) return DN_ENOMEM;
    it->alarm = na;
    memset(&na[it->nalarm], 0, sizeof *na);
    na[it->nalarm].at = until;
    it->nalarm++;
  }
  c->dirty = 1;
  return DN_OK;
}

/* ---- search */
static void hay_add(DnBuf *b, const char *s) { if (s && *s) { dn_buf_adds(b, s); dn_buf_addc(b, '\n'); } }
int dn_cal_search(const DnCalSet *set, u32 kinds, const char *q, DnHit **out, int *n)
{
  char **w;
  int nw, i, j, k, cap = 0, r;
  DnBuf h;
  *out = NULL;
  *n = 0;
  if ((r = dn_pim_words(q, &w, &nw))) return r;
  dn_buf_init(&h);
  for (i = 0; i < set->ncal; i++) {
    DnCal *c = set->cal[i];
    if (!(kinds & (1u << c->kind))) continue;
    for (j = 0; j < c->n; j++) {
      DnItem *it = c->item[j];
      dn_buf_clear(&h);
      hay_add(&h, it->summary); hay_add(&h, it->location); hay_add(&h, it->description);
      hay_add(&h, it->org_name); hay_add(&h, it->org_addr); hay_add(&h, it->activity);
      for (k = 0; k < it->natt; k++) { hay_add(&h, it->att[k].name); hay_add(&h, it->att[k].addr); }
      for (k = 0; k < it->ncat; k++) hay_add(&h, it->cat[k]);
      if (h.oom) { r = DN_ENOMEM; goto done; }
      if (!dn_pim_match((const char *const *)w, nw, dn_buf_str(&h))) continue;
      if (*n == cap) {
        int nc = cap ? cap * 2 : 16;
        DnHit *nv = (DnHit *)dn_realloc(*out, (size_t)nc * sizeof *nv);
        if (!nv) { r = DN_ENOMEM; goto done; }
        *out = nv;
        cap = nc;
      }
      (*out)[*n].cal = c;
      (*out)[*n].item = it;
      (*n)++;
    }
  }
done:
  dn_buf_free(&h);
  dn_ic_strings_free(w, nw);
  if (r) { dn_free(*out); *out = NULL; *n = 0; }
  return r;
}
