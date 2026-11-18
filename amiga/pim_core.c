/*
 * pim_core.c - amiga/pim.h on the calendar, contacts and tasks core (core/calendar.c, contacts.c,
 * tasks.c, itip.c): the collections and address books opened with the store the first time they are
 * asked for, the calendar shown in the user's zone (a fixed offset: the Amiga's Locale knows no
 * more), saved as they change and at the end. The editors' forms (PimEventForm, PimContactForm,
 * PimTaskForm) are made from the items and put back into them here, so what the windows show and
 * change is tested natively (tests/pimuitest.c). Address completion takes the core's people first
 * (contacts and who was mailed), then whoever the folders opened show. No AmigaOS calls.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "pim.h"
#include "cs_lang.h"
#include "../core/calendar.h"
#include "../core/contacts.h"
#include "../core/tasks.h"
#include "../core/itip.h"
#include "../core/header.h"
#include "../core/mime.h"
#include "../core/charset.h"
#include "../core/datetime.h"
#include "../core/dav.h"

extern DnTime dp_now(void);
extern int dp_tzoff(void), dp_week_start(void);

static DnStore *opened;
static DnCalSet cals;
static DnPeople ppl;
static DnZone zone;
static int zone_set;
static DnInstList insts;
static DnHit *hits; static int nhits;
static DnPeopleHit *phits; static int nphits;
/* other people's free/busy time that came in files (VFREEBUSY), kept in freebusy.ics: the calendars
   don't keep it */
static DnItem **fbs; static int nfb;
static void fb_free(void) { int i; for (i = 0; i < nfb; i++) dn_item_free(fbs[i]); dn_free(fbs); fbs = NULL; nfb = 0; }
static int fb_take(const char *ics, size_t n)
{
  DnIcal ic;
  int i, j, k = 0;
  if (dn_ical_read(ics, n, &ic)) return 0;
  for (i = 0; i < ic.n; i++) {
    DnItem *it = ic.item[i], **nv;
    const char *who;
    if (it->kind != DN_ITEM_FREEBUSY) continue;
    who = it->natt ? it->att[0].addr : it->org_addr;
    if (!who || !*who) continue;
    for (j = 0; j < nfb; j++) {
      const char *w = fbs[j]->natt ? fbs[j]->att[0].addr : fbs[j]->org_addr;
      if (w && dn_addr_same(w, who)) break;
    }
    if (j < nfb) { dn_item_free(fbs[j]); fbs[j] = it; ic.item[i] = NULL; k++; continue; }
    if (nfb >= 200 || !(nv = (DnItem **)dn_realloc(fbs, (size_t)(nfb + 1) * sizeof *nv))) continue;
    fbs = nv; fbs[nfb++] = it; ic.item[i] = NULL; k++;
  }
  for (i = 0; i < ic.n; i++) if (ic.item[i]) { dn_item_free(ic.item[i]); ic.item[i] = NULL; }
  ic.n = 0;
  dn_ical_free(&ic);
  return k;
}

void pim_set_zone(int minutes) { dn_zone_fixed(&zone, "Local", minutes); zone_set = 1; if (opened) cals.view = &zone; }
static int ensure(DnStore *s)
{
  if (opened == s) return 1;
  pim_close();
  if (!zone_set) pim_set_zone(dp_tzoff());
  if (dn_cals_open(s, &cals)) return 0;
  if (dn_people_open(s, &ppl)) { dn_cals_close(&cals); return 0; }
  cals.view = &zone;
  opened = s;
  {
    char *d;
    size_t n;
    if (!dn_pim_file_read(s, "freebusy", "ics", &d, &n)) { fb_take(d, n); dn_free(d); }
  }
  return 1;
}
int pim_dav_sets(DnStore *s, DnCalSet **c, DnPeople **p)
{
  if (!ensure(s)) return 0;
  dn_insts_free(&insts);
  dn_free(hits); hits = NULL; nhits = 0;
  dn_free(phits); phits = NULL; nphits = 0;
  *c = &cals;
  *p = &ppl;
  return 1;
}
int pim_dav_synced(DnStore *s, int book, u32 id) { return dn_dav_section_of(s, book, id) != NULL; }
void pim_close(void)
{
  if (!opened) return;
  dn_insts_free(&insts);
  dn_free(hits); hits = NULL; nhits = 0;
  dn_free(phits); phits = NULL; nphits = 0;
  dn_cals_close(&cals);
  dn_people_close(&ppl);
  fb_free();
  opened = NULL;
}
/* a word of the interface (Latin-1, from tr()) in UTF-8, for what goes into mail: four at a time */
static const char *tru(const char *english)
{
  static char b[4][200];
  static int k;
  char *o = b[k++ & 3];
  DnBuf u;
  const char *l = tr(english);
  dn_buf_init(&u);
  dn_latin1_to_utf8(l, strlen(l), &u);
  dn_strlcpy(o, dn_buf_str(&u), sizeof b[0]);
  dn_buf_free(&u);
  return o;
}
static void save(void) { if (opened) { dn_cals_save(&cals); dn_people_save(&ppl); dn_store_save(opened); } }

/* the ids pim.h hands out: an item's id in its collection with the collection's (calendar, task
   list, address book) above it, as ids are only unique in their collection */
#define KEY(coll, item) (((u32)(coll) << 20) | ((u32)(item) & 0xFFFFFu))
#define KCOLL(k) ((u32)(k) >> 20)
#define KITEM(k) ((u32)(k) & 0xFFFFFu)

/* ---------------------------------------------------------------- small helpers */
static int my_addrs(DnStore *s, const char **me, int max)
{
  int i, n = 0;
  for (i = 0; i < s->nacc && n < max; i++) if (s->acc[i]->address && s->acc[i]->address[0]) me[n++] = s->acc[i]->address;
  return n;
}
static int is_me(DnStore *s, const char *addr)
{
  const char *me[16];
  int n = my_addrs(s, me, 16), i;
  if (!addr || !*addr) return 0;
  for (i = 0; i < n; i++) if (dn_addr_same(me[i], addr)) return 1;
  return 0;
}
static const DnZone *zone_named(const char *name)
{
  const DnZone *z = name && *name ? dn_zone_find(name) : NULL;
  return z ? z : &zone;
}
DnTime pim_zone_time(const char *name, long day, int minutes)
{
  const DnZone *z = zone_named(name);
  DnWall w;
  w.day = day; w.sec = minutes * 60;
  return dn_zone_to_utc(z, w);
}
void pim_zone_split(const char *name, DnTime t, long *day, int *minutes)
{
  DnWall w = dn_zone_wall(zone_named(name), t);
  *day = w.day; *minutes = (int)(w.sec / 60);
}
int pim_zone_count(void) { return dn_zone_count(); }
const char *pim_zone_name(int i) { const DnZone *z = dn_zone_at(i); return z ? z->name : ""; }
int pim_zone_find(const char *name)
{
  int i, n = dn_zone_count();
  if (!name || !*name) return -1;
  for (i = 0; i < n; i++) if (!dn_casecmp(dn_zone_at(i)->name, name)) return i;
  return -1;
}
/* t as a time of the same kind as like (a date, floating, UTC or in like's zone) */
static DnCalTime ct_like(const DnCalTime *like, DnTime t)
{
  switch (like->kind) {
  case DN_CT_DATE: return dn_ct_date(dn_local_day(t, dp_tzoff()));
  case DN_CT_ZONED: return dn_ct_zoned(dn_zone_wall(like->zone, t), like->zone);
  case DN_CT_FLOAT: return dn_ct_zoned(dn_zone_wall(&zone, t), NULL);
  default: return dn_ct_utc(t);
  }
}
/* "a, b; c" into the item's categories (or a contact's) */
static void split_list(const char *s, void (*each)(void *ctx, const char *word), void *ctx)
{
  char w[100];
  int k = 0;
  for (;; s++) {
    if (!*s || *s == ',' || *s == ';') {
      while (k && w[k - 1] == ' ') k--;
      w[k] = 0;
      if (k) each(ctx, w);
      k = 0;
      if (!*s) break;
      continue;
    }
    if (k == 0 && *s == ' ') continue;
    if (k < (int)sizeof w - 1) w[k++] = *s;
  }
}
static void cat_item(void *ctx, const char *w) { dn_item_add_cat((DnItem *)ctx, w); }
static void cat_contact(void *ctx, const char *w) { dn_contact_add_cat((DnContact *)ctx, w); }
static void join(char *out, int cap, char *const *v, int n)
{
  int i;
  out[0] = 0;
  for (i = 0; i < n; i++) {
    if (i) dn_strlcpy(out + strlen(out), ", ", (size_t)cap - strlen(out));
    dn_strlcpy(out + strlen(out), v[i], (size_t)cap - strlen(out));
  }
}
static void cats_clear(char ***cat, int *n)
{
  int i;
  for (i = 0; i < *n; i++) dn_free((*cat)[i]);
  dn_free(*cat); *cat = NULL; *n = 0;
}
static void alarms_clear(DnItem *it)
{
  int i;
  for (i = 0; i < it->nalarm; i++) dn_free(it->alarm[i].text);
  dn_free(it->alarm); it->alarm = NULL; it->nalarm = 0;
}
static void addr_append(char *out, int cap, const char *name, const char *addr)
{
  DnAddr a;
  DnBuf b;
  a.name = (char *)(name ? name : ""); a.addr = (char *)(addr ? addr : "");
  dn_buf_init(&b);
  dn_addr_display(&a, &b);
  if (out[0]) dn_strlcpy(out + strlen(out), "; ", (size_t)cap - strlen(out));
  dn_strlcpy(out + strlen(out), dn_buf_str(&b), (size_t)cap - strlen(out));
  dn_buf_free(&b);
}

/* ---------------------------------------------------------------- the calendar */
static int busy_to_pim(int b) { return b == DN_BUSY_FREE ? PIM_BUSY_FREE : b == DN_BUSY_TENTATIVE ? PIM_BUSY_TENTATIVE : b == DN_BUSY_OOF ? PIM_BUSY_OOF : b == DN_BUSY_ELSEWHERE ? PIM_BUSY_ELSEWHERE : PIM_BUSY_BUSY; }
static int busy_from_pim(int b) { return b == PIM_BUSY_FREE ? DN_BUSY_FREE : b == PIM_BUSY_TENTATIVE ? DN_BUSY_TENTATIVE : b == PIM_BUSY_OOF ? DN_BUSY_OOF : b == PIM_BUSY_ELSEWHERE ? DN_BUSY_ELSEWHERE : DN_BUSY_BUSY; }
static int organizer_is_me(DnStore *s, const DnItem *it) { return !it->natt || !it->org_addr || !*it->org_addr || is_me(s, it->org_addr); }
static int my_response(DnStore *s, const DnItem *it)
{
  int i;
  for (i = 0; i < it->natt; i++) if (is_me(s, it->att[i].addr)) return it->att[i].partstat;
  return DN_PS_NEEDS_ACTION;
}
static void fill_event(DnStore *s, PimEvent *e, const DnItem *it, const DnCal *c)
{
  memset(e, 0, sizeof *e);
  e->id = KEY(c->id, it->id); e->calendar = c->id;
  e->title = it->summary ? it->summary : "";
  e->location = it->location ? it->location : "";
  e->rgb = c->rgb;
  e->busy = busy_to_pim(it->busy);
  e->meeting = it->natt > 0;
  e->organizer = organizer_is_me(s, it);
  e->response = e->organizer ? DN_PS_ACCEPTED : my_response(s, it);
  e->cancelled = it->status == DN_ST_CANCELLED;
  e->readonly = c->readonly;
  e->isprivate = it->cls != DN_CLASS_PUBLIC;
  e->reminder = it->nalarm > 0;
}
int pim_events_cal(DnStore *s, u32 cal, DnTime from, DnTime to, PimEvent *out, int max)
{
  int i, n = 0;
  DnCal *c = NULL;
  if (!ensure(s)) return 0;
  dn_insts_free(&insts);
  if (cal && !(c = dn_cal_get(&cals, cal))) return 0;
  if (dn_cal_instances(&cals, c, from, to, &insts)) return 0;
  for (i = 0; i < insts.n && n < max; i++) {
    const DnInst *x = &insts.v[i];
    PimEvent *e = &out[n++];
    fill_event(s, e, x->item, x->cal);
    e->start = x->start; e->end = x->end; e->allday = x->all_day; e->recurring = x->recurring;
  }
  return n;
}
int pim_events(DnStore *s, DnTime from, DnTime to, PimEvent *out, int max) { return pim_events_cal(s, 0, from, to, out, max); }
int pim_layout_days(const long *days, int ndays, DnLayout *out) { return dn_layout_days(&insts, days, ndays, &zone, out); }
int pim_layout_month(const long *days, int weeks, int lanes, DnLayout *out) { return dn_layout_month(&insts, days, weeks, lanes, out); }

