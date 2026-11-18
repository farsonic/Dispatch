/* test_calendar.c - calendars in the store, instances of series, the views' layouts, free/busy,
 * Find a Time, reminders, search, occurrences changed and series cut, .ics in and out.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "../core/calendar.h"

static char pim_dir[700];
static const char *pim_fresh(const char *name)
{
  char cmd[2600];
  snprintf(pim_dir, sizeof pim_dir, "%s/%s", t_tmpdir(), name);
  /* the files the store and the pim modules make, by name (never a recursive delete) */
  snprintf(cmd, sizeof cmd, "mkdir -p '%s' && cd '%s' && rm -f store.txt store.new store.old f*.mbx f*.idx f*.new "
           "cal*.ics cal*.new cal*.old ab*.vcf ab*.new ab*.old people.txt people.new people.old", pim_dir, pim_dir);
  if (system(cmd) != 0) printf("could not make %s\n", pim_dir);
  return pim_dir;
}
static DnItem *ev(const char *summary, DnCalTime s, DnCalTime e)
{
  DnItem *it = dn_item_new(DN_ITEM_EVENT);
  dn_item_set(&it->summary, summary);
  it->start = s;
  it->end = e;
  return it;
}
static DnCalTime zt(const DnZone *z, int y, int mo, int d, int h, int mi) { return dn_ct_zoned(dn_wall_make(y, mo, d, h, mi, 0), z); }
#define NOW dn_time_make(2026, 11, 18, 9, 0, 0, 0)

