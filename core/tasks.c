/* tasks.c - see tasks.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "tasks.h"
#include "summary.h"
#include "charset.h"
#include "datetime.h"

static const DnZone *zone_of(const DnCalSet *set) { return set->view ? set->view : dn_zone_utc(); }
static long today_of(DnTime now, const DnZone *view) { return dn_zone_wall(view, now).day; }

DnItem *dn_task_new(DnCalSet *set, DnCal *list, const char *title, DnTime now)
{
  DnItem *t;
  if (!list && !(list = dn_cal_default(set, DN_CAL_TASKS))) return NULL;
  if (!(t = dn_item_new(DN_ITEM_TODO))) return NULL;
  t->status = DN_ST_NEEDS_ACTION;
  if (dn_item_set(&t->summary, title ? title : "")) { dn_item_free(t); return NULL; }
  if (dn_cal_put(set, list, t, now, NULL)) return NULL;
  return t;
}
int dn_task_done(const DnItem *t) { return t->status == DN_ST_COMPLETED || t->completed != 0; }
DnTime dn_task_due(const DnItem *t, const DnZone *view)
{
  if (t->end.kind == DN_CT_NONE) return 0;
  if (t->end.kind == DN_CT_DATE) return dn_day_start(t->end.w.day + 1, view) - 1;
  return dn_ct_time(&t->end, view);
}
static long due_day(const DnItem *t, const DnZone *view)
{
  if (t->end.kind == DN_CT_NONE) return -100000L;
  if (t->end.kind == DN_CT_DATE) return t->end.w.day;
  return dn_ct_wall(&t->end, view).day;
}
static long week_first(long day, int week_start) { return day - ((dn_wday(day) - week_start + 7) % 7); }
static long last_workday(long ws, u32 workdays)
{
  int i;
  for (i = 6; i >= 0; i--) if (workdays & (1u << dn_wday(ws + i))) return ws + i;
  return ws + 6;
}
static long first_workday(long ws, u32 workdays)
{
  int i;
  for (i = 0; i < 7; i++) if (workdays & (1u << dn_wday(ws + i))) return ws + i;
  return ws;
}
int dn_task_follow_up(DnCalSet *set, DnCal *c, DnItem *t, int when, long custom_start, long custom_due,
                      DnTime now, int week_start, u32 workdays)
{
  const DnZone *view = zone_of(set);
  long today = today_of(now, view), ws = week_first(today, week_start), s = -100000L, d = -100000L;
  if (!workdays) workdays = 0x3E;
  switch (when) {
  case DN_FOLLOW_TODAY: s = d = today; break;
  case DN_FOLLOW_TOMORROW: s = d = today + 1; break;
  case DN_FOLLOW_THIS_WEEK:
    d = last_workday(ws, workdays);
    if (d < today) d = today;
    s = today + 2 < d ? today + 2 : d;
    break;
  case DN_FOLLOW_NEXT_WEEK: s = first_workday(ws + 7, workdays); d = last_workday(ws + 7, workdays); break;
  case DN_FOLLOW_NO_DATE: break;
  case DN_FOLLOW_CUSTOM: s = custom_start; d = custom_due; break;
  default: return DN_EINVAL;
  }
  if (s != -100000L) t->start = dn_ct_date(s); else t->start.kind = DN_CT_NONE;
  if (d != -100000L) t->end = dn_ct_date(d); else t->end.kind = DN_CT_NONE;
  if (s != -100000L && d != -100000L && s > d) t->start = t->end;
  return dn_cal_changed(set, c, t, now);
}
static void mark_done(DnItem *t, DnTime now)
{
  t->status = DN_ST_COMPLETED;
  t->percent = 100;
  t->completed = now;
}
int dn_task_complete(DnCalSet *set, DnCal *c, DnItem *t, DnTime now, DnItem **done)
{
  const DnZone *view = zone_of(set);
  DnCalTime *anchor, occ;
  if (done) *done = NULL;
  if (t->rrule) {
    DnItem *copy = dn_item_dup(t);
    int r;
    if (!copy) return DN_ENOMEM;
    dn_free(copy->rrule); copy->rrule = NULL;
    dn_free(copy->uid); copy->uid = NULL;
    dn_free(copy->msgid); copy->msgid = NULL;
    copy->nrdate = copy->nexdate = 0;
    dn_free(copy->rdate); copy->rdate = NULL;
    dn_free(copy->exdate); copy->exdate = NULL;
    copy->stamp = copy->created = copy->modified = 0;
    mark_done(copy, now);
    if ((r = dn_cal_put(set, c, copy, now, NULL))) return r;
    if (done) *done = copy;
    anchor = t->start.kind != DN_CT_NONE ? &t->start : &t->end;
    if (anchor->kind != DN_CT_NONE && (!t->rrule->count || t->rrule->count > 1) &&
        dn_item_next(t, view, dn_ct_time(anchor, view) + 1, &occ) == DN_OK) {
      long delta_days = occ.w.day - anchor->w.day;
      long delta = dn_wall_diff(occ.w, anchor->w);
      DnCalTime *o[2];
      int i;
      o[0] = &t->start;
      o[1] = &t->end;
      for (i = 0; i < 2; i++) {
        if (o[i]->kind == DN_CT_NONE) continue;
        if (o[i]->kind == DN_CT_DATE) o[i]->w.day += delta_days;
        else o[i]->w = dn_wall_add(o[i]->w, delta);
      }
      if (t->rrule->count) t->rrule->count--;
      t->percent = 0;
      t->status = DN_ST_NEEDS_ACTION;
      for (i = 0; i < t->nalarm; i++) t->alarm[i].ack = 0;
      return dn_cal_changed(set, c, t, now);
    }
  }
  mark_done(t, now);
  return dn_cal_changed(set, c, t, now);
}
int dn_task_uncomplete(DnCalSet *set, DnCal *c, DnItem *t, DnTime now)
{
  t->status = DN_ST_NEEDS_ACTION;
  t->completed = 0;
  if (t->percent >= 100) t->percent = 0;
  return dn_cal_changed(set, c, t, now);
}

static const char *const group_labels[] = { "Overdue", "Today", "Tomorrow", "This Week", "Next Week", "Later", "No Date", "Completed" };
const char *dn_task_group_label(int g) { return g >= 0 && g <= DN_TG_COMPLETED ? group_labels[g] : ""; }
int dn_task_group(const DnItem *t, DnTime now, const DnZone *view, int week_start)
{
  long today = today_of(now, view), d = due_day(t, view), ws = week_first(today, week_start);
  if (dn_task_done(t)) return DN_TG_COMPLETED;
  if (d == -100000L) return DN_TG_NODATE;
  if (d < today) return DN_TG_OVERDUE;
  if (d == today) return DN_TG_TODAY;
  if (d == today + 1) return DN_TG_TOMORROW;
  if (d <= ws + 6) return DN_TG_THIS_WEEK;
  if (d <= ws + 13) return DN_TG_NEXT_WEEK;
  return DN_TG_LATER;
}

typedef struct TKey { long due; int imp; char *title; DnHit hit; } TKey;
static int tkey_cmp(const void *a, const void *b)
{
  const TKey *x = (const TKey *)a, *y = (const TKey *)b;
  int r;
  if (x->due != y->due) return x->due < y->due ? -1 : 1;
  if (x->imp != y->imp) return x->imp < y->imp ? -1 : 1;
  if ((r = strcmp(x->title, y->title))) return r;
  return x->hit.item->id < y->hit.item->id ? -1 : x->hit.item->id > y->hit.item->id;
}
static int imp_rank(const DnItem *t) { int i = dn_item_importance(t); return i == DN_IMP_HIGH ? 0 : i == DN_IMP_LOW ? 2 : 1; }
int dn_tasks_list(const DnCalSet *set, const DnCal *list, int filter, DnTime now, DnHit **out, int *n)
{
  const DnZone *view = zone_of(set);
  long today = today_of(now, view);
  TKey *k = NULL;
  int i, j, nk = 0, cap = 0, r = DN_OK;
  *out = NULL;
  *n = 0;
  for (i = 0; i < set->ncal && !r; i++) {
    DnCal *c = set->cal[i];
    if (list ? c != list : c->kind != DN_CAL_TASKS) continue;
    for (j = 0; j < c->n && !r; j++) {
      DnItem *t = c->item[j];
      long d;
      int done, ok;
      if (t->kind != DN_ITEM_TODO) continue;
      d = due_day(t, view);
      done = dn_task_done(t);
      switch (filter) {
      case DN_TF_ALL: ok = 1; break;
      case DN_TF_COMPLETED: ok = done; break;
      case DN_TF_OVERDUE: ok = !done && d != -100000L && d < today; break;
      case DN_TF_TODAY: ok = !done && d != -100000L && d <= today; break;
      case DN_TF_NEXT7: ok = !done && d != -100000L && d >= today && d < today + 7; break;
      case DN_TF_NODATE: ok = !done && d == -100000L; break;
      case DN_TF_HIGH: ok = !done && dn_item_importance(t) == DN_IMP_HIGH; break;
      case DN_TF_FLAGGED: ok = !done && t->msgid; break;
      default: ok = !done; break;
      }
      if (!ok) continue;
      if (nk == cap) {
        int nc = cap ? cap * 2 : 32;
        TKey *nv = (TKey *)dn_realloc(k, (size_t)nc * sizeof *nv);
        if (!nv) { r = DN_ENOMEM; break; }
        k = nv;
        cap = nc;
      }
      {
        DnBuf f;
        dn_buf_init(&f);
        dn_fold(t->summary ? t->summary : "", t->summary ? strlen(t->summary) : 0, &f);
        if (f.oom || !(k[nk].title = dn_strdup(dn_buf_str(&f)))) { dn_buf_free(&f); r = DN_ENOMEM; break; }
        dn_buf_free(&f);
      }
      k[nk].due = d == -100000L ? 0x7FFFFFFFL : d;
      k[nk].imp = imp_rank(t);
      k[nk].hit.cal = c;
      k[nk].hit.item = t;
      nk++;
    }
  }
  if (!r && nk) {
    qsort(k, (size_t)nk, sizeof *k, tkey_cmp);
    if (!(*out = (DnHit *)dn_alloc((size_t)nk * sizeof **out))) r = DN_ENOMEM;
    else { for (i = 0; i < nk; i++) (*out)[i] = k[i].hit; *n = nk; }
  }
  for (i = 0; i < nk; i++) dn_free(k[i].title);
  dn_free(k);
  return r;
}

const char *dn_task_status_label(const DnItem *t)
{
  if (dn_task_done(t)) return "Completed";
  if (t->status == DN_ST_CANCELLED) return "Deferred";
  if (t->status == DN_ST_IN_PROCESS || t->percent > 0) return "In Progress";
  return "Not Started";
}
static void put_day(DnBuf *out, const char *label, const DnCalTime *t, const DnZone *view)
{
  int y, m, d;
  if (t->kind == DN_CT_NONE) return;
  dn_civil_from_days(t->kind == DN_CT_DATE ? t->w.day : dn_ct_wall(t, view).day, &y, &m, &d);
  dn_buf_printf(out, "%s: %04d-%02d-%02d\n", label, y, m, d);
}
int dn_task_status_report(const DnItem *t, const DnZone *view, DnBuf *out)
{
  if (!view) view = dn_zone_utc();
  dn_buf_printf(out, "Subject: %s\n", t->summary ? t->summary : "");
  put_day(out, "Start date", &t->start, view);
  put_day(out, "Due date", &t->end, view);
  dn_buf_printf(out, "Status: %s\n", dn_task_status_label(t));
  dn_buf_printf(out, "%% Complete: %d%%\n", dn_task_done(t) ? 100 : t->percent);
  if (t->completed) { DnCalTime c = dn_ct_utc(t->completed); put_day(out, "Date completed", &c, view); }
  dn_buf_printf(out, "Priority: %s\n", dn_item_importance(t) == DN_IMP_HIGH ? "High" : dn_item_importance(t) == DN_IMP_LOW ? "Low" : "Normal");
  if (t->description && *t->description) dn_buf_printf(out, "\n%s\n", t->description);
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* ---- flagged messages */
int dn_task_from_message(DnCalSet *set, DnCal *list, DnStore *s, DnFolder *f, u32 msg, DnTime now, DnItem **out)
{
  const DnZone *view = zone_of(set);
  DnMsg *m;
  DnBuf raw;
  DnSummary sm;
  DnItem *t, *have;
  DnCal *in;
  int r;
  long day;
  *out = NULL;
  if ((r = dn_folder_load(s, f))) return r;
  if (!(m = dn_msg_get(f, msg))) return DN_ENOTFOUND;
  dn_buf_init(&raw);
  if ((r = dn_msg_read(s, f, msg, &raw))) { dn_buf_free(&raw); return r; }
  if (raw.oom) { dn_buf_free(&raw); return DN_ENOMEM; }
  memset(&sm, 0, sizeof sm);
  r = dn_summarize(raw.p ? raw.p : "", raw.n, &sm);
  dn_buf_free(&raw);
  if (r) return r;
  if (sm.msgid && sm.msgid[0] && (have = dn_task_for_message(set, sm.msgid, &in))) { dn_summary_free(&sm); *out = have; return DN_OK; }
  if (!(t = dn_task_new(set, list, sm.subject && sm.subject[0] ? sm.subject : "(no subject)", now))) { dn_summary_free(&sm); return DN_ENOMEM; }
  if (sm.msgid && sm.msgid[0] && dn_item_set(&t->msgid, sm.msgid)) { dn_summary_free(&sm); return DN_ENOMEM; }
  dn_summary_free(&sm);
  m = dn_msg_get(f, msg);
  day = m && m->due ? dn_zone_wall(view, m->due).day : today_of(now, view);
  t->start = t->end = dn_ct_date(day);
  if (m && m->flags & MF_IMP_MASK) dn_item_set_importance(t, DN_MSG_IMP(m));
  if ((r = dn_msg_set_flags(s, f, msg, MF_FLAGGED, MF_COMPLETE))) return r;
  if (m && !m->due && (r = dn_msg_set_due(s, f, msg, dn_task_due(t, view)))) return r;
  *out = t;
  return DN_OK;
}
static int find_in(DnFolder *f, DnHash h, u32 *msg)
{
  int i;
  for (i = 0; i < f->nmsg; i++)
    if (!(f->msg[i].flags & MF_GONE) && dn_hash_eq(f->msg[i].msgid, h)) { *msg = f->msg[i].id; return 1; }
  return 0;
}
int dn_task_message(DnStore *s, const DnItem *t, DnFolder **f, u32 *msg)
{
  DnHash h;
  int i, pass;
  if (!t->msgid || !t->msgid[0]) return DN_ENOTFOUND;
  h = dn_id_hash(t->msgid);
  /* folders already read first, then the rest */
  for (pass = 0; pass < 2; pass++)
    for (i = 0; i < s->nfold; i++) {
      DnFolder *x = s->fold[i];
      if (pass == 0 ? !x->loaded : x->loaded) continue;
      if (pass == 1 && dn_folder_load(s, x)) continue;
      if (find_in(x, h, msg)) { *f = x; return DN_OK; }
    }
  return DN_ENOTFOUND;
}
int dn_task_sync_message(DnStore *s, const DnItem *t)
{
  DnFolder *f;
  u32 msg;
  int r;
  if ((r = dn_task_message(s, t, &f, &msg))) return r;
  if (dn_task_done(t)) return dn_msg_set_flags(s, f, msg, MF_FLAGGED | MF_COMPLETE, 0);
  if ((r = dn_msg_set_flags(s, f, msg, MF_FLAGGED, MF_COMPLETE))) return r;
  return dn_msg_set_due(s, f, msg, t->end.kind == DN_CT_NONE ? 0 : dn_task_due(t, dn_zone_utc()));
}
DnItem *dn_task_for_message(const DnCalSet *set, const char *msgid, DnCal **in)
{
  int i, j;
  if (!msgid || !*msgid) return NULL;
  for (i = 0; i < set->ncal; i++) {
    DnCal *c = set->cal[i];
    if (c->kind != DN_CAL_TASKS) continue;
    for (j = 0; j < c->n; j++) if (c->item[j]->msgid && !strcmp(c->item[j]->msgid, msgid)) { if (in) *in = c; return c->item[j]; }
  }
  return NULL;
}