int pim_event_add(DnStore *s, const PimEvent *e, u32 *id)
{
  PimEventForm f;
  pim_event_form(&f, e->start, e->allday);
  if (e->end > e->start) f.end = e->end;
  dn_strlcpy(f.title, e->title ? e->title : "", sizeof f.title);
  if (e->location) dn_strlcpy(f.location, e->location, sizeof f.location);
  f.calendar = e->calendar;
  return pim_event_save(s, &f, id);
}
static DnItem *event_of(u32 key, DnCal **in)
{
  DnCal *c = dn_cal_get(&cals, KCOLL(key));
  DnItem *it = c && c->kind == DN_CAL_EVENTS ? dn_cal_item(c, KITEM(key)) : NULL;
  if (it) *in = c;
  return it;
}
/* the series an item belongs to (itself unless it is an exception) */
static DnItem *master_of(DnCal *c, DnItem *it)
{
  DnItem *m;
  if (it->rid.kind == DN_CT_NONE || !it->uid) return it;
  m = dn_cal_find(c, it->uid, NULL);
  return m ? m : it;
}
static int is_series(const DnItem *it) { return it->rrule || it->nrdate; }
/* the occurrence of a series starting at occ: its RECURRENCE-ID value, and the exception that already
   stands for it (else NULL) */
static int occurrence(DnCal *c, DnItem *master, DnTime occ, DnCalTime *rid, DnItem **exc)
{
  DnInstList l;
  int i, r = DN_ENOTFOUND;
  *exc = NULL;
  memset(&l, 0, sizeof l);
  if (dn_item_instances(master, c, c->item, c->n, &zone, occ, occ + 1, &l)) return DN_ENOMEM;
  for (i = 0; i < l.n; i++) if (l.v[i].start == occ) {
    *rid = l.v[i].rid;
    if (l.v[i].item != master) *exc = l.v[i].item;
    r = DN_OK;
    break;
  }
  dn_insts_free(&l);
  return r;
}
/* the item an action on (id, occ) is for: the exception that is that occurrence (made if need be when
   make), or the single event / series */
static DnItem *target(u32 id, DnTime occ, int make, DnCal **c)
{
  DnItem *it = event_of(id, c), *m, *x;
  DnCalTime rid;
  if (!it) return NULL;
  if (!occ || it->rid.kind != DN_CT_NONE) return it;
  m = master_of(*c, it);
  if (!is_series(m)) return m;
  if (occurrence(*c, m, occ, &rid, &x)) return m;
  if (x) return x;
  if (!make) return m;
  return dn_cal_change_occurrence(&cals, *c, m, rid, dp_now());
}