TEST(cal_store)
{
  DnStore *s;
  DnCalSet set;
  DnCal *c, *c2;
  const DnZone *ber = dn_zone_find("Europe/Berlin");
  u32 id;
  int i, kinds[DN_CAL_KINDS] = { 0, 0, 0, 0 };
  CHECK_INT(dn_store_open(pim_fresh("cal1"), &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  CHECK_INT(set.ncal, 4);
  for (i = 0; i < set.ncal; i++) kinds[set.cal[i]->kind]++;
  CHECK(kinds[0] == 1 && kinds[1] == 1 && kinds[2] == 1 && kinds[3] == 1);
  c = dn_cal_default(&set, DN_CAL_EVENTS);
  CHECK(c && !strcmp(c->name, "Calendar"));
  CHECK_INT(dn_cal_put(&set, c, ev("Dentist", zt(ber, 2026, 11, 20, 14, 0), zt(ber, 2026, 11, 20, 15, 0)), NOW, &id), DN_OK);
  CHECK(dn_cal_item(c, id) && dn_cal_item(c, id)->uid && strstr(dn_cal_item(c, id)->uid, "@dispatch.invalid"));
  CHECK_INT(dn_cal_item(c, id)->created, NOW);
  c2 = dn_cal_add(&set, DN_CAL_EVENTS, "Work");
  CHECK(c2 != NULL);
  dn_cal_set_color(&set, c2, 0x00ff00);
  dn_cal_put(&set, c2, ev("Release \303\244", dn_ct_date(dn_days_from_civil(2026, 12, 1)), dn_ct_date(dn_days_from_civil(2026, 12, 2))), NOW, NULL);
  dn_cals_close(&set);
  dn_store_close(s);
  /* read back */
  CHECK_INT(dn_store_open(pim_dir, &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  CHECK_INT(set.ncal, 5);
  c2 = NULL;
  for (i = 0; i < set.ncal; i++) if (!strcmp(set.cal[i]->name, "Work")) c2 = set.cal[i];
  CHECK(c2 && c2->rgb == 0x00ff00 && c2->n == 1 && !strcmp(c2->item[0]->summary, "Release \303\244") && dn_item_all_day(c2->item[0]));
  c = dn_cal_default(&set, DN_CAL_EVENTS);
  CHECK(c && c->n == 1 && c->item[0]->start.zone == ber);
  if (c2) {
    CHECK_INT(dn_cal_rename(&set, c2, "Office"), DN_OK);
    CHECK_INT(dn_cal_remove(&set, c2->id), DN_OK);
  }
  CHECK_INT(set.ncal, 4);
  dn_cals_close(&set);
  dn_store_close(s);
  CHECK_INT(dn_store_open(pim_dir, &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  CHECK_INT(set.ncal, 4);
  dn_cals_close(&set);
  dn_store_close(s);
}

TEST(cal_instances)
{
  DnCalSet set;
  DnCal c;
  DnItem *w, *x;
  DnInstList l;
  DnRRule r;
  const DnZone *ber = dn_zone_find("Europe/Berlin"), *ny = dn_zone_find("America/New_York");
  char b[24];
  memset(&set, 0, sizeof set);
  memset(&c, 0, sizeof c);
  c.kind = DN_CAL_EVENTS;
  c.visible = 1;
  {
    DnCal *cp = &c;
    set.cal = &cp;
    set.ncal = 1;
    set.view = ber;
    /* weekly on Mondays at 09:00 Berlin, 10 times, from 2026-10-19: across the October change */
    w = ev("Standup", zt(ber, 2026, 10, 19, 9, 0), zt(ber, 2026, 10, 19, 9, 15));
    dn_item_set(&w->uid, "series1");
    dn_rrule_parse("FREQ=WEEKLY;COUNT=10", &r);
    dn_item_set_rrule(w, &r);
    dn_item_add_exdate(w, zt(ber, 2026, 11, 2, 9, 0));
    dn_item_add_alarm(w, -600);
    dn_cal_put(&set, &c, w, NOW, NULL);
    /* the 9th moved to the 10th at 11:00 */
    x = ev("Standup (moved)", zt(ber, 2026, 11, 10, 11, 0), zt(ber, 2026, 11, 10, 11, 30));
    dn_item_set(&x->uid, "series1");
    x->rid = zt(ber, 2026, 11, 9, 9, 0);
    dn_cal_put(&set, &c, x, NOW, NULL);
    CHECK_INT(dn_cal_instances(&set, NULL, dn_time_make(2026, 10, 1, 0, 0, 0, 0), dn_time_make(2027, 1, 1, 0, 0, 0, 0), &l), DN_OK);
    CHECK_INT(l.n, 9);
    if (l.n == 9) {
      /* 09:00 local before and after the clocks went back */
      CHECK_INT(l.v[0].start, dn_time_make(2026, 10, 19, 7, 0, 0, 0));
      CHECK_INT(l.v[1].start, dn_time_make(2026, 10, 26, 8, 0, 0, 0));
      /* 11-02 left out, 11-09 moved to the 10th */
      CHECK(l.v[2].item == x && l.v[2].start == dn_time_make(2026, 11, 10, 10, 0, 0, 0));
      CHECK_INT(l.v[3].start, dn_time_make(2026, 11, 16, 8, 0, 0, 0));
      dn_wall_format(l.v[2].rid.w, 0, b);
      CHECK_STR(b, "20261109T090000");
      CHECK(l.v[0].recurring && l.v[0].end - l.v[0].start == 900);
    }
    dn_insts_free(&l);
    /* a window that holds only the moved one */
    CHECK_INT(dn_cal_instances(&set, NULL, dn_time_make(2026, 11, 10, 0, 0, 0, 0), dn_time_make(2026, 11, 11, 0, 0, 0, 0), &l), DN_OK);
    CHECK(l.n == 1 && l.v[0].item == x);
    dn_insts_free(&l);
    /* its occurrence's day holds nothing (moved away) */
    CHECK_INT(dn_cal_instances(&set, NULL, dn_time_make(2026, 11, 9, 0, 0, 0, 0), dn_time_make(2026, 11, 9, 23, 0, 0, 0), &l), DN_OK);
    CHECK_INT(l.n, 0);
    dn_insts_free(&l);
    /* New York's 9:00, seen from Berlin, all-day and floating ones */
    dn_cal_put(&set, &c, ev("NY call", zt(ny, 2026, 11, 20, 9, 0), zt(ny, 2026, 11, 20, 10, 0)), NOW, NULL);
    dn_cal_put(&set, &c, ev("Trip", dn_ct_date(dn_days_from_civil(2026, 11, 20)), dn_ct_date(dn_days_from_civil(2026, 11, 23))), NOW, NULL);
    dn_cal_put(&set, &c, ev("Lunch", zt(NULL, 2026, 11, 20, 12, 0), zt(NULL, 2026, 11, 20, 13, 0)), NOW, NULL);
    CHECK_INT(dn_cal_instances(&set, NULL, dn_day_start(dn_days_from_civil(2026, 11, 20), ber), dn_day_start(dn_days_from_civil(2026, 11, 21), ber), &l), DN_OK);
    CHECK_INT(l.n, 3);
    if (l.n == 3) {
      CHECK(l.v[0].all_day && !strcmp(l.v[0].item->summary, "Trip") && l.v[0].day1 - l.v[0].day0 == 2);
      CHECK(!strcmp(l.v[1].item->summary, "Lunch") && l.v[1].start == dn_time_make(2026, 11, 20, 11, 0, 0, 0));
      CHECK(!strcmp(l.v[2].item->summary, "NY call") && dn_zone_wall(ber, l.v[2].start).sec == 15 * 3600);
    }
    dn_insts_free(&l);
    /* the next occurrence after a time */
    {
      DnCalTime occ;
      CHECK_INT(dn_item_next(w, ber, dn_time_make(2026, 11, 1, 0, 0, 0, 0), &occ), DN_OK);
      dn_wall_format(occ.w, 0, b);
      CHECK_STR(b, "20261109T090000");    /* 11-02 is excluded... by the instances, not the rule: */
    }
    {
      int i;
      for (i = 0; i < c.n; i++) dn_item_free(c.item[i]);
      dn_free(c.item);
    }
  }
}

TEST(cal_views)
{
  long d[42], nov18 = dn_days_from_civil(2026, 11, 18);
  int n;
  char b[24];
  n = dn_view_days(DN_VIEW_DAY, nov18, 1, 0, d);
  CHECK(n == 1 && d[0] == nov18);
  n = dn_view_days(DN_VIEW_WEEK, nov18, 1, 0, d);
  CHECK(n == 7 && d[0] == dn_days_from_civil(2026, 11, 16));
  n = dn_view_days(DN_VIEW_WEEK, nov18, 0, 0, d);
  CHECK(n == 7 && d[0] == dn_days_from_civil(2026, 11, 15));
  n = dn_view_days(DN_VIEW_WORKWEEK, nov18, 1, 0, d);
  CHECK(n == 5 && d[0] == dn_days_from_civil(2026, 11, 16) && d[4] == dn_days_from_civil(2026, 11, 20));
  n = dn_view_days(DN_VIEW_WORKWEEK, nov18, 0, (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3), d);   /* Sunday to Wednesday */
  CHECK(n == 4 && d[0] == dn_days_from_civil(2026, 11, 15));
  /* November 2026 begins on a Sunday: with Monday first the grid starts on 26 October, six weeks */
  n = dn_view_days(DN_VIEW_MONTH, nov18, 1, 0, d);
  CHECK(n == 42 && d[0] == dn_days_from_civil(2026, 10, 26));
  n = dn_view_days(DN_VIEW_MONTH, nov18, 0, 0, d);
  CHECK(n == 35 && d[0] == dn_days_from_civil(2026, 11, 1));
  /* February 2026 begins on a Sunday too, 28 days: four weeks with Sunday first */
  n = dn_view_days(DN_VIEW_MONTH, dn_days_from_civil(2026, 2, 10), 0, 0, d);
  CHECK_INT(n, 28);
  dn_wall_format(dn_wall_make(1970, 1, 1, 0, 0, 0), DN_WP_DATE, b);
  CHECK_INT(dn_view_step(DN_VIEW_MONTH, dn_days_from_civil(2026, 1, 31), 1), dn_days_from_civil(2026, 2, 28));
  CHECK_INT(dn_view_step(DN_VIEW_MONTH, dn_days_from_civil(2026, 1, 31), -1), dn_days_from_civil(2025, 12, 31));
  CHECK_INT(dn_view_step(DN_VIEW_WORKWEEK, nov18, -1), nov18 - 7);
  CHECK_INT(dn_view_step(DN_VIEW_DAY, nov18, 1), nov18 + 1);
}

static void put_inst(DnInstList *l, DnItem *it, DnTime s, DnTime e, int all_day, long d0, long d1)
{
  DnInst *x;
  l->v = (DnInst *)dn_realloc(l->v, (size_t)(l->n + 1) * sizeof *l->v);
  x = &l->v[l->n++];
  memset(x, 0, sizeof *x);
  x->item = it; x->start = s; x->end = e; x->all_day = all_day; x->day0 = d0; x->day1 = d1;
}
TEST(cal_layout)
{
  DnInstList l;
  DnLayout lay;
  DnItem dummy;
  long days[42], d16 = dn_days_from_civil(2026, 11, 16);
  int n, i;
  memset(&l, 0, sizeof l);
  memset(&dummy, 0, sizeof dummy);
#define T(d, h, m) dn_time_make(2026, 11, d, h, m, 0, 0)
  put_inst(&l, &dummy, T(16, 0, 0), T(19, 0, 0), 1, d16, d16 + 2);          /* 0: all day Mon-Wed */
  put_inst(&l, &dummy, T(17, 0, 0), T(18, 0, 0), 1, d16 + 1, d16 + 1);      /* 1: all day Tue */
  put_inst(&l, &dummy, T(16, 9, 0), T(16, 10, 0), 0, d16, d16);             /* 2-4: three overlapping on Monday */
  put_inst(&l, &dummy, T(16, 9, 30), T(16, 11, 0), 0, d16, d16);
  put_inst(&l, &dummy, T(16, 10, 0), T(16, 10, 30), 0, d16, d16);
  put_inst(&l, &dummy, T(16, 14, 0), T(16, 14, 0), 0, d16, d16);            /* 5: no length */
  put_inst(&l, &dummy, T(17, 23, 0), T(18, 1, 0), 0, d16 + 1, d16 + 2);     /* 6: past midnight */
  put_inst(&l, &dummy, T(18, 8, 0), T(20, 8, 0), 0, d16 + 2, d16 + 4);      /* 7: 48 hours: the band */
  n = dn_view_days(DN_VIEW_WEEK, d16, 1, 0, days);
  CHECK_INT(dn_layout_days(&l, days, n, NULL, &lay), DN_OK);
  CHECK_INT(lay.nband, 3);
  CHECK_INT(lay.band_rows, 2);
  for (i = 0; i < lay.nband; i++) {
    if (lay.band[i].inst == 0) CHECK(lay.band[i].first == 0 && lay.band[i].last == 2 && lay.band[i].row == 0);
    if (lay.band[i].inst == 1) CHECK(lay.band[i].row == 1);
    if (lay.band[i].inst == 7) CHECK(lay.band[i].first == 2 && lay.band[i].last == 4 && lay.band[i].row == 1);
  }
  CHECK_INT(lay.nbox, 6);
  for (i = 0; i < lay.nbox; i++) {
    const DnDayBox *b = &lay.box[i];
    switch (b->inst) {
    case 2: CHECK(b->col == 0 && b->top == 540 && b->bottom == 600 && b->lane == 0 && b->nlanes == 2); break;
    case 3: CHECK(b->lane == 1 && b->nlanes == 2); break;
    case 4: CHECK(b->lane == 0 && b->nlanes == 2); break;      /* after 2 ends */
    case 5: CHECK(b->top == 840 && b->bottom == 840 + DN_LAYOUT_MIN && b->nlanes == 1); break;
    case 6:
      if (b->col == 1) CHECK(b->top == 1380 && b->bottom == 1440 && b->cont_after && !b->cont_before);
      else CHECK(b->col == 2 && b->top == 0 && b->bottom == 60 && b->cont_before);
      break;
    default: CHECK(0);
    }
  }
  dn_layout_free(&lay);
  /* work week: Saturday and Sunday aren't there */
  n = dn_view_days(DN_VIEW_WORKWEEK, d16, 1, 0, days);
  CHECK_INT(dn_layout_days(&l, days, n, NULL, &lay), DN_OK);
  for (i = 0; i < lay.nband; i++) if (lay.band[i].inst == 7) CHECK(lay.band[i].last == 4 && !lay.band[i].cont_after);
  dn_layout_free(&lay);
  /* month view with two lanes a cell */
  n = dn_view_days(DN_VIEW_MONTH, d16, 1, 0, days);
  CHECK_INT(dn_layout_month(&l, days, n / 7, 2, &lay), DN_OK);
  /* Monday 16th (week 3, column 0): bars 0 and three timed ones, 2 shown */
  CHECK_INT(lay.more[3 * 7 + 0], 3);
  CHECK_INT(lay.band_rows, 2);
  for (i = 0; i < lay.nband; i++) if (lay.band[i].inst == 0) CHECK(lay.band[i].week == 3 && lay.band[i].first == 0 && lay.band[i].last == 2 && lay.band[i].row == 0);
  dn_layout_free(&lay);
  /* a bar over a week's end is cut in two */
  l.n = 0;
  put_inst(&l, &dummy, T(21, 0, 0), T(24, 0, 0), 1, d16 + 5, d16 + 7);
  CHECK_INT(dn_layout_month(&l, days, n / 7, 3, &lay), DN_OK);
  CHECK_INT(lay.nband, 2);
  if (lay.nband == 2) {
    CHECK(lay.band[0].week == 3 && lay.band[0].first == 5 && lay.band[0].last == 6 && lay.band[0].cont_after);
    CHECK(lay.band[1].week == 4 && lay.band[1].first == 0 && lay.band[1].last == 0 && lay.band[1].cont_before);
  }
  dn_layout_free(&lay);
  dn_insts_free(&l);
#undef T
}

TEST(cal_freebusy_reminders_search)
{
  DnCalSet set;
  DnCal c, *cp = &c;
  DnBusyList fb, other;
  DnItem *a, *b;
  DnRRule r;
  DnReminderList rl;
  DnTime t[16];
  DnHit *hits;
  int n, nh;
  const char *me[1];
  const DnZone *utc = dn_zone_utc();
  me[0] = "me@example.org";
  memset(&set, 0, sizeof set);
  memset(&c, 0, sizeof c);
  c.kind = DN_CAL_EVENTS;
  c.visible = 1;
  set.cal = &cp;
  set.ncal = 1;
  set.view = utc;
#define U(d, h, m) dn_ct_utc(dn_time_make(2026, 11, d, h, m, 0, 0))
  a = ev("Budget caf\303\251", U(18, 9, 0), U(18, 10, 0));
  dn_item_add_cat(a, "Finance");
  dn_item_add_alarm(a, -900);
  dn_cal_put(&set, &c, a, NOW, NULL);
  b = ev("Maybe", U(18, 9, 30), U(18, 11, 0));
  b->busy = DN_BUSY_TENTATIVE;
  dn_item_add_attendee(b, "Ada@example.org", "Ada Lovelace", DN_ROLE_REQ, DN_PS_ACCEPTED, 0);
  dn_cal_put(&set, &c, b, NOW, NULL);
  b = ev("Declined", U(18, 13, 0), U(18, 14, 0));
  dn_item_add_attendee(b, "ME@example.org", NULL, DN_ROLE_REQ, DN_PS_DECLINED, 0);
  dn_cal_put(&set, &c, b, NOW, NULL);
  b = ev("Free", U(18, 15, 0), U(18, 16, 0));
  b->busy = DN_BUSY_FREE;
  dn_cal_put(&set, &c, b, NOW, NULL);
  b = ev("Away", U(18, 10, 30), U(18, 12, 0));
  b->busy = DN_BUSY_OOF;
  dn_cal_put(&set, &c, b, NOW, NULL);
  b = ev("Daily", U(19, 8, 0), U(19, 8, 30));
  dn_rrule_parse("FREQ=DAILY", &r);
  dn_item_set_rrule(b, &r);
  dn_item_add_alarm(b, -300);
  dn_cal_put(&set, &c, b, NOW, NULL);
  CHECK_INT(dn_cal_freebusy(&set, dn_time_make(2026, 11, 18, 0, 0, 0, 0), dn_time_make(2026, 11, 19, 0, 0, 0, 0), me, 1, &fb), DN_OK);
  /* 9-9:30 busy, 9:30-10 busy (busy beats tentative), 10-10:30 tentative, 10:30-12 out of office */
  CHECK_INT(fb.n, 3);
  if (fb.n == 3) {
    CHECK(fb.v[0].start == dn_time_make(2026, 11, 18, 9, 0, 0, 0) && fb.v[0].end == dn_time_make(2026, 11, 18, 10, 0, 0, 0) && fb.v[0].type == DN_BUSY_BUSY);
    CHECK(fb.v[1].end == dn_time_make(2026, 11, 18, 10, 30, 0, 0) && fb.v[1].type == DN_BUSY_TENTATIVE);
    CHECK(fb.v[2].end == dn_time_make(2026, 11, 18, 12, 0, 0, 0) && fb.v[2].type == DN_BUSY_OOF);
  }
  {
    DnItem *f = dn_freebusy_item(&fb, dn_time_make(2026, 11, 18, 0, 0, 0, 0), dn_time_make(2026, 11, 19, 0, 0, 0, 0), "boss@example.com", "me@example.org", NOW);
    DnBuf out;
    dn_buf_init(&out);
    CHECK(f && dn_ical_write(&f, 1, "REPLY", NULL, &out) == DN_OK);
    CHECK(strstr(dn_buf_str(&out), "FREEBUSY;FBTYPE=BUSY-UNAVAILABLE:20261118T103000Z/20261118T120000Z") != NULL);
    dn_buf_free(&out);
    dn_item_free(f);
  }
  /* Find a Time with someone busy 13:00-14:00 and 16:00-17:00: one hour, 9-17 */
  other.n = 2;
  other.v = (DnPeriod *)dn_alloc(2 * sizeof *other.v);
  other.v[0].start = dn_time_make(2026, 11, 18, 13, 0, 0, 0); other.v[0].end = dn_time_make(2026, 11, 18, 14, 0, 0, 0); other.v[0].type = DN_BUSY_BUSY;
  other.v[1].start = dn_time_make(2026, 11, 18, 16, 0, 0, 0); other.v[1].end = dn_time_make(2026, 11, 18, 17, 0, 0, 0); other.v[1].type = DN_BUSY_BUSY;
  {
    DnBusyList both[2];
    both[0] = fb;
    both[1] = other;
    n = dn_find_times(both, 2, dn_time_make(2026, 11, 18, 7, 10, 0, 0), dn_time_make(2026, 11, 19, 0, 0, 0, 0), 3600, 0, 0, 9 * 60, 17 * 60, 30, utc, t, 16);
    /* 12:00, 14:00, 14:30, 15:00 */
    CHECK_INT(n, 4);
    if (n == 4) {
      CHECK_INT(t[0], dn_time_make(2026, 11, 18, 12, 0, 0, 0));
      CHECK_INT(t[1], dn_time_make(2026, 11, 18, 14, 0, 0, 0));
      CHECK_INT(t[3], dn_time_make(2026, 11, 18, 15, 0, 0, 0));
    }
    n = dn_find_times(both, 2, dn_time_make(2026, 11, 18, 7, 10, 0, 0), dn_time_make(2026, 11, 19, 0, 0, 0, 0), 3600, 1, 0, 9 * 60, 17 * 60, 30, utc, t, 16);
    CHECK_INT(n, 4);   /* tentative 10-10:30 doesn't free an hour: still out of office from 10:30 */
    /* Saturday isn't a workday */
    CHECK_INT(dn_find_times(both, 2, dn_time_make(2026, 11, 21, 0, 0, 0, 0), dn_time_make(2026, 11, 22, 0, 0, 0, 0), 3600, 0, 0, 9 * 60, 17 * 60, 30, utc, t, 16), 0);
  }
  dn_busy_free(&fb);
  dn_busy_free(&other);
  /* reminders: 08:45 for Budget, 07:55 each day for Daily */
  CHECK_INT(dn_cal_reminders(&set, dn_time_make(2026, 11, 18, 0, 0, 0, 0), dn_time_make(2026, 11, 20, 0, 0, 0, 0), &rl), DN_OK);
  CHECK_INT(rl.n, 2);     /* the 20th's 07:55 is after the window */
  if (rl.n == 2) {
    CHECK(rl.v[0].when == dn_time_make(2026, 11, 18, 8, 45, 0, 0) && rl.v[0].item == a);
    CHECK(rl.v[1].when == dn_time_make(2026, 11, 19, 7, 55, 0, 0) && rl.v[1].start == dn_time_make(2026, 11, 19, 8, 0, 0, 0));
  }
  dn_reminders_free(&rl);
  /* dismissed; then snoozed until 08:55 */
  dn_cal_dismiss(&set, &c, a, dn_time_make(2026, 11, 18, 8, 46, 0, 0));
  CHECK_INT(dn_cal_reminders(&set, dn_time_make(2026, 11, 18, 0, 0, 0, 0), dn_time_make(2026, 11, 18, 23, 0, 0, 0), &rl), DN_OK);
  CHECK_INT(rl.n, 0);
  dn_reminders_free(&rl);
  dn_cal_snooze(&set, &c, a, dn_time_make(2026, 11, 18, 8, 55, 0, 0));
  CHECK_INT(dn_cal_reminders(&set, dn_time_make(2026, 11, 18, 8, 46, 0, 0), dn_time_make(2026, 11, 18, 23, 0, 0, 0), &rl), DN_OK);
  CHECK(rl.n == 1 && rl.v[0].when == dn_time_make(2026, 11, 18, 8, 55, 0, 0));
  dn_reminders_free(&rl);
  /* search: accents and case ignored, every word, people and categories too */
  CHECK_INT(dn_cal_search(&set, 1u << DN_CAL_EVENTS, "CAFE budget", &hits, &nh), DN_OK);
  CHECK(nh == 1 && hits[0].item == a);
  dn_free(hits);
  CHECK_INT(dn_cal_search(&set, 1u << DN_CAL_EVENTS, "lovelace", &hits, &nh), DN_OK);
  CHECK(nh == 1 && !strcmp(hits[0].item->summary, "Maybe"));
  dn_free(hits);
  CHECK_INT(dn_cal_search(&set, 1u << DN_CAL_EVENTS, "finance cafe", &hits, &nh), DN_OK);
  CHECK_INT(nh, 1);
  dn_free(hits);
  CHECK_INT(dn_cal_search(&set, 1u << DN_CAL_TASKS, "cafe", &hits, &nh), DN_OK);
  CHECK_INT(nh, 0);
  dn_free(hits);
  {
    int i;
    for (i = 0; i < c.n; i++) dn_item_free(c.item[i]);
    dn_free(c.item);
  }
#undef U
}

TEST(cal_occurrences_and_files)
{
  DnStore *s;
  DnCalSet set;
  DnCal *c, *o;
  DnItem *m, *x, *rest;
  DnRRule r;
  DnInstList l;
  DnBuf out;
  int added, updated;
  const DnZone *ber = dn_zone_find("Europe/Berlin");
  CHECK_INT(dn_store_open(pim_fresh("cal2"), &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  set.view = ber;
  c = dn_cal_default(&set, DN_CAL_EVENTS);
  m = ev("Weekly", zt(ber, 2026, 11, 2, 10, 0), zt(ber, 2026, 11, 2, 11, 0));
  dn_rrule_parse("FREQ=WEEKLY;COUNT=8", &r);
  dn_item_set_rrule(m, &r);
  dn_cal_put(&set, c, m, NOW, NULL);
  /* delete the 3rd, change the 4th, cut the series at the 6th */
  CHECK_INT(dn_cal_delete_occurrence(&set, c, m, zt(ber, 2026, 11, 16, 10, 0), NOW), DN_OK);
  x = dn_cal_change_occurrence(&set, c, m, zt(ber, 2026, 11, 23, 10, 0), NOW);
  CHECK(x && x->rid.kind == DN_CT_ZONED && !x->rrule && !strcmp(x->uid, m->uid));
  if (x) { dn_item_set(&x->summary, "Weekly (changed)"); x->start = zt(ber, 2026, 11, 23, 15, 0); x->end = zt(ber, 2026, 11, 23, 16, 0); }
  CHECK(dn_cal_change_occurrence(&set, c, m, zt(ber, 2026, 11, 23, 10, 0), NOW) == x);
  CHECK_INT(dn_cal_split(&set, c, m, zt(ber, 2026, 12, 7, 10, 0), NOW, &rest), DN_OK);
  CHECK(rest && rest->rrule && rest->rrule->count == 3 && strcmp(rest->uid, m->uid));
  CHECK(m->rrule && m->rrule->has_until && !m->rrule->count);
  CHECK_INT(dn_cal_instances(&set, NULL, dn_time_make(2026, 11, 1, 0, 0, 0, 0), dn_time_make(2027, 2, 1, 0, 0, 0, 0), &l), DN_OK);
  /* 11-02, 11-09, (11-16 deleted), 11-23 changed, 11-30, then the rest: 12-07, 12-14, 12-21 */
  CHECK_INT(l.n, 7);
  if (l.n == 7) {
    CHECK(l.v[2].item == x && dn_zone_wall(ber, l.v[2].start).sec == 15 * 3600);
    CHECK(l.v[3].item == m && l.v[4].item == rest);
    CHECK(l.v[6].start == dn_zone_to_utc(ber, dn_wall_make(2026, 12, 21, 10, 0, 0)));
  }
  dn_insts_free(&l);
  /* export just December, then import into another calendar and again with a newer SEQUENCE */
  dn_buf_init(&out);
  CHECK_INT(dn_cal_export(&set, c, dn_time_make(2026, 12, 1, 0, 0, 0, 0), dn_time_make(2027, 1, 1, 0, 0, 0, 0), &out), DN_OK);
  CHECK(strstr(out.p, "SUMMARY:Weekly\r\n") && strstr(out.p, "COUNT=3"));
  CHECK(strstr(out.p, "UNTIL=") == NULL);     /* the first part ended in November */
  o = dn_cal_add(&set, DN_CAL_EVENTS, "Other");
  CHECK_INT(dn_cal_import(&set, o, out.p, out.n, NOW, &added, &updated), DN_OK);
  CHECK(added == 1 && updated == 0 && o->n == 1);
  CHECK_INT(dn_cal_import(&set, o, out.p, out.n, NOW, &added, &updated), DN_OK);
  CHECK(added == 0 && updated == 1 && o->n == 1);
  {
    char *older = dn_strdup(out.p), *p = strstr(older, "LAST-MODIFIED:");
    if (p) memcpy(p + 14, "2000", 4);       /* older: not taken */
    CHECK_INT(dn_cal_import(&set, o, older, strlen(older), NOW, &added, &updated), DN_OK);
    CHECK(added == 0 && updated == 0);
    dn_free(older);
  }
  dn_buf_clear(&out);
  /* a to-do in the file goes to the task list */
  dn_buf_adds(&out, "BEGIN:VCALENDAR\r\nBEGIN:VTODO\r\nUID:todo1\r\nSUMMARY:Pay\r\nEND:VTODO\r\nEND:VCALENDAR\r\n");
  CHECK_INT(dn_cal_import(&set, o, out.p, out.n, NOW, &added, &updated), DN_OK);
  CHECK(dn_cal_default(&set, DN_CAL_TASKS)->n == 1 && o->n == 1);
  /* moving and copying */
  {
    u32 nid;
    int before = c->n;
    CHECK_INT(dn_cal_copy(&set, c, rest->id, o, NOW, &nid), DN_OK);
    CHECK(o->n == 2 && strcmp(dn_cal_item(o, nid)->uid, rest->uid));
    CHECK_INT(dn_cal_move(&set, c, m->id, o, &nid), DN_OK);
    /* the series and its exception moved */
    CHECK_INT(c->n, before - 2);
    CHECK_INT(o->n, 4);
    CHECK_INT(dn_cal_delete(&set, o, nid), DN_OK);
    CHECK_INT(o->n, 2);
  }
  /* open a file as a calendar of its own, read-only */
  {
    static const char hol[] = "BEGIN:VCALENDAR\r\nX-WR-CALNAME:Holidays\r\nBEGIN:VEVENT\r\nUID:h1\r\nDTSTART;VALUE=DATE:20261225\r\nSUMMARY:Christmas\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    DnCal *f = dn_cal_open_file(&set, NULL, hol, sizeof hol - 1, 0);
    CHECK(f && f->readonly && f->n == 1 && !strcmp(f->name, "Holidays"));
    CHECK(dn_cal_default(&set, DN_CAL_EVENTS) != f);
  }
  dn_buf_free(&out);
  dn_cals_close(&set);
  dn_store_close(s);
  CHECK_INT(dn_store_open(pim_dir, &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  CHECK_INT(set.ncal, 6);
  dn_cals_close(&set);
  dn_store_close(s);
}

static void calendar_tests(void)
{
  RUN(cal_store);
  RUN(cal_instances);
  RUN(cal_views);
  RUN(cal_layout);
  RUN(cal_freebusy_reminders_search);
  RUN(cal_occurrences_and_files);
}