/* ---- notes */
static int note_text(DnItem *n, const char *text)
{
  const char *nl;
  size_t k;
  char *first;
  if (!text) text = "";
  nl = strchr(text, '\n');
  k = nl ? (size_t)(nl - text) : strlen(text);
  k = dn_utf8_cut(text, k, 80);
  if (!(first = dn_strndup(text, k))) return DN_ENOMEM;
  if (dn_item_set(&n->description, text)) { dn_free(first); return DN_ENOMEM; }
  dn_free(n->summary);
  n->summary = first;
  return DN_OK;
}
DnItem *dn_note_new(DnCalSet *set, DnCal *c, const char *text, const char *color, DnTime now)
{
  DnItem *n;
  if (!c && !(c = dn_cal_default(set, DN_CAL_NOTES))) return NULL;
  if (!(n = dn_item_new(DN_ITEM_JOURNAL))) return NULL;
  if (note_text(n, text) || dn_item_set(&n->color, color ? color : "yellow")) { dn_item_free(n); return NULL; }
  n->start = dn_ct_utc(now);
  if (dn_cal_put(set, c, n, now, NULL)) return NULL;
  return n;
}
int dn_note_set_text(DnCalSet *set, DnCal *c, DnItem *note, const char *text, DnTime now)
{
  int r = note_text(note, text);
  if (r) return r;
  return dn_cal_changed(set, c, note, now);
}
static int hit_cmp_modified(const void *a, const void *b)
{
  const DnHit *x = (const DnHit *)a, *y = (const DnHit *)b;
  if (x->item->modified != y->item->modified) return x->item->modified > y->item->modified ? -1 : 1;
  return x->item->id < y->item->id ? -1 : x->item->id > y->item->id;
}
static int hit_cmp_start(const void *a, const void *b)
{
  const DnHit *x = (const DnHit *)a, *y = (const DnHit *)b;
  DnTime p = dn_ct_time(&x->item->start, NULL), q = dn_ct_time(&y->item->start, NULL);
  if (p != q) return p < q ? -1 : 1;
  return x->item->id < y->item->id ? -1 : x->item->id > y->item->id;
}
static int collect(const DnCalSet *set, int kind, DnTime from, DnTime to, DnHit **out, int *n)
{
  int i, j, cap = 0;
  *out = NULL;
  *n = 0;
  for (i = 0; i < set->ncal; i++) {
    DnCal *c = set->cal[i];
    if (c->kind != kind) continue;
    for (j = 0; j < c->n; j++) {
      DnItem *it = c->item[j];
      if (it->kind != DN_ITEM_JOURNAL) continue;
      if (from < to) {
        DnTime s = dn_ct_time(&it->start, set->view);
        if (s < from || s >= to) continue;
      }
      if (*n == cap) {
        int nc = cap ? cap * 2 : 16;
        DnHit *nv = (DnHit *)dn_realloc(*out, (size_t)nc * sizeof *nv);
        if (!nv) { dn_free(*out); *out = NULL; *n = 0; return DN_ENOMEM; }
        *out = nv;
        cap = nc;
      }
      (*out)[*n].cal = c;
      (*out)[*n].item = it;
      (*n)++;
    }
  }
  return DN_OK;
}
int dn_notes_list(const DnCalSet *set, DnHit **out, int *n)
{
  int r = collect(set, DN_CAL_NOTES, 0, 0, out, n);
  if (!r && *n > 1) qsort(*out, (size_t)*n, sizeof **out, hit_cmp_modified);
  return r;
}

/* ---- the journal */
DnItem *dn_journal_new(DnCalSet *set, DnCal *c, const char *subject, const char *activity, DnTime start,
                       long minutes, const char *text, DnTime now)
{
  DnItem *j;
  if (!c && !(c = dn_cal_default(set, DN_CAL_JOURNAL))) return NULL;
  if (!(j = dn_item_new(DN_ITEM_JOURNAL))) return NULL;
  if (dn_item_set(&j->summary, subject ? subject : "") || (activity && dn_item_set(&j->activity, activity)) ||
      (text && dn_item_set(&j->description, text))) { dn_item_free(j); return NULL; }
  j->start = dn_ct_utc(start);
  if (minutes > 0) j->end = dn_ct_utc(start + (DnTime)minutes * 60u);
  if (dn_cal_put(set, c, j, now, NULL)) return NULL;
  return j;
}
int dn_journal_list(const DnCalSet *set, DnTime from, DnTime to, DnHit **out, int *n)
{
  int r = collect(set, DN_CAL_JOURNAL, from, to, out, n);
  if (!r && *n > 1) qsort(*out, (size_t)*n, sizeof **out, hit_cmp_start);
  return r;
}