static void recur_from_rule(PimRecur *p, const DnRRule *r, DnTime start)
{
  long d = dn_local_day(start, dp_tzoff());
  int i, plain = !r->bysecond[0] && !r->bysecond[1] && !r->byminute[0] && !r->byminute[1] && !r->byhour && !r->bymonth &&
                 !r->nbyyday && !r->nbyweekno && !r->nbysetpos;
  DnBuf b;
  memset(p, 0, sizeof *p);
  p->interval = r->interval > 0 ? r->interval : 1;
  p->count = r->count;
  p->until = r->has_until ? (r->until_date || !r->until_utc ? r->until.day : dn_local_day(dn_zone_to_utc(dn_zone_utc(), r->until), dp_tzoff())) : PIM_NODAY;
  dn_buf_init(&b);
  dn_rrule_format(r, &b);
  dn_strlcpy(p->rule, dn_buf_str(&b), sizeof p->rule);
  dn_buf_free(&b);
  p->kind = PIM_RECUR_OTHER;
  if (!plain) return;
  switch (r->freq) {
  case DN_FREQ_DAILY: if (!r->nbyday && !r->bymday_pos && !r->bymday_neg) p->kind = PIM_RECUR_DAILY; break;
  case DN_FREQ_WEEKLY:
    if (r->bymday_pos || r->bymday_neg) break;
    for (i = 0; i < r->nbyday; i++) { if (r->byday[i].nth) return; p->weekdays |= 1u << r->byday[i].wday; }
    if (p->weekdays == 0x3E && p->interval == 1) p->kind = PIM_RECUR_WEEKDAYS;
    else { p->kind = PIM_RECUR_WEEKLY; if (!p->weekdays) p->weekdays = 1u << dn_wday(d); }
    break;
  case DN_FREQ_MONTHLY:
    if (!r->nbyday) p->kind = PIM_RECUR_MONTHLY;
    else if (r->nbyday == 1 && r->byday[0].nth && !r->bymday_pos && !r->bymday_neg) p->kind = PIM_RECUR_MONTHLY_NTH;
    break;
  case DN_FREQ_YEARLY: if (!r->nbyday) p->kind = PIM_RECUR_YEARLY; break;
  }
}
/* the rule for p starting at start (allday: UNTIL a date); 0 if p is none */
static int rule_from_recur(const PimRecur *p, DnTime start, int allday, DnRRule *r)
{
  long d = dn_local_day(start, dp_tzoff());
  int y, m, dd, w = dn_wday(d), i;
  dn_rrule_init(r);
  if (p->kind == PIM_RECUR_NONE) return 0;
  if (p->kind == PIM_RECUR_OTHER) return p->rule[0] && !dn_rrule_parse(p->rule, r);
  dn_civil_from_days(d, &y, &m, &dd);
  r->interval = p->interval > 0 ? p->interval : 1;
  switch (p->kind) {
  case PIM_RECUR_DAILY: r->freq = DN_FREQ_DAILY; break;
  case PIM_RECUR_WEEKDAYS:
    r->freq = DN_FREQ_WEEKLY; r->interval = 1;
    for (i = 1; i <= 5; i++) { r->byday[r->nbyday].nth = 0; r->byday[r->nbyday++].wday = (s8)i; }
    break;
  case PIM_RECUR_WEEKLY:
    r->freq = DN_FREQ_WEEKLY;
    for (i = 0; i < 7; i++) if ((p->weekdays ? p->weekdays : 1u << w) & (1u << i)) { r->byday[r->nbyday].nth = 0; r->byday[r->nbyday++].wday = (s8)i; }
    break;
  case PIM_RECUR_MONTHLY: r->freq = DN_FREQ_MONTHLY; break;
  case PIM_RECUR_MONTHLY_NTH:
    r->freq = DN_FREQ_MONTHLY;
    r->byday[0].wday = (s8)w;
    r->byday[0].nth = (s8)(dd + 7 > dn_days_in_month(y, m) && dd > 28 ? -1 : (dd - 1) / 7 + 1);
    r->nbyday = 1;
    break;
  case PIM_RECUR_YEARLY: r->freq = DN_FREQ_YEARLY; break;
  default: return 0;
  }
  if (p->count > 0) r->count = p->count;
  else if (p->until != PIM_NODAY) {
    r->has_until = 1;
    if (allday) { r->until_date = 1; r->until.day = p->until; r->until.sec = 0; }
    else {
      DnTime t = (DnTime)((p->until + 1) * 86400L - dp_tzoff() * 60L - 1);
      r->until_utc = 1; r->until.day = (long)(t / 86400u); r->until.sec = (s32)(t % 86400u);
    }
  }
  return 1;
}
static const char *const wdays[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
extern const char *const dp_month_names[12];
void pim_recur_text(const PimRecur *r, DnTime start, char *out, int cap)
{
  static const char *const nth[] = { "last", "first", "second", "third", "fourth", "fifth" };
  long d = dn_local_day(start, dp_tzoff());
  int y, m, dd, w = dn_wday(d), i, k = r->interval > 1 ? r->interval : 1;
  char days[120];
  dn_civil_from_days(d, &y, &m, &dd);
  out[0] = 0;
  switch (r->kind) {
  case PIM_RECUR_NONE: dn_strlcpy(out, tr("Does not repeat"), (size_t)cap); return;
  case PIM_RECUR_DAILY: if (k > 1) snprintf(out, (size_t)cap, tr("Every %d days"), k); else dn_strlcpy(out, tr("Every day"), (size_t)cap); break;
  case PIM_RECUR_WEEKDAYS: dn_strlcpy(out, tr("Every weekday"), (size_t)cap); break;
  case PIM_RECUR_WEEKLY:
    days[0] = 0;
    for (i = 0; i < 7; i++) if ((r->weekdays ? r->weekdays : 1u << w) & (1u << ((i + 1) % 7))) {
      if (days[0]) dn_strlcpy(days + strlen(days), ", ", sizeof days - strlen(days));
      dn_strlcpy(days + strlen(days), tr(wdays[(i + 1) % 7]), sizeof days - strlen(days));
    }
    if (k > 1) snprintf(out, (size_t)cap, tr("Every %d weeks on %s"), k, days); else snprintf(out, (size_t)cap, tr("Every week on %s"), days);
    break;
  case PIM_RECUR_MONTHLY: if (k > 1) snprintf(out, (size_t)cap, tr("Every %d months on day %d"), k, dd); else snprintf(out, (size_t)cap, tr("Every month on day %d"), dd); break;
  case PIM_RECUR_MONTHLY_NTH: {
    int n = dd + 7 > dn_days_in_month(y, m) && dd > 28 ? 0 : (dd - 1) / 7 + 1;
    snprintf(out, (size_t)cap, tr("Every month on the %s %s"), tr(nth[n]), tr(wdays[w]));
    break;
  }
  case PIM_RECUR_YEARLY: snprintf(out, (size_t)cap, tr("Every year on %d %s"), dd, tr(dp_month_names[m - 1])); break;
  default: snprintf(out, (size_t)cap, "%s (%s)", tr("Custom"), r->rule); return;
  }
  if (r->count > 0) snprintf(out + strlen(out), (size_t)cap - strlen(out), tr(", %ld times"), r->count);
  else if (r->until != PIM_NODAY) { dn_civil_from_days(r->until, &y, &m, &dd); snprintf(out + strlen(out), (size_t)cap - strlen(out), tr(", until %04d-%02d-%02d"), y, m, dd); }
}

void pim_event_form(PimEventForm *f, DnTime start, int allday)
{
  memset(f, 0, sizeof *f);
  f->allday = allday;
  if (allday) { long d = dn_local_day(start, dp_tzoff()); f->start = (DnTime)(d * 86400L - dp_tzoff() * 60L); f->end = f->start + 86400; }
  else { f->start = start; f->end = start + 3600; }
  f->recur.interval = 1; f->recur.until = PIM_NODAY;
  f->busy = allday ? PIM_BUSY_FREE : PIM_BUSY_BUSY;
  f->reminder = allday ? -1 : 15;
  f->importance = DN_IMP_NORMAL;
  f->organizer = 1;
  f->response = DN_PS_ACCEPTED;
}
int pim_event_get(DnStore *s, u32 id, DnTime occ, int series, PimEventForm *f)
{
  DnCal *c;
  DnItem *it, *m;
  long len;
  int i;
  if (!ensure(s) || !(it = event_of(id, &c))) return DN_ENOTFOUND;
  m = master_of(c, it);
  if (series) it = m;
  else if (occ && is_series(m)) it = target(id, occ, 0, &c);
  pim_event_form(f, dn_ct_time(&it->start, &zone), dn_item_all_day(it));
  f->id = KEY(c->id, it->id); f->calendar = c->id;
  f->start = dn_ct_time(&it->start, &zone);
  f->end = it->end.kind != DN_CT_NONE ? dn_ct_time(&it->end, &zone) : f->start + (f->allday ? 86400 : 0);
  len = (long)(f->end - f->start);
  if (!series && occ && it == m && is_series(m)) { f->occ = occ; f->start = occ; f->end = occ + (DnTime)len; }
  else if (it->rid.kind != DN_CT_NONE) f->occ = f->start;
  dn_strlcpy(f->title, it->summary ? it->summary : "", sizeof f->title);
  dn_strlcpy(f->location, it->location ? it->location : "", sizeof f->location);
  dn_strlcpy(f->notes, it->description ? it->description : "", sizeof f->notes);
  join(f->categories, sizeof f->categories, it->cat, it->ncat);
  if (it->start.kind == DN_CT_ZONED && it->start.zone) dn_strlcpy(f->zone, it->start.zone->name, sizeof f->zone);
  f->attendees[0] = 0;
  for (i = 0; i < it->natt; i++) if (!it->org_addr || dn_casecmp(it->att[i].addr, it->org_addr)) addr_append(f->attendees, sizeof f->attendees, it->att[i].name, it->att[i].addr);
  f->recurring = is_series(m);
  if (m->rrule) recur_from_rule(&f->recur, m->rrule, dn_ct_time(&m->start, &zone));
  else if (m->nrdate) { f->recur.kind = PIM_RECUR_OTHER; f->recur.rule[0] = 0; }
  f->busy = busy_to_pim(it->busy);
  f->reminder = -1;
  for (i = 0; i < it->nalarm; i++) if (!it->alarm[i].at && !it->alarm[i].related_end) { f->reminder = (int)(-it->alarm[i].offset / 60); break; }
  f->isprivate = it->cls != DN_CLASS_PUBLIC;
  f->importance = dn_item_importance(it);
  f->organizer = organizer_is_me(s, it);
  f->response = f->organizer ? DN_PS_ACCEPTED : my_response(s, it);
  f->readonly = c->readonly;
  f->sent = it->seq > 0;
  for (i = 0; i < it->natt; i++) if (it->att[i].rsvp || it->att[i].partstat != DN_PS_NEEDS_ACTION) f->sent = 1;
  return DN_OK;
}
/* the form's attendees into the item: those kept keep their answers, new ones need action */
static int put_attendees(DnStore *s, DnItem *it, const char *text)
{
  DnAddrList l;
  DnAttendee *keep = it->att;
  int nkeep = it->natt, i, j, r = DN_OK;
  memset(&l, 0, sizeof l);
  if (dn_addr_parse(text, strlen(text), &l)) return DN_ENOMEM;
  it->att = NULL; it->natt = 0;
  for (i = 0; i < l.n && !r; i++) {
    int ps = DN_PS_NEEDS_ACTION, role = DN_ROLE_REQ, rsvp = 0;
    if (!l.a[i].addr || !strchr(l.a[i].addr, '@')) continue;
    for (j = 0; j < nkeep; j++) if (dn_addr_same(keep[j].addr, l.a[i].addr)) { ps = keep[j].partstat; role = keep[j].role; rsvp = keep[j].rsvp; }
    r = dn_item_add_attendee(it, l.a[i].addr, l.a[i].name && l.a[i].name[0] ? l.a[i].name : "", role, ps, rsvp);
  }
  /* the organizer's own line, when the meeting has one and I am not on the list given */
  for (j = 0; j < nkeep && !r; j++) if (it->org_addr && !dn_casecmp(keep[j].addr, it->org_addr) && it->natt && !dn_item_attendee(it, keep[j].addr))
    r = dn_item_add_attendee(it, keep[j].addr, keep[j].name, keep[j].role, keep[j].partstat, 0);
  for (j = 0; j < nkeep; j++) { dn_free(keep[j].addr); dn_free(keep[j].name); }
  dn_free(keep);
  if (!it->natt) { dn_item_set(&it->org_addr, NULL); dn_item_set(&it->org_name, NULL); }
  dn_addrlist_free(&l);
  return r;
}
/* what the form says about the item, times included (not its recurrence) */
static int apply_form(DnStore *s, DnItem *it, const PimEventForm *f, int times)
{
  if (dn_item_set(&it->summary, f->title) || dn_item_set(&it->location, f->location[0] ? f->location : NULL) ||
      dn_item_set(&it->description, f->notes[0] ? f->notes : NULL)) return DN_ENOMEM;
  if (times) {
    if (f->allday) {
      long d0 = dn_local_day(f->start, dp_tzoff()), d1 = dn_local_day(f->end > f->start ? f->end - 1 : f->start, dp_tzoff());
      it->start = dn_ct_date(d0); it->end = dn_ct_date(d1 + 1);
    } else {
      DnTime e = f->end > f->start ? f->end : f->start + 1800;
      if (f->zone[0] && dn_zone_find(f->zone)) {
        const DnZone *z = dn_zone_find(f->zone);
        it->start = dn_ct_zoned(dn_zone_wall(z, f->start), z); it->end = dn_ct_zoned(dn_zone_wall(z, e), z);
      } else { it->start = dn_ct_utc(f->start); it->end = dn_ct_utc(e); }
    }
  }
  cats_clear(&it->cat, &it->ncat);
  split_list(f->categories, cat_item, it);
  it->busy = busy_from_pim(f->busy);
  alarms_clear(it);
  if (f->reminder >= 0 && dn_item_add_alarm(it, -(long)f->reminder * 60)) return DN_ENOMEM;
  it->cls = f->isprivate ? DN_CLASS_PRIVATE : DN_CLASS_PUBLIC;
  dn_item_set_importance(it, f->importance);
  if (f->organizer && put_attendees(s, it, f->attendees)) return DN_ENOMEM;
  return DN_OK;
}
int pim_event_save(DnStore *s, PimEventForm *f, u32 *id)
{
  DnCal *c;
  DnItem *it;
  DnRRule rr;
  int r;
  if (!ensure(s)) return DN_ENOMEM;
  if (!f->id) {
    if (!(c = f->calendar ? dn_cal_get(&cals, f->calendar) : dn_cal_default(&cals, DN_CAL_EVENTS)) || c->readonly) return DN_ENOTFOUND;
    if (!(it = dn_item_new(DN_ITEM_EVENT))) return DN_ENOMEM;
    if ((r = apply_form(s, it, f, 1))) { dn_item_free(it); return r; }
    if (rule_from_recur(&f->recur, f->start, f->allday, &rr) && dn_item_set_rrule(it, &rr)) { dn_item_free(it); return DN_ENOMEM; }
    { u32 nid; if ((r = dn_cal_put(&cals, c, it, dp_now(), &nid))) return r; f->id = KEY(c->id, nid); }
    f->calendar = c->id;
  } else {
    if (!event_of(f->id, &c)) return DN_ENOTFOUND;
    if (c->readonly) return DN_EINVAL;
    if (!(it = target(f->id, f->occ, 1, &c))) return DN_ENOMEM;
    if (!f->organizer) {
      /* someone else's meeting: only what is mine to say (reminder, show as, categories, private) */
      PimEventForm g;
      pim_event_get(s, KEY(c->id, it->id), 0, 0, &g);
      g.busy = f->busy; g.reminder = f->reminder; g.isprivate = f->isprivate; dn_strlcpy(g.categories, f->categories, sizeof g.categories);
      g.organizer = 0;
      r = apply_form(s, it, &g, 0);
    } else r = apply_form(s, it, f, 1);
    if (r) return r;
    if (it->rid.kind == DN_CT_NONE && f->organizer) {
      if (rule_from_recur(&f->recur, f->start, f->allday, &rr)) r = dn_item_set_rrule(it, &rr);
      else r = dn_item_set_rrule(it, NULL);
      if (r) return r;
    }
    if (f->sent) it->seq++;
    dn_cal_changed(&cals, c, it, dp_now());
    f->id = KEY(c->id, it->id);
  }
  if (id) *id = f->id;
  save();
  return DN_OK;
}
int pim_event_remove(DnStore *s, u32 id, DnTime occ)
{
  DnCal *c;
  DnItem *it, *m, *x;
  DnCalTime rid;
  int r;
  if (!ensure(s) || !(it = event_of(id, &c))) return DN_ENOTFOUND;
  if (c->readonly) return DN_EINVAL;
  m = master_of(c, it);
  if (occ && is_series(m)) {
    if (it->rid.kind != DN_CT_NONE) rid = it->rid;
    else if (occurrence(c, m, occ, &rid, &x)) return DN_ENOTFOUND;
    r = dn_cal_delete_occurrence(&cals, c, m, rid, dp_now());
  } else r = dn_cal_delete(&cals, c, m->id);
  save();
  return r;
}
int pim_event_delete(DnStore *s, u32 id) { return pim_event_remove(s, id, 0); }
int pim_event_move(DnStore *s, u32 id, DnTime occ, DnTime start)
{
  DnCal *c;
  DnItem *it;
  DnTime a, b;
  if (!ensure(s) || !event_of(id, &c)) return DN_ENOTFOUND;
  if (c->readonly) return DN_EINVAL;
  if (!(it = target(id, occ, 1, &c))) return DN_ENOMEM;
  a = dn_ct_time(&it->start, &zone);
  b = it->end.kind != DN_CT_NONE ? dn_ct_time(&it->end, &zone) : a;
  if (it->start.kind == DN_CT_DATE) {
    long dd = dn_local_day(start, dp_tzoff()) - it->start.w.day;
    it->start.w.day += dd;
    if (it->end.kind == DN_CT_DATE) it->end.w.day += dd;
  } else {
    it->start = ct_like(&it->start, start);
    if (it->end.kind != DN_CT_NONE) it->end = ct_like(&it->end, start + (b - a));
  }
  if (it->natt && organizer_is_me(s, it)) it->seq++;
  dn_cal_changed(&cals, c, it, dp_now());
  save();
  return DN_OK;
}
int pim_event_copy(DnStore *s, u32 id, u32 to, u32 *nid)
{
  DnCal *c, *d;
  DnItem *it;
  int r;
  if (!ensure(s) || !(it = event_of(id, &c))) return DN_ENOTFOUND;
  if (!(d = to ? dn_cal_get(&cals, to) : dn_cal_default(&cals, DN_CAL_EVENTS)) || d->readonly) return DN_ENOTFOUND;
  it = master_of(c, it);
  if ((r = dn_cal_copy(&cals, c, it->id, d, dp_now(), nid))) return r;
  if (nid) *nid = KEY(d->id, *nid);
  save();
  return DN_OK;
}
int pim_event_ics(DnStore *s, u32 id, DnBuf *out)
{
  DnCal *c;
  DnItem *it, *v[64];
  int i, n = 0;
  if (!ensure(s) || !(it = event_of(id, &c))) return DN_ENOTFOUND;
  it = master_of(c, it);
  v[n++] = it;
  for (i = 0; i < c->n && n < 64; i++) if (c->item[i] != it && c->item[i]->uid && it->uid && !strcmp(c->item[i]->uid, it->uid)) v[n++] = c->item[i];
  return dn_ical_write(v, n, NULL, NULL, out);
}

/* ---------------------------------------------------------------- meetings */
static void from_account(DnStore *s, u32 account, DnCompose *c)
{
  DnAccount *a = dn_account_get(s, account);
  int i;
  if (!a || !a->address || !a->address[0]) for (i = 0; i < s->nacc; i++) if (s->acc[i]->address && s->acc[i]->address[0]) { a = s->acc[i]; break; }
  if (a) { dn_compose_set(&c->from.name, a->fullname ? a->fullname : ""); dn_compose_set(&c->from.addr, a->address ? a->address : ""); }
}
static void prefixed(DnCompose *c, const char *prefix, const char *title)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_buf_adds(&b, prefix);
  dn_buf_adds(&b, title ? title : "");
  dn_compose_set(&c->subject, dn_buf_str(&b));
  dn_buf_free(&b);
}
int pim_event_mail(DnStore *s, u32 account, u32 id, int what, DnCompose *c)
{
  DnCal *cal;
  DnItem *it;
  int i, r = DN_OK;
  if (!ensure(s) || !(it = event_of(id, &cal))) return DN_ENOTFOUND;
  from_account(s, account, c);
  switch (what) {
  case PIM_MAIL_INVITE: case PIM_MAIL_CANCEL: {
    int again = 0;
    it = master_of(cal, it);
    if (!it->natt) return DN_EINVAL;
    if (!c->from.addr || !c->from.addr[0]) return DN_EINVAL;
    for (i = 0; i < it->natt; i++) if (it->att[i].rsvp || it->att[i].partstat != DN_PS_NEEDS_ACTION) again = 1;
    if (what == PIM_MAIL_INVITE && again) it->seq++;
    if (!it->org_addr || !*it->org_addr) { dn_item_set(&it->org_addr, c->from.addr); dn_item_set(&it->org_name, c->from.name ? c->from.name : ""); }
    r = dn_itip_request_mail(c, it, what == PIM_MAIL_CANCEL ? DN_ITIP_CANCEL : DN_ITIP_REQUEST, what == PIM_MAIL_CANCEL ? tru("Canceled: ") : "", NULL, dp_now(), dp_tzoff());
    dn_cal_changed(&cals, cal, it, dp_now());
    save();
    return r;
  }
  case PIM_MAIL_FORWARD: {
    DnBuf ics;
    char name[120];
    dn_buf_init(&ics);
    if ((r = pim_event_ics(s, id, &ics))) { dn_buf_free(&ics); return r; }
    prefixed(c, "FW: ", it->summary);
    snprintf(name, sizeof name, "%.100s.ics", it->summary && *it->summary ? it->summary : "event");
    for (i = 0; name[i]; i++) if (strchr("/:\\\"*?<>|", name[i])) name[i] = '_';
    r = dn_compose_attach(c, name, "text/calendar", ics.p ? ics.p : "", ics.n, NULL);
    dn_buf_free(&ics);
    return r;
  }
  case PIM_MAIL_CONTACT:
    for (i = 0; i < it->natt && !r; i++) if (!is_me(s, it->att[i].addr)) r = dn_addrlist_add(&c->to, it->att[i].name, it->att[i].addr);
    if (!r && it->org_addr && *it->org_addr && !is_me(s, it->org_addr) && !dn_item_attendee(it, it->org_addr)) r = dn_addrlist_add(&c->to, it->org_name ? it->org_name : "", it->org_addr);
    prefixed(c, "", it->summary);
    return r;
  case PIM_MAIL_ORGANIZER:
    if (!it->org_addr || !*it->org_addr) return DN_EINVAL;
    prefixed(c, "RE: ", it->summary);
    return dn_addrlist_add(&c->to, it->org_name ? it->org_name : "", it->org_addr);
  }
  return DN_EINVAL;
}
int pim_mail_send(DnStore *s, u32 account, DnCompose *c)
{
  u32 id;
  DnAccount *a = dn_account_get(s, account);
  if (!a || a->kind == DN_ACC_LOCAL) {
    int i;
    for (i = 0; i < s->nacc; i++) if (s->acc[i]->kind != DN_ACC_LOCAL) { account = s->acc[i]->id; break; }
    if (i == s->nacc) return DN_ENOTFOUND;
  }
  return dn_itip_send(s, account, c, &id);
}
int pim_event_attendees(DnStore *s, u32 id, PimAttendee *out, int max)
{
  DnCal *c;
  DnItem *it;
  int i, n = 0;
  if (!ensure(s) || !(it = event_of(id, &c))) return 0;
  if (it->org_addr && *it->org_addr && n < max) {
    memset(&out[n], 0, sizeof out[n]);
    dn_strlcpy(out[n].name, it->org_name ? it->org_name : "", sizeof out[n].name);
    dn_strlcpy(out[n].addr, it->org_addr, sizeof out[n].addr);
    out[n].role = DN_ROLE_CHAIR; out[n].response = DN_PS_ACCEPTED;
    n++;
  }
  for (i = 0; i < it->natt && n < max; i++) {
    if (it->org_addr && !dn_casecmp(it->att[i].addr, it->org_addr)) continue;
    memset(&out[n], 0, sizeof out[n]);
    dn_strlcpy(out[n].name, it->att[i].name ? it->att[i].name : "", sizeof out[n].name);
    dn_strlcpy(out[n].addr, it->att[i].addr, sizeof out[n].addr);
    out[n].role = it->att[i].role; out[n].response = it->att[i].partstat;
    n++;
  }
  return n;
}
static const int answer_ps[] = { DN_PS_ACCEPTED, DN_PS_TENTATIVE, DN_PS_DECLINED, DN_PS_TENTATIVE };
static const char *const answer_prefix[] = { "Accepted: ", "Tentative: ", "Declined: ", "New Time Proposed: " };
int pim_event_respond(DnStore *s, u32 account, u32 id, int answer, DnTime ns, DnTime ne, const char *comment, char *err, int cap)
{
  DnCal *c;
  DnItem *it;
  DnCompose m;
  DnAccount *a;
  DnCalTime cs, ce;
  int r, i;
  err[0] = 0;
  if (answer < 0 || answer > 3 || !ensure(s) || !(it = event_of(id, &c))) { dn_strlcpy(err, "This meeting is not in the calendar.", (size_t)cap); return DN_ENOTFOUND; }
  it = master_of(c, it);
  if (organizer_is_me(s, it)) { dn_strlcpy(err, "You organize this meeting: there is nothing to answer.", (size_t)cap); return DN_EINVAL; }
  dn_compose_init(&m);
  from_account(s, account, &m);
  if (answer == 3) { cs = ct_like(&it->start, ns); ce = ct_like(it->end.kind != DN_CT_NONE ? &it->end : &it->start, ne); }
  r = dn_itip_reply_mail(&m, it, answer_ps[answer], comment && *comment ? comment : NULL, answer == 3 ? &cs : NULL, answer == 3 ? &ce : NULL,
                         tru(answer_prefix[answer]), dp_now(), dp_tzoff());
  a = dn_account_get(s, account);
  if (!r && (!a || a->kind == DN_ACC_LOCAL)) {
    for (i = 0; i < s->nacc; i++) if (s->acc[i]->kind != DN_ACC_LOCAL) { account = s->acc[i]->id; a = s->acc[i]; break; }
  }
  if (!r && a && a->kind != DN_ACC_LOCAL) { u32 mid; r = dn_itip_send(s, account, &m, &mid); }
  dn_compose_free(&m);
  if (r) { dn_strlcpy(err, dn_strerror(r), (size_t)cap); return r; }
  for (i = 0; i < it->natt; i++) if (is_me(s, it->att[i].addr)) { it->att[i].partstat = answer_ps[answer]; it->att[i].rsvp = 0; }
  if (answer == 2) dn_cal_delete(&cals, c, it->id);
  else { it->busy = answer == 0 ? DN_BUSY_BUSY : DN_BUSY_TENTATIVE; dn_cal_changed(&cals, c, it, dp_now()); }
  save();
  return DN_OK;
}
int pim_find_time(DnStore *s, const PimEventForm *f, long day, int days, DnTime *out, int max, char *who, int cap)
{
  DnBusyList lists[17];
  DnAddrList l;
  const char *me[16];
  int nme = my_addrs(s, me, 16), n = 1, i, j, k, found;
  DnTime from = (DnTime)(day * 86400L - dp_tzoff() * 60L), to = from + (DnTime)days * 86400u;
  long len = f->end > f->start ? (long)(f->end - f->start) : 1800;
  who[0] = 0;
  if (!ensure(s)) return 0;
  memset(lists, 0, sizeof lists);
  if (dn_cal_freebusy(&cals, from, to, me, nme, &lists[0])) return 0;
  /* without the meeting itself (it is being moved) */
  memset(&l, 0, sizeof l);
  dn_addr_parse(f->attendees, strlen(f->attendees), &l);
  for (i = 0; i < l.n && n < 17; i++) {
    found = 0;
    for (j = 0; j < 1 && !found; j++) for (k = 0; k < nfb && !found; k++) {
      DnItem *it = fbs[k];
      if (!it->nfb) continue;
      if ((it->natt && dn_addr_same(it->att[0].addr, l.a[i].addr)) || (it->org_addr && dn_addr_same(it->org_addr, l.a[i].addr))) {
        lists[n].v = it->fb; lists[n].n = it->nfb; n++; found = 1;
        if (who[0]) dn_strlcpy(who + strlen(who), ", ", (size_t)cap - strlen(who));
        dn_strlcpy(who + strlen(who), l.a[i].name && l.a[i].name[0] ? l.a[i].name : l.a[i].addr, (size_t)cap - strlen(who));
      }
    }
  }
  dn_addrlist_free(&l);
  /* the meeting being moved doesn't count against itself */
  if (f->id) for (i = j = 0; i < lists[0].n; i++) if (!(lists[0].v[i].start >= f->start && lists[0].v[i].end <= f->end)) lists[0].v[j++] = lists[0].v[i];
  if (f->id) lists[0].n = j;
  k = dn_find_times(lists, n, from, to, len, 0, 0x3E, 8 * 60, 18 * 60, 30, &zone, out, max);
  dn_busy_free(&lists[0]);
  return k;
}

int pim_freebusy_add(DnStore *s, const char *ics, size_t n)
{
  int k;
  DnBuf b;
  if (!ensure(s) || !(k = fb_take(ics, n))) return 0;
  dn_buf_init(&b);
  if (!dn_ical_write(fbs, nfb, "PUBLISH", NULL, &b)) dn_pim_file_write(s, "freebusy", "ics", b.p ? b.p : "", b.n);
  dn_buf_free(&b);
  return k;
}

/* ---------------------------------------------------------------- the calendars */
static const char *cal_source(u32 id) { DnSection *sec = dn_section_get(opened, "calendar", id); return sec ? dn_kv_get(&sec->kv, "source") : NULL; }
int pim_calendars(DnStore *s, const char **names, u32 *ids, int max)
{
  int i, n = 0;
  if (!ensure(s)) return 0;
  for (i = 0; i < cals.ncal; i++) {
    if (cals.cal[i]->kind != DN_CAL_EVENTS) continue;
    if (names && n < max) names[n] = cals.cal[i]->name;
    if (ids && n < max) ids[n] = cals.cal[i]->id;
    n++;
  }
  return n;
}
int pim_calendar_list(DnStore *s, int kind, PimCal *out, int max)
{
  int i, n = 0;
  if (!ensure(s)) return 0;
  for (i = 0; i < cals.ncal && n < max; i++) {
    DnCal *c = cals.cal[i];
    if (c->kind != kind) continue;
    out[n].id = c->id; out[n].name = c->name ? c->name : ""; out[n].rgb = c->rgb; out[n].visible = c->visible;
    out[n].readonly = c->readonly; out[n].kind = c->kind; out[n].source = cal_source(c->id);
    n++;
  }
  return n;
}
int pim_calendar_add(DnStore *s, const char *name, u32 *id)
{
  static const u32 colours[] = { 0x0078D4, 0x107C10, 0xD83B01, 0x8764B8, 0x00B7C3, 0xE3008C, 0x986F0B };
  DnCal *c;
  if (!ensure(s) || !(c = dn_cal_add(&cals, DN_CAL_EVENTS, name))) return DN_ENOMEM;
  dn_cal_set_color(&cals, c, colours[(c->id - 1) % 7]);
  if (id) *id = c->id;
  save();
  return DN_OK;
}
int pim_calendar_remove(DnStore *s, u32 id)
{
  int i, n = 0, r;
  DnCal *c;
  if (!ensure(s) || !(c = dn_cal_get(&cals, id))) return DN_ENOTFOUND;
  for (i = 0; i < cals.ncal; i++) if (cals.cal[i]->kind == c->kind && !cals.cal[i]->readonly) n++;
  if (!c->readonly && n < 2) return DN_EINVAL;
  dn_insts_free(&insts);
  r = dn_cal_remove(&cals, id);
  save();
  return r;
}
int pim_calendar_show(DnStore *s, u32 id, int visible)
{
  DnCal *c;
  if (!ensure(s) || !(c = dn_cal_get(&cals, id))) return DN_ENOTFOUND;
  dn_cal_set_visible(&cals, c, visible);
  save();
  return DN_OK;
}
int pim_calendar_open(DnStore *s, const char *name, const char *ics, size_t n, const char *source, u32 *id)
{
  DnCal *c;
  DnSection *sec;
  if (!ensure(s)) return DN_ENOMEM;
  if (!(c = dn_cal_open_file(&cals, name && *name ? name : NULL, ics, n, 0))) return DN_EFORMAT;
  if (!c->name || !*c->name) dn_cal_rename(&cals, c, tru("Calendar"));
  dn_cal_set_color(&cals, c, source ? 0x00B7C3 : 0x986F0B);
  if (source && (sec = dn_section_get(s, "calendar", c->id))) { dn_kv_set(&sec->kv, "source", source); dn_store_touch(s); }
  if (id) *id = c->id;
  save();
  return DN_OK;
}
int pim_calendar_refresh(DnStore *s, u32 id, const char *ics, size_t n)
{
  DnCal *c;
  DnIcal ic;
  int i;
  if (!ensure(s) || !(c = dn_cal_get(&cals, id))) return DN_ENOTFOUND;
  if (dn_ical_read(ics, n, &ic)) return DN_EFORMAT;
  dn_insts_free(&insts);
  for (i = 0; i < c->n; i++) dn_item_free(c->item[i]);
  c->n = 0;
  c->readonly = 0;
  for (i = 0; i < ic.n; i++) {
    if (ic.item[i]->kind != DN_ITEM_FREEBUSY && !dn_cal_put(&cals, c, ic.item[i], dp_now(), NULL)) ic.item[i] = NULL;
    else { dn_item_free(ic.item[i]); ic.item[i] = NULL; }
  }
  ic.n = 0;
  dn_ical_free(&ic);
  c->readonly = 1;
  c->dirty = 1;
  save();
  return DN_OK;
}
int pim_calendar_export(DnStore *s, u32 id, DnTime from, DnTime to, DnBuf *out)
{
  DnCal *c;
  if (!ensure(s) || !(c = id ? dn_cal_get(&cals, id) : dn_cal_default(&cals, DN_CAL_EVENTS))) return DN_ENOTFOUND;
  return dn_cal_export(&cals, c, from, to, out);
}
int pim_calendar_import(DnStore *s, u32 id, const char *ics, size_t n, int *added, int *updated)
{
  DnCal *c;
  int r;
  *added = *updated = 0;
  if (!ensure(s) || !(c = id ? dn_cal_get(&cals, id) : dn_cal_default(&cals, DN_CAL_EVENTS))) return DN_ENOTFOUND;
  pim_freebusy_add(s, ics, n);
  if ((r = dn_cal_import(&cals, c, ics, n, dp_now(), added, updated))) return r;
  save();
  return DN_OK;
}
int pim_calendar_search(DnStore *s, const char *q, PimEvent *out, int max)
{
  int i, k = 0;
  if (!ensure(s)) return 0;
  dn_free(hits); hits = NULL; nhits = 0;
  if (dn_cal_search(&cals, 1u << DN_CAL_EVENTS, q, &hits, &nhits)) return 0;
  for (i = 0; i < nhits && k < max; i++) {
    const DnItem *it = hits[i].item;
    fill_event(s, &out[k], it, hits[i].cal);
    out[k].start = dn_ct_time(&it->start, &zone);
    out[k].end = it->end.kind != DN_CT_NONE ? dn_ct_time(&it->end, &zone) : out[k].start;
    out[k].allday = dn_item_all_day(it);
    out[k].recurring = is_series(it);
    k++;
  }
  return k;
}
int pim_url_split(const char *url, char *host, int hcap, char *path, int pcap)
{
  const char *p, *e;
  size_t n;
  if (!strncmp(url, "https://", 8)) p = url + 8;
  else if (!strncmp(url, "webcal://", 9)) p = url + 9;
  else return 0;
  for (e = p; *e && *e != '/' && *e != '?' && *e != '#'; e++) if (*e == '@' || *e == ':' || *e == ' ' || (unsigned char)*e < 33 || (unsigned char)*e > 126) return 0;
  n = (size_t)(e - p);
  if (!n || n >= (size_t)hcap || !strchr(p, '.') || strchr(p, '.') >= e) return 0;
  memcpy(host, p, n); host[n] = 0;
  if (!*e) dn_strlcpy(path, "/", (size_t)pcap);
  else { if (strlen(e) >= (size_t)pcap) return 0; if (*e != '/') { path[0] = '/'; dn_strlcpy(path + 1, e, (size_t)pcap - 1); } else dn_strlcpy(path, e, (size_t)pcap); }
  for (p = path; *p; p++) if ((unsigned char)*p < 33 || (unsigned char)*p > 126) return 0;
  return 1;
}

/* ---------------------------------------------------------------- reminders */
int pim_reminders(DnStore *s, DnTime from, DnTime to, PimReminder *out, int max)
{
  DnReminderList l;
  int i, n = 0;
  if (!ensure(s) || dn_cal_reminders(&cals, from, to, &l)) return 0;
  for (i = 0; i < l.n && n < max; i++) {
    int k;
    /* one line an item (a series' latest occurrence), as Outlook's window has it */
    for (k = 0; k < n; k++) if (out[k].id == KEY(l.v[i].cal->id, l.v[i].item->id)) break;
    if (k < n) { out[k].when = l.v[i].when; out[k].start = l.v[i].start; continue; }
    memset(&out[n], 0, sizeof out[n]);
    out[n].title = l.v[i].item->summary ? l.v[i].item->summary : "";
    out[n].location = l.v[i].item->location ? l.v[i].item->location : "";
    out[n].when = l.v[i].when; out[n].start = l.v[i].start;
    out[n].kind = l.v[i].item->kind == DN_ITEM_TODO ? PIM_REM_TASK : PIM_REM_EVENT;
    out[n].id = KEY(l.v[i].cal->id, l.v[i].item->id); out[n].cal = l.v[i].cal->id;
    n++;
  }
  dn_reminders_free(&l);   /* (the titles point into the items, which stay) */
  return n;
}
int pim_mail_reminders(DnStore *s, DnTime to, PimReminder *out, int max)
{
  int i, j, n = 0;
  for (i = 0; i < s->nfold && n < max; i++) {
    DnFolder *f = s->fold[i];
    if (!f->loaded || f->kind == FK_DELETED || f->kind == FK_JUNK) continue;
    for (j = 0; j < f->nmsg && n < max; j++) {
      const DnMsg *m = &f->msg[j];
      if ((m->flags & (MF_GONE | MF_COMPLETE)) || !(m->flags & MF_REMINDER) || !m->due || m->due > to) continue;
      memset(&out[n], 0, sizeof out[n]);
      out[n].title = m->subject ? m->subject : "";
      out[n].location = "";
      out[n].when = out[n].start = m->due;
      out[n].kind = PIM_REM_MAIL; out[n].folder = f->id; out[n].msg = m->id;
      n++;
    }
  }
  return n;
}
void pim_reminders_dismiss(DnStore *s, DnTime upto)
{
  DnReminderList l;
  int i;
  if (!ensure(s) || dn_cal_reminders(&cals, 0, upto, &l)) return;
  for (i = 0; i < l.n; i++) dn_cal_dismiss(&cals, l.v[i].cal, l.v[i].item, upto);
  dn_reminders_free(&l);
  save();
}
static DnItem *rem_item(const PimReminder *r, DnCal **c) { *c = dn_cal_get(&cals, KCOLL(r->id)); return *c ? dn_cal_item(*c, KITEM(r->id)) : NULL; }
int pim_reminder_dismiss(DnStore *s, const PimReminder *r, DnTime now)
{
  DnCal *c;
  DnItem *it;
  if (r->kind == PIM_REM_MAIL) return DN_EINVAL;
  if (!ensure(s) || !(it = rem_item(r, &c))) return DN_ENOTFOUND;
  dn_cal_dismiss(&cals, c, it, now > r->when ? now : r->when);
  save();
  return DN_OK;
}
int pim_reminder_snooze(DnStore *s, const PimReminder *r, DnTime until)
{
  DnCal *c;
  DnItem *it;
  if (r->kind == PIM_REM_MAIL) return DN_EINVAL;
  if (!ensure(s) || !(it = rem_item(r, &c))) return DN_ENOTFOUND;
  dn_cal_dismiss(&cals, c, it, dp_now() > r->when ? dp_now() : r->when);
  dn_cal_snooze(&cals, c, it, until);
  save();
  return DN_OK;
}

/* ---------------------------------------------------------------- contacts */
static const char *first_of(const DnLabeled *v, int n) { return n > 0 && v[0].value ? v[0].value : ""; }
int pim_contacts(DnStore *s, const char *filter, PimContact *out, int max)
{
  int i, n = 0, pass;
  if (!ensure(s)) return 0;
  dn_free(phits); phits = NULL; nphits = 0;
  if (dn_people_search(&ppl, filter ? filter : "", &phits, &nphits)) return 0;
  for (pass = 0; pass < 2; pass++)
    for (i = 0; i < nphits && n < max; i++) {
      const DnContact *c = phits[i].c;
      PimContact *p;
      if ((c->favorite != 0) != (pass == 0)) continue;
      p = &out[n++];
      p->id = KEY(phits[i].book->id, c->id); p->name = dn_contact_name(c); p->email = first_of(c->email, c->nemail);
      p->phone = first_of(c->tel, c->ntel); p->company = c->org ? c->org : ""; p->favorite = c->favorite; p->group = c->group;
    }
  return n;
}
static DnBook *book(void)
{
  DnBook *b = dn_book_default(&ppl);
  return b ? b : dn_book_add(&ppl, "Contacts");
}
int pim_contact_add(DnStore *s, const char *name, const char *email, u32 *id)
{
  DnBook *b;
  DnContact *c = NULL;
  int r;
  if (!ensure(s)) return DN_ENOMEM;
  if (!(b = book())) return DN_ENOMEM;
  if ((r = dn_people_add_sender(&ppl, b, name, email, dp_now(), &c))) return r;
  if (id && c) *id = KEY(b->id, c->id);
  save();
  return DN_OK;
}
static DnContact *contact_of(u32 key, DnBook **in)
{
  DnBook *b = dn_book_get(&ppl, KCOLL(key));
  DnContact *c = b ? dn_contact_get(b, KITEM(key)) : NULL;
  if (c) *in = b;
  return c;
}
int pim_contact_delete(DnStore *s, u32 id)
{
  DnBook *b;
  int r;
  if (!ensure(s) || !contact_of(id, &b)) return DN_ENOTFOUND;
  if (b->readonly) return DN_EINVAL;
  r = dn_contact_delete(&ppl, b, KITEM(id));
  save();
  return r;
}
void pim_contact_form(PimContactForm *f, int group) { memset(f, 0, sizeof *f); f->group = group; f->birthday = PIM_NODAY; }
static int phone_slot(const char *type)
{
  if (!type) return 0;
  if (strstr(type, "cell")) return 2;
  if (strstr(type, "fax")) return 3;
  if (strstr(type, "home")) return 1;
  return 0;
}
static const char *const phone_types[4] = { "work,voice", "home,voice", "cell", "work,fax" };
static void labeled_clear(DnLabeled **v, int *n)
{
  int i;
  for (i = 0; i < *n; i++) { dn_free((*v)[i].value); dn_free((*v)[i].type); }
  dn_free(*v); *v = NULL; *n = 0;
}
static void adr_text(const DnPostal *a, char *out, int cap)
{
  const char *parts[6];
  int i;
  parts[0] = a->street; parts[1] = a->city; parts[2] = a->region; parts[3] = a->code; parts[4] = a->country; parts[5] = NULL;
  out[0] = 0;
  for (i = 0; i < 5; i++) if (parts[i] && *parts[i]) {
    if (out[0]) dn_strlcpy(out + strlen(out), ", ", (size_t)cap - strlen(out));
    dn_strlcpy(out + strlen(out), parts[i], (size_t)cap - strlen(out));
  }
}
int pim_contact_get(DnStore *s, u32 id, PimContactForm *f)
{
  DnBook *b;
  DnContact *c;
  int i;
  if (!ensure(s) || !(c = contact_of(id, &b))) return DN_ENOTFOUND;
  pim_contact_form(f, c->group);
  f->id = id;
  dn_strlcpy(f->name, dn_contact_name(c), sizeof f->name);
  dn_strlcpy(f->company, c->org ? c->org : "", sizeof f->company);
  dn_strlcpy(f->jobtitle, c->title ? c->title : "", sizeof f->jobtitle);
  for (i = 0; i < c->nemail && i < 3; i++) dn_strlcpy(f->email[i], c->email[i].value ? c->email[i].value : "", sizeof f->email[i]);
  for (i = 0; i < c->ntel; i++) {
    int k = phone_slot(c->tel[i].type);
    if (f->phone[k][0]) for (k = 0; k < 4 && f->phone[k][0]; k++) ;
    if (k < 4) dn_strlcpy(f->phone[k], c->tel[i].value ? c->tel[i].value : "", sizeof f->phone[k]);
  }
  if (c->nadr) adr_text(&c->adr[0], f->address, sizeof f->address);
  if (c->nurl) dn_strlcpy(f->web, c->url[0].value ? c->url[0].value : "", sizeof f->web);
  dn_strlcpy(f->notes, c->note ? c->note : "", sizeof f->notes);
  join(f->categories, sizeof f->categories, c->cat, c->ncat);
  f->favorite = c->favorite;
  if (c->bday_m && c->bday_y) f->birthday = dn_days_from_civil(c->bday_y, c->bday_m, c->bday_d);
  if (c->group) {
    DnAddrList l;
    memset(&l, 0, sizeof l);
    if (!dn_group_expand(&ppl, c, &l)) for (i = 0; i < l.n; i++) addr_append(f->members, sizeof f->members, l.a[i].name, l.a[i].addr);
    dn_addrlist_free(&l);
  }
  return DN_OK;
}
static int put_contact(DnContact *c, const PimContactForm *f)
{
  int i, r = DN_OK;
  if (f->group) { if (dn_contact_set(&c->fn, f->name)) return DN_ENOMEM; }
  else if (strcmp(f->name, dn_contact_name(c)) && dn_contact_set_name(c, f->name)) return DN_ENOMEM;
  if (dn_contact_set(&c->org, f->company[0] ? f->company : NULL) || dn_contact_set(&c->title, f->jobtitle[0] ? f->jobtitle : NULL) ||
      dn_contact_set(&c->note, f->notes[0] ? f->notes : NULL)) return DN_ENOMEM;
  labeled_clear(&c->email, &c->nemail);
  for (i = 0; i < 3 && !r; i++) if (f->email[i][0]) r = dn_labeled_add(&c->email, &c->nemail, f->email[i], i ? "internet" : "internet,pref");
  labeled_clear(&c->tel, &c->ntel);
  for (i = 0; i < 4 && !r; i++) if (f->phone[i][0]) r = dn_labeled_add(&c->tel, &c->ntel, f->phone[i], phone_types[i]);
  {
    char now[240];
    now[0] = 0;
    if (c->nadr) adr_text(&c->adr[0], now, sizeof now);
    if (!r && strcmp(now, f->address)) {
      if (c->nadr) {
        DnPostal *a = &c->adr[0];
        dn_contact_set(&a->street, f->address[0] ? f->address : NULL);
        dn_contact_set(&a->city, NULL); dn_contact_set(&a->region, NULL); dn_contact_set(&a->code, NULL); dn_contact_set(&a->country, NULL);
      } else if (f->address[0]) {
        DnPostal a;
        memset(&a, 0, sizeof a);
        a.type = (char *)"home"; a.street = (char *)f->address;
        r = dn_contact_add_adr(c, &a);
      }
    }
  }
  labeled_clear(&c->url, &c->nurl);
  if (!r && f->web[0]) r = dn_labeled_add(&c->url, &c->nurl, f->web, "");
  cats_clear(&c->cat, &c->ncat);
  split_list(f->categories, cat_contact, c);
  c->favorite = f->favorite;
  if (f->birthday != PIM_NODAY) dn_civil_from_days(f->birthday, &c->bday_y, &c->bday_m, &c->bday_d);
  else c->bday_y = c->bday_m = c->bday_d = 0;
  if (!r && f->group) {
    DnAddrList l;
    memset(&l, 0, sizeof l);
    for (i = 0; i < c->nmember; i++) dn_free(c->member[i]);
    dn_free(c->member); c->member = NULL; c->nmember = 0;
    if (dn_addr_parse(f->members, strlen(f->members), &l)) return DN_ENOMEM;
    for (i = 0; i < l.n && !r; i++) {
      DnContact *m = l.a[i].addr ? dn_people_by_addr(&ppl, l.a[i].addr, NULL) : NULL;
      if (m && m->uid) r = dn_group_add_contact(c, m);
      else if (l.a[i].addr && strchr(l.a[i].addr, '@')) r = dn_group_add_address(c, l.a[i].name, l.a[i].addr);
    }
    dn_addrlist_free(&l);
  }
  return r;
}
int pim_contact_save(DnStore *s, PimContactForm *f, u32 *id)
{
  DnBook *b;
  DnContact *c;
  int r;
  if (!ensure(s)) return DN_ENOMEM;
  if (!f->name[0] && !f->email[0][0]) return DN_EINVAL;
  if (!f->id) {
    if (!(b = book())) return DN_ENOMEM;
    if (f->group) { if (!(c = dn_group_new(&ppl, b, f->name, dp_now()))) return DN_ENOMEM; }
    else {
      if (!(c = dn_contact_new())) return DN_ENOMEM;
      if (dn_contact_set_name(c, f->name[0] ? f->name : f->email[0]) || (r = dn_contact_put(&ppl, b, c, dp_now(), NULL))) return DN_ENOMEM;
    }
    f->id = KEY(b->id, c->id);
  } else if (!(c = contact_of(f->id, &b))) return DN_ENOTFOUND;
  if (b->readonly) return DN_EINVAL;
  r = put_contact(c, f);
  dn_contact_changed(&ppl, b, c, dp_now());
  if (id) *id = f->id;
  save();
  return r;
}
int pim_contact_favorite(DnStore *s, u32 id, int on)
{
  DnBook *b;
  DnContact *c;
  if (!ensure(s) || !(c = contact_of(id, &b))) return DN_ENOTFOUND;
  c->favorite = on != 0;
  dn_contact_changed(&ppl, b, c, dp_now());
  save();
  return DN_OK;
}
int pim_contact_vcard(DnStore *s, u32 id, DnBuf *out)
{
  DnBook *b;
  DnContact *c;
  if (!ensure(s) || !(c = contact_of(id, &b))) return DN_ENOTFOUND;
  return dn_vcard_write(c, 3, out);
}
int pim_contact_addresses(DnStore *s, u32 id, DnAddrList *out)
{
  DnBook *b;
  DnContact *c;
  int i;
  if (!ensure(s) || !(c = contact_of(id, &b))) return DN_ENOTFOUND;
  if (c->group) return dn_group_expand(&ppl, c, out);
  for (i = 0; i < c->nemail; i++) if (c->email[i].value && (!c->email[i].type || strstr(c->email[i].type, "pref") || i == 0))
    return dn_addrlist_add(out, dn_contact_name(c), dn_contact_email(c) ? dn_contact_email(c) : c->email[i].value);
  return DN_ENOTFOUND;
}
int pim_duplicates(DnStore *s, u32 *keep, u32 *drop, int max)
{
  int i, j, n = 0, *a, *b, k;
  if (!ensure(s)) return 0;
  for (j = 0; j < ppl.nbook && n < max; j++) {
    if (ppl.book[j]->readonly || dn_people_duplicates(ppl.book[j], &a, &b, &k)) continue;
    for (i = 0; i < k && n < max; i++) { keep[n] = KEY(ppl.book[j]->id, ppl.book[j]->c[a[i]]->id); drop[n] = KEY(ppl.book[j]->id, ppl.book[j]->c[b[i]]->id); n++; }
    dn_free(a); dn_free(b);
  }
  return n;
}
int pim_contact_merge(DnStore *s, u32 keep, u32 drop)
{
  DnBook *b, *b2;
  int r;
  if (!ensure(s) || !contact_of(keep, &b) || !contact_of(drop, &b2) || b != b2) return DN_ENOTFOUND;
  r = dn_contact_merge(&ppl, b, KITEM(keep), KITEM(drop), dp_now());
  save();
  return r;
}
int pim_contacts_export(DnStore *s, DnBuf *out)
{
  int i, r;
  if (!ensure(s)) return DN_ENOMEM;
  for (i = 0; i < ppl.nbook; i++) if ((r = dn_book_export(ppl.book[i], 3, out))) return r;
  return DN_OK;
}
int pim_contacts_import(DnStore *s, const char *vcf, size_t n, int *added, int *updated)
{
  DnBook *b;
  int r;
  *added = *updated = 0;
  if (!ensure(s) || !(b = book())) return DN_ENOMEM;
  if ((r = dn_book_import(&ppl, b, vcf, n, dp_now(), added, updated))) return r;
  save();
  return DN_OK;
}

/* ---------------------------------------------------------------- tasks */
int pim_tasks(DnStore *s, int filter, PimTask *out, int max)
{
  static const int map[] = { DN_TF_ACTIVE, DN_TF_ALL, DN_TF_COMPLETED, DN_TF_TODAY, DN_TF_OVERDUE };
  int i, n = 0;
  if (!ensure(s)) return 0;
  dn_free(hits); hits = NULL; nhits = 0;
  if (dn_tasks_list(&cals, NULL, map[filter >= 0 && filter < 5 ? filter : 0], dp_now(), &hits, &nhits)) return 0;
  for (i = 0; i < nhits && n < max; i++) {
    const DnItem *t = hits[i].item;
    PimTask *p = &out[n++];
    memset(p, 0, sizeof *p);
    p->id = KEY(hits[i].cal->id, t->id); p->title = t->summary ? t->summary : ""; p->due = dn_task_due(t, &zone); p->done = dn_task_done(t);
    p->importance = dn_item_importance(t);
    p->recurring = t->rrule != NULL;
    p->group = dn_task_group(t, dp_now(), &zone, dp_week_start());
    if (t->nalarm && !dn_task_done(t)) {
      if (t->alarm[0].at) p->remind = t->alarm[0].at;
      else if (t->start.kind != DN_CT_NONE || t->end.kind != DN_CT_NONE)
        p->remind = (DnTime)((long)dn_ct_time(t->alarm[0].related_end || t->start.kind == DN_CT_NONE ? &t->end : &t->start, &zone) + t->alarm[0].offset);
    }
    if (t->msgid) { DnFolder *f; u32 m; if (!dn_task_message(s, t, &f, &m)) { p->folder = f->id; p->msg = m; } }
  }
  return n;
}
static DnItem *task_of(u32 key, DnCal **in)
{
  DnCal *c = dn_cal_get(&cals, KCOLL(key));
  DnItem *t = c && c->kind == DN_CAL_TASKS ? dn_cal_item(c, KITEM(key)) : NULL;
  if (t) *in = c;
  return t;
}
static DnCal *list_of(const DnItem *t)
{
  int i, j;
  for (i = 0; i < cals.ncal; i++) if (cals.cal[i]->kind == DN_CAL_TASKS) for (j = 0; j < cals.cal[i]->n; j++) if (cals.cal[i]->item[j] == t) return cals.cal[i];
  return NULL;
}
int pim_task_add(DnStore *s, const char *title, DnTime due, u32 *id)
{
  PimTaskForm f;
  pim_task_form(&f);
  dn_strlcpy(f.title, title ? title : "", sizeof f.title);
  if (due) f.due = dn_local_day(due, dp_tzoff());
  return pim_task_save(s, &f, id);
}
int pim_task_done(DnStore *s, u32 id, int done)
{
  DnCal *c;
  DnItem *t;
  int r;
  if (!ensure(s) || !(t = task_of(id, &c))) return DN_ENOTFOUND;
  r = done ? dn_task_complete(&cals, c, t, dp_now(), NULL) : dn_task_uncomplete(&cals, c, t, dp_now());
  dn_task_sync_message(s, t);
  save();
  return r;
}
int pim_task_delete(DnStore *s, u32 id)
{
  DnCal *c;
  int r;
  if (!ensure(s) || !task_of(id, &c)) return DN_ENOTFOUND;
  r = dn_cal_delete(&cals, c, KITEM(id));
  save();
  return r;
}
void pim_task_form(PimTaskForm *f)
{
  memset(f, 0, sizeof *f);
  f->start = f->due = PIM_NODAY;
  f->importance = DN_IMP_NORMAL;
  f->recur.interval = 1; f->recur.until = PIM_NODAY;
}
static long ct_day(const DnCalTime *t) { return t->kind == DN_CT_NONE ? PIM_NODAY : t->kind == DN_CT_DATE ? t->w.day : dn_local_day(dn_ct_time(t, &zone), dp_tzoff()); }
int pim_task_get(DnStore *s, u32 id, PimTaskForm *f)
{
  DnCal *c;
  DnItem *t;
  if (!ensure(s) || !(t = task_of(id, &c))) return DN_ENOTFOUND;
  pim_task_form(f);
  f->id = id;
  dn_strlcpy(f->title, t->summary ? t->summary : "", sizeof f->title);
  dn_strlcpy(f->notes, t->description ? t->description : "", sizeof f->notes);
  join(f->categories, sizeof f->categories, t->cat, t->ncat);
  f->start = ct_day(&t->start);
  f->due = ct_day(&t->end);
  f->percent = dn_task_done(t) ? 100 : t->percent;
  f->status = dn_task_done(t) ? PIM_TS_COMPLETED : t->status == DN_ST_CANCELLED ? PIM_TS_DEFERRED : t->status == DN_ST_IN_PROCESS || t->percent > 0 ? PIM_TS_IN_PROGRESS : PIM_TS_NOT_STARTED;
  f->importance = dn_item_importance(t);
  if (t->nalarm) {
    if (t->alarm[0].at) f->remind = t->alarm[0].at;
    else if (t->start.kind != DN_CT_NONE || t->end.kind != DN_CT_NONE) f->remind = (DnTime)((long)dn_ct_time(t->alarm[0].related_end || t->start.kind == DN_CT_NONE ? &t->end : &t->start, &zone) + t->alarm[0].offset);
  }
  if (t->rrule) recur_from_rule(&f->recur, t->rrule, dn_ct_time(t->start.kind != DN_CT_NONE ? &t->start : &t->end, &zone));
  f->frommsg = t->msgid != NULL;
  return DN_OK;
}
int pim_task_save(DnStore *s, PimTaskForm *f, u32 *id)
{
  DnCal *c;
  DnItem *t;
  DnRRule rr;
  int was;
  if (!ensure(s)) return DN_ENOMEM;
  if (!f->id) { if (!(t = dn_task_new(&cals, NULL, f->title, dp_now())) || !(c = list_of(t))) return DN_ENOMEM; f->id = KEY(c->id, t->id); }
  else if (!(t = task_of(f->id, &c))) return DN_ENOTFOUND;
  if (dn_item_set(&t->summary, f->title) || dn_item_set(&t->description, f->notes[0] ? f->notes : NULL)) return DN_ENOMEM;
  if (f->start != PIM_NODAY) t->start = dn_ct_date(f->start); else memset(&t->start, 0, sizeof t->start);
  if (f->due != PIM_NODAY) t->end = dn_ct_date(f->due > f->start || f->start == PIM_NODAY ? f->due : f->start);
  else t->end.kind = DN_CT_NONE;
  cats_clear(&t->cat, &t->ncat);
  split_list(f->categories, cat_item, t);
  dn_item_set_importance(t, f->importance);
  alarms_clear(t);
  if (f->remind && !dn_item_add_alarm(t, 0)) t->alarm[t->nalarm - 1].at = f->remind;
  if (f->recur.kind != PIM_RECUR_NONE) {
    long d = f->start != PIM_NODAY ? f->start : f->due != PIM_NODAY ? f->due : dn_local_day(dp_now(), dp_tzoff());
    if (rule_from_recur(&f->recur, (DnTime)(d * 86400L - dp_tzoff() * 60L), 1, &rr)) {
      if (t->start.kind == DN_CT_NONE && t->end.kind == DN_CT_NONE) t->end = dn_ct_date(d);
      dn_item_set_rrule(t, &rr);
    }
  } else dn_item_set_rrule(t, NULL);
  was = dn_task_done(t);
  if (f->status == PIM_TS_COMPLETED || f->percent >= 100) { if (!was) dn_task_complete(&cals, c, t, dp_now(), NULL); }
  else {
    if (was) dn_task_uncomplete(&cals, c, t, dp_now());
    t->percent = f->percent > 0 && f->percent < 100 ? f->percent : 0;
    t->status = f->status == PIM_TS_DEFERRED ? DN_ST_CANCELLED : f->status == PIM_TS_IN_PROGRESS || t->percent ? DN_ST_IN_PROCESS : DN_ST_NEEDS_ACTION;
  }
  dn_cal_changed(&cals, c, t, dp_now());
  dn_task_sync_message(s, t);
  if (id) *id = f->id;
  save();
  return DN_OK;
}
int pim_task_follow(DnStore *s, u32 id, int when, long custom_due)
{
  DnCal *c;
  DnItem *t;
  int r;
  if (!ensure(s) || !(t = task_of(id, &c))) return DN_ENOTFOUND;
  r = dn_task_follow_up(&cals, c, t, when, PIM_NODAY, custom_due, dp_now(), dp_week_start(), 0x3E);
  save();
  return r;
}
int pim_task_report(DnStore *s, u32 id, DnCompose *c)
{
  DnCal *cal;
  DnItem *t;
  DnBuf b;
  PimTaskForm f;
  char day[16];
  int y, m, d, r;
  if (!ensure(s) || !(t = task_of(id, &cal)) || pim_task_get(s, id, &f)) return DN_ENOTFOUND;
  dn_buf_init(&b);
  dn_buf_printf(&b, "%s %s\n", tru("Subject:"), f.title);
  if (f.start != PIM_NODAY) { dn_civil_from_days(f.start, &y, &m, &d); snprintf(day, sizeof day, "%04d-%02d-%02d", y, m, d); dn_buf_printf(&b, "%s %s\n", tru("Start date:"), day); }
  if (f.due != PIM_NODAY) { dn_civil_from_days(f.due, &y, &m, &d); snprintf(day, sizeof day, "%04d-%02d-%02d", y, m, d); dn_buf_printf(&b, "%s %s\n", tru("Due date:"), day); }
  dn_buf_printf(&b, "%s %s\n", tru("Status:"), tru(dn_task_status_label(t)));
  dn_buf_printf(&b, "%s %d%%\n", tru("% Complete:"), f.percent);
  dn_buf_printf(&b, "%s %s\n", tru("Priority:"), tru(f.importance == DN_IMP_HIGH ? "High" : f.importance == DN_IMP_LOW ? "Low" : "Normal"));
  if (f.notes[0]) dn_buf_printf(&b, "\n%s\n", f.notes);
  r = b.oom ? DN_ENOMEM : dn_compose_set(&c->text, dn_buf_str(&b));
  dn_buf_free(&b);
  if (!r) prefixed(c, tru("Task Status Report: "), f.title);
  return r;
}
int pim_task_message(DnStore *s, u32 id, u32 *folder, u32 *msg)
{
  DnCal *c;
  DnItem *t;
  DnFolder *f;
  if (!ensure(s) || !(t = task_of(id, &c)) || dn_task_message(s, t, &f, msg)) return DN_ENOTFOUND;
  *folder = f->id;
  return DN_OK;
}
int pim_task_from_message(DnStore *s, DnFolder *f, u32 msg)
{
  DnItem *t = NULL;
  int r;
  if (!ensure(s)) return DN_ENOMEM;
  if ((r = dn_task_from_message(&cals, NULL, s, f, msg, dp_now(), &t))) return r;
  save();
  return DN_OK;
}

/* ---------------------------------------------------------------- invitations in mail */
int pim_invite(DnStore *s, const char *raw, size_t n, PimInvite *out)
{
  DnInvite inv;
  const char *me[16];
  int nme = my_addrs(s, me, 16);
  memset(out, 0, sizeof *out);
  if (!ensure(s) || dn_invite_read(raw, n, me, nme, &inv)) return DN_ENOTFOUND;
  if (!inv.ev) { dn_invite_free(&inv); return DN_ENOTFOUND; }
  out->method = inv.method; out->me = inv.me;
  dn_strlcpy(out->title, inv.ev->summary ? inv.ev->summary : "", sizeof out->title);
  dn_strlcpy(out->location, inv.ev->location ? inv.ev->location : "", sizeof out->location);
  dn_strlcpy(out->organizer, inv.ev->org_name && inv.ev->org_name[0] ? inv.ev->org_name : inv.ev->org_addr ? inv.ev->org_addr : "", sizeof out->organizer);
  dn_strlcpy(out->org_addr, inv.ev->org_addr ? inv.ev->org_addr : "", sizeof out->org_addr);
  out->start = dn_ct_time(&inv.ev->start, &zone);
  out->end = inv.ev->end.kind != DN_CT_NONE ? dn_ct_time(&inv.ev->end, &zone) : out->start;
  {
    int i;
    DnItem *mine;
    for (i = 0; i < cals.ncal && !out->incal; i++)
      if (cals.cal[i]->kind == DN_CAL_EVENTS && inv.ev->uid && (mine = dn_cal_find(cals.cal[i], inv.ev->uid, NULL))) { out->incal = 1; out->partstat = my_response(s, mine); }
    if (inv.method == DN_ITIP_REPLY || inv.method == DN_ITIP_COUNTER) {
      if (inv.ev->natt) {
        out->partstat = inv.ev->att[0].partstat;
        dn_strlcpy(out->attendee, inv.ev->att[0].name && inv.ev->att[0].name[0] ? inv.ev->att[0].name : inv.ev->att[0].addr, sizeof out->attendee);
      }
    }
  }
  dn_invite_free(&inv);
  return DN_OK;
}
int pim_invite_respond_ex(DnStore *s, u32 account, const char *raw, size_t n, int answer, DnTime ns, DnTime ne, const char *comment, char *err, int cap)
{
  DnInvite inv;
  DnCompose c;
  DnCalTime cs, ce;
  const char *me[16];
  DnAccount *a = dn_account_get(s, account);
  int nme = my_addrs(s, me, 16), r, what = 0, i;
  u32 id;
  err[0] = 0;
  if (answer < 0 || answer > 3 || !ensure(s) || dn_invite_read(raw, n, me, nme, &inv) || !inv.ev) { dn_strlcpy(err, "This message holds no meeting to answer.", (size_t)cap); return DN_ENOTFOUND; }
  dn_compose_init(&c);
  if (a && (!a->address || !a->address[0])) a = NULL;
  if (!a) for (i = 0; i < s->nacc; i++) if (s->acc[i]->address && s->acc[i]->address[0]) { a = s->acc[i]; account = a->id; break; }
  if (a) { dn_compose_set(&c.from.name, a->fullname ? a->fullname : ""); dn_compose_set(&c.from.addr, a->address ? a->address : ""); }
  if (answer == 3) { cs = ct_like(&inv.ev->start, ns); ce = ct_like(inv.ev->end.kind != DN_CT_NONE ? &inv.ev->end : &inv.ev->start, ne); }
  r = dn_itip_reply_mail(&c, inv.ev, answer_ps[answer], comment && *comment ? comment : NULL, answer == 3 ? &cs : NULL, answer == 3 ? &ce : NULL,
                         tru(answer_prefix[answer]), dp_now(), dp_tzoff());
  if (!r && a && a->kind != DN_ACC_LOCAL) r = dn_itip_send(s, account, &c, &id);
  if (!r) r = dn_itip_apply(&cals, dn_cal_default(&cals, DN_CAL_EVENTS), &inv, me, nme, answer_ps[answer], dp_now(), &what);
  if (r) dn_strlcpy(err, dn_strerror(r), (size_t)cap);
  dn_compose_free(&c);
  dn_invite_free(&inv);
  save();
  return r;
}
int pim_invite_respond(DnStore *s, u32 account, const char *raw, size_t n, int answer, char *err, int cap)
{
  return pim_invite_respond_ex(s, account, raw, n, answer, 0, 0, NULL, err, cap);
}
int pim_invite_apply(DnStore *s, const char *raw, size_t n, int *what)
{
  DnInvite inv;
  const char *me[16];
  int nme = my_addrs(s, me, 16), r;
  *what = DN_ITIP_NONE;
  if (!ensure(s) || dn_invite_read(raw, n, me, nme, &inv)) return DN_ENOTFOUND;
  if (inv.method != DN_ITIP_REPLY && inv.method != DN_ITIP_CANCEL) { dn_invite_free(&inv); return DN_EINVAL; }   /* (a request is answered) */
  r = dn_itip_apply(&cals, dn_cal_default(&cals, DN_CAL_EVENTS), &inv, me, nme, DN_PS_NEEDS_ACTION, dp_now(), what);
  dn_invite_free(&inv);
  save();
  return r;
}
int pim_meeting_from_message(DnStore *s, const char *raw, size_t n, PimEventForm *f)
{
  DnMime m;
  static const char *const fields[] = { "From", "To", "Cc", NULL };
  int i, j;
  DnTime t = dp_now() + 3600;
  pim_event_form(f, t - t % 1800, 0);
  if (dn_mime_parse(raw, n, &m)) return DN_EFORMAT;
  {
    char *v = dn_field_text(&m.top, "Subject");
    if (v) { dn_strlcpy(f->title, v, sizeof f->title); dn_free(v); }
  }
  for (i = 0; fields[i]; i++) {
    char *v = dn_field_text(&m.top, fields[i]);
    DnAddrList l;
    if (!v) continue;
    memset(&l, 0, sizeof l);
    dn_addr_parse(v, strlen(v), &l);
    for (j = 0; j < l.n; j++) if (l.a[j].addr && strchr(l.a[j].addr, '@') && !is_me(s, l.a[j].addr) && !strstr(f->attendees, l.a[j].addr))
      addr_append(f->attendees, sizeof f->attendees, l.a[j].name, l.a[j].addr);
    dn_addrlist_free(&l);
    dn_free(v);
  }
  dn_mime_free(&m);
  return DN_OK;
}

/* ---------------------------------------------------------------- people: completion, Check Names, who was written to */
void pim_note_sent(DnStore *s, const DnCompose *c) { if (ensure(s)) { dn_people_note_compose(&ppl, c, dp_now()); dn_people_save(&ppl); } }
int pim_resolve(DnStore *s, const char *text, DnAddrList *out) { return ensure(s) ? dn_people_resolve(&ppl, text, dp_now(), out) : DN_ENOMEM; }

/* the people of the folders opened (as tests/pim_stub.c), after the core's */
#define NPEOPLE 1024
typedef struct { char *addr, *name; int count; } Person;
static Person people[NPEOPLE];
static int npeople;
static u32 learned[64]; static int nlearned;
static void see(const char *name, const char *addr)
{
  int i;
  if (!addr || !strchr(addr, '@') || strlen(addr) > 100) return;
  for (i = 0; i < npeople; i++) if (dn_addr_same(people[i].addr, addr)) { people[i].count++; return; }
  if (npeople == NPEOPLE) return;
  if (!(people[npeople].addr = dn_strdup(addr))) return;
  if (!(people[npeople].name = dn_strdup(name ? name : ""))) { dn_free(people[npeople].addr); return; }
  people[npeople++].count = 1;
}
void pim_learn_folder(DnStore *s, const DnFolder *f)
{
  int i;
  if (!f || !f->loaded) return;
  for (i = 0; i < nlearned; i++) if (learned[i] == f->id) return;
  if (nlearned < 64) learned[nlearned++] = f->id;
  if (f->kind == FK_SENT && ensure(s)) { dn_people_scan_sent(&ppl, s, (DnFolder *)f); return; }
  for (i = 0; i < f->nmsg && i < 3000; i++) {
    const DnMsg *m = &f->msg[f->nmsg - 1 - i];
    if (!(m->flags & MF_GONE) && f->kind != FK_DRAFTS && f->kind != FK_OUTBOX) see(m->from_name, m->from_addr);
  }
}
static int starts_word(const char *s, const char *p)
{
  DnBuf a, b;
  const char *q;
  int ok = 0;
  dn_buf_init(&a); dn_buf_init(&b);
  dn_fold(s, strlen(s), &a); dn_fold(p, strlen(p), &b);
  if (b.n) for (q = dn_buf_str(&a); *q; q++) if ((q == dn_buf_str(&a) || q[-1] == ' ' || q[-1] == '.' || q[-1] == '<') && !strncmp(q, dn_buf_str(&b), b.n)) { ok = 1; break; }
  dn_buf_free(&a); dn_buf_free(&b);
  return ok;
}
static void add_line(char (*out)[128], int *k, int max, const char *name, const char *addr)
{
  DnAddr a;
  DnBuf b;
  int i;
  char line[128];
  if (*k >= max || !addr || !addr[0]) return;
  a.name = (char *)(name ? name : ""); a.addr = (char *)addr;
  dn_buf_init(&b);
  dn_addr_display(&a, &b);
  dn_strlcpy(line, dn_buf_str(&b), sizeof line);
  dn_buf_free(&b);
  for (i = 0; i < *k; i++) if (!strcmp(out[i], line)) return;
  dn_strlcpy(out[(*k)++], line, 128);
}
int pim_complete(DnStore *s, const char *prefix, char (*out)[128], int max)
{
  DnSuggestList l;
  int k = 0, i, best;
  if (!prefix || !*prefix) return 0;
  if (ensure(s) && !dn_people_complete(&ppl, prefix, max, dp_now(), &l)) {
    for (i = 0; i < l.n; i++) add_line(out, &k, max, l.v[i].name, l.v[i].addr);
    dn_suggest_free(&l);
  }
  /* then the senders of the folders opened, the most frequent first */
  while (k < max) {
    best = -1;
    for (i = 0; i < npeople; i++) if (people[i].count > 0 && (starts_word(people[i].name, prefix) || starts_word(people[i].addr, prefix)) && (best < 0 || people[i].count > people[best].count)) best = i;
    if (best < 0) break;
    add_line(out, &k, max, people[best].name, people[best].addr);
    people[best].count = -people[best].count;            /* (taken: put back below) */
  }
  for (i = 0; i < npeople; i++) if (people[i].count < 0) people[i].count = -people[i].count;
  return k;
}

/* ---------------------------------------------------------------- (round 4) notes */
int pim_notes(DnStore *s, PimNote *out, int max)
{
  int i, n = 0;
  if (!ensure(s)) return 0;
  dn_free(hits); hits = NULL; nhits = 0;
  if (dn_notes_list(&cals, &hits, &nhits)) return 0;
  for (i = 0; i < nhits && n < max; i++) {
    const DnItem *it = hits[i].item;
    PimNote *p = &out[n++];
    p->id = KEY(hits[i].cal->id, it->id);
    p->title = it->summary ? it->summary : "";
    p->text = it->description ? it->description : p->title;
    p->modified = it->modified;
  }
  return n;
}
int pim_note_save(DnStore *s, u32 id, const char *text, u32 *out)
{
  DnCal *c;
  DnItem *it;
  int r;
  if (!ensure(s)) return DN_EIO;
  if (!id) {
    if (!(it = dn_note_new(&cals, NULL, text, NULL, dp_now()))) return DN_ENOMEM;
    c = dn_cal_default(&cals, DN_CAL_NOTES);
    if (out) *out = c ? KEY(c->id, it->id) : 0;
    save();
    return DN_OK;
  }
  if (!(c = dn_cal_get(&cals, KCOLL(id))) || !(it = dn_cal_item(c, KITEM(id)))) return DN_ENOTFOUND;
  if ((r = dn_note_set_text(&cals, c, it, text, dp_now()))) return r;
  if (out) *out = id;
  save();
  return DN_OK;
}
int pim_note_delete(DnStore *s, u32 id)
{
  DnCal *c;
  int r;
  if (!ensure(s)) return DN_EIO;
  if (!(c = dn_cal_get(&cals, KCOLL(id)))) return DN_ENOTFOUND;
  if ((r = dn_cal_delete(&cals, c, KITEM(id)))) return r;
  save();
  return DN_OK;
}
