/* test_recur.c - walls, the built-in time zones (against zoneinfo's answers) and recurrence
 * rules (against python-dateutil's). SPDX-License-Identifier: GPL-2.0-only */
#include "tz_cases.h"
#include "recur_cases.h"

TEST(recur_walls)
{
  DnWall w, v;
  int f;
  char b[24];
  CHECK_INT(dn_wall_parse("20261118T093000Z", &w, &f), DN_OK);
  CHECK_INT(f, DN_WP_UTC);
  dn_wall_format(w, f, b);
  CHECK_STR(b, "20261118T093000Z");
  CHECK_INT(dn_wall_parse("2026-11-18", &w, &f), DN_OK);
  CHECK_INT(f, DN_WP_DATE);
  dn_wall_format(w, f, b);
  CHECK_STR(b, "20261118");
  CHECK_INT(dn_wall_parse("2026-11-18T09:30", &w, &f), DN_OK);
  CHECK_INT(w.sec, 9 * 3600 + 30 * 60);
  CHECK_INT(dn_wall_parse("20260230", &w, &f), DN_EFORMAT);
  CHECK_INT(dn_wall_parse("20261118T250000", &w, &f), DN_EFORMAT);
  CHECK_INT(dn_wall_parse("2026111", &w, &f), DN_EFORMAT);
  CHECK_INT(dn_wall_parse("20261118T0930001", &w, &f), DN_EFORMAT);
  CHECK_INT(dn_wall_parse("19650615", &w, &f), DN_OK);
  CHECK(w.day < 0);
  dn_wall_format(w, DN_WP_DATE, b);
  CHECK_STR(b, "19650615");
  w = dn_wall_make(2026, 12, 31, 23, 0, 0);
  v = dn_wall_add(w, 7200);
  dn_wall_format(v, 0, b);
  CHECK_STR(b, "20270101T010000");
  CHECK_INT(dn_wall_diff(v, w), 7200);
  v = dn_wall_add(w, -86400L * 365);
  dn_wall_format(v, 0, b);
  CHECK_STR(b, "20251231T230000");
  CHECK_INT(dn_wday(dn_days_from_civil(2026, 11, 18)), 3);
  CHECK_INT(dn_wday(dn_days_from_civil(1965, 6, 15)), 2);
}

TEST(recur_zones)
{
  const DnZone *z, *b;
  DnWall w;
  char buf[24];
  int i, bad = 0;
  CHECK(dn_zone_count() > 400);
  b = dn_zone_find("Europe/Berlin");
  CHECK(b && dn_zone_has_dst(b));
  CHECK(dn_zone_find("europe/berlin") == b);
  CHECK(dn_zone_find("W. Europe Standard Time") == b);
  CHECK(dn_zone_find("/mozilla.org/20050126_1/Europe/Berlin") == b);
  CHECK(dn_zone_find("\"Europe/Berlin\"") == b);
  CHECK(dn_zone_find("Asia/Calcutta") != NULL);
  CHECK_INT(dn_zone_find("Asia/Calcutta")->std, 330);
  CHECK(dn_zone_find("India Standard Time") != NULL);
  CHECK(dn_zone_find("Eastern Standard Time") == dn_zone_find("America/New_York"));
  CHECK(dn_zone_find("Z") == dn_zone_utc());
  CHECK(dn_zone_find("Mars/Olympus_Mons") == NULL);
  CHECK(dn_zone_find("") == NULL);
  CHECK(dn_zone_find(NULL) == NULL);
  for (i = 0; i < (int)(sizeof tz_cases / sizeof tz_cases[0]); i++) {
    z = dn_zone_find(tz_cases[i].zone);
    if (!z || dn_zone_offset(z, tz_cases[i].t) != tz_cases[i].off) {
      if (bad++ < 5) printf("   zone %s at %u: %d, zoneinfo %d\n", tz_cases[i].zone, tz_cases[i].t, z ? dn_zone_offset(z, tz_cases[i].t) : -9999, tz_cases[i].off);
    }
  }
  CHECK_INT(bad, 0);
  /* walls: the hour skipped and the hour shown twice (Berlin, 2027-03-28 and 2027-10-31) */
  CHECK_INT(dn_zone_to_utc(b, dn_wall_make(2027, 3, 28, 1, 59, 0)), dn_time_make(2027, 3, 28, 0, 59, 0, 0));
  CHECK_INT(dn_zone_to_utc(b, dn_wall_make(2027, 3, 28, 2, 30, 0)), dn_time_make(2027, 3, 28, 1, 30, 0, 0));
  CHECK_INT(dn_zone_to_utc(b, dn_wall_make(2027, 3, 28, 3, 0, 0)), dn_time_make(2027, 3, 28, 1, 0, 0, 0));
  CHECK_INT(dn_zone_to_utc(b, dn_wall_make(2027, 10, 31, 2, 30, 0)), dn_time_make(2027, 10, 31, 0, 30, 0, 0));
  CHECK_INT(dn_zone_to_utc(b, dn_wall_make(2027, 10, 31, 3, 0, 0)), dn_time_make(2027, 10, 31, 2, 0, 0, 0));
  w = dn_zone_wall(b, dn_time_make(2027, 10, 31, 1, 30, 0, 0));
  dn_wall_format(w, 0, buf);
  CHECK_STR(buf, "20271031T023000");
  /* southern hemisphere: Sydney is on daylight time in January */
  z = dn_zone_find("Australia/Sydney");
  CHECK_INT(dn_zone_offset(z, dn_time_make(2027, 1, 15, 0, 0, 0, 0)), 660);
  CHECK_INT(dn_zone_offset(z, dn_time_make(2027, 7, 15, 0, 0, 0, 0)), 600);
  CHECK_INT(dn_zone_to_utc(z, dn_wall_make(2027, 1, 15, 11, 0, 0)), dn_time_make(2027, 1, 15, 0, 0, 0, 0));
  /* before 1970 is outside DnTime */
  CHECK_INT(dn_zone_to_utc(b, dn_wall_make(1965, 1, 1, 0, 0, 0)), 0);
  {
    DnZone f;
    dn_zone_fixed(&f, "UTC+05:30", 330);
    CHECK_INT(dn_zone_offset(&f, 1000000), 330);
    CHECK(!dn_zone_has_dst(&f));
  }
}

TEST(recur_rules)
{
  DnRRule r;
  DnBuf b;
  dn_buf_init(&b);
  CHECK_INT(dn_rrule_parse("RRULE:FREQ=MONTHLY;BYDAY=-1FR,2mo;INTERVAL=2;COUNT=5", &r), DN_OK);
  CHECK_INT(r.freq, DN_FREQ_MONTHLY);
  CHECK_INT(r.interval, 2);
  CHECK_INT(r.count, 5);
  CHECK_INT(r.nbyday, 2);
  CHECK_INT(r.byday[0].nth, -1);
  CHECK_INT(r.byday[0].wday, 5);
  CHECK_INT(r.byday[1].nth, 2);
  dn_rrule_format(&r, &b);
  CHECK_STR(dn_buf_str(&b), "FREQ=MONTHLY;COUNT=5;INTERVAL=2;BYDAY=-1FR,2MO");
  dn_buf_clear(&b);
  CHECK_INT(dn_rrule_parse("FREQ=YEARLY;UNTIL=20301231T235959Z;BYMONTH=3,10;BYMONTHDAY=-1,1;BYYEARDAY=100;BYWEEKNO=-1;BYSETPOS=-1;BYHOUR=9;BYMINUTE=5;BYSECOND=7;WKST=SU;X-NAME=1", &r), DN_OK);
  CHECK(r.has_until && r.until_utc && !r.until_date);
  dn_rrule_format(&r, &b);
  CHECK_STR(dn_buf_str(&b), "FREQ=YEARLY;UNTIL=20301231T235959Z;BYSECOND=7;BYMINUTE=5;BYHOUR=9;BYMONTHDAY=1,-1;BYYEARDAY=100;BYWEEKNO=-1;BYMONTH=3,10;BYSETPOS=-1;WKST=SU");
  CHECK_INT(dn_rrule_parse("INTERVAL=2", &r), DN_EFORMAT);
  CHECK_INT(dn_rrule_parse("FREQ=FORTNIGHTLY", &r), DN_EFORMAT);
  CHECK_INT(dn_rrule_parse("FREQ=DAILY;BYMONTH=13", &r), DN_EFORMAT);
  CHECK_INT(dn_rrule_parse("FREQ=DAILY;BYMONTHDAY=0", &r), DN_EFORMAT);
  CHECK_INT(dn_rrule_parse("FREQ=DAILY;INTERVAL=0", &r), DN_EFORMAT);
  CHECK_INT(dn_rrule_parse("FREQ=DAILY;BYDAY=XX", &r), DN_EFORMAT);
  CHECK_INT(dn_rrule_parse("FREQ=DAILY;UNTIL=soon", &r), DN_EFORMAT);
  CHECK_INT(dn_rrule_parse("FREQ=DAILY;;", &r), DN_OK);
  dn_buf_free(&b);
}

/* each of dateutil's answers */
TEST(recur_dateutil)
{
  int i, bad = 0;
  for (i = 0; i < (int)(sizeof recur_cases / sizeof recur_cases[0]); i++) {
    DnRRule r;
    DnRecur it;
    DnWall start, w;
    DnBuf got;
    int n = 0;
    dn_buf_init(&got);
    if (dn_wall_parse(recur_cases[i].start, &start, NULL) || dn_rrule_parse(recur_cases[i].rule, &r)) { bad++; continue; }
    dn_recur_init(&it, &r, start, NULL);
    while (n < 40 && dn_recur_next(&it, &w) == DN_OK) {
      char b[24];
      dn_wall_format(w, 0, b);
      if (n++) dn_buf_addc(&got, ' ');
      dn_buf_adds(&got, b);
    }
    dn_recur_free(&it);
    if (strcmp(dn_buf_str(&got), recur_cases[i].want)) {
      bad++;
      printf("   %s %s\n", recur_cases[i].start, recur_cases[i].rule);
      t_show("got ", dn_buf_str(&got));
      t_show("want", recur_cases[i].want);
    }
    dn_buf_free(&got);
  }
  CHECK_INT(bad, 0);
}

TEST(recur_skip_and_bounds)
{
  DnRRule r;
  DnRecur it;
  DnWall w;
  char b[24];
  int n;
  /* a daily rule from 1990, looked at in 2026: jumped to, not stepped through */
  dn_rrule_parse("FREQ=DAILY;INTERVAL=3", &r);
  dn_recur_init(&it, &r, dn_wall_make(1990, 1, 1, 8, 0, 0), NULL);
  dn_recur_skip(&it, dn_wall_make(2026, 11, 18, 9, 0, 0));
  CHECK_INT(dn_recur_next(&it, &w), DN_OK);
  dn_wall_format(w, 0, b);
  /* 1990-01-01 + 3k days: 2026-11-18 is day 13470 after it, so 13473 = 2026-11-21 */
  CHECK_STR(b, "20261121T080000");
  CHECK(it.budget > 199000L);
  dn_recur_free(&it);
  /* the same with a COUNT steps and finds it ended */
  dn_rrule_parse("FREQ=WEEKLY;COUNT=3", &r);
  dn_recur_init(&it, &r, dn_wall_make(2026, 1, 1, 8, 0, 0), NULL);
  dn_recur_skip(&it, dn_wall_make(2026, 1, 9, 0, 0, 0));
  n = 0;
  while (dn_recur_next(&it, &w) == DN_OK) n++;
  CHECK_INT(n, 1);   /* Jan 1, 8, 15: only the 15th is after the 9th */
  dn_recur_free(&it);
  /* monthly and yearly jumps */
  dn_rrule_parse("FREQ=MONTHLY;BYDAY=-1FR", &r);
  dn_recur_init(&it, &r, dn_wall_make(2001, 1, 26, 12, 0, 0), NULL);
  dn_recur_skip(&it, dn_wall_make(2026, 11, 1, 0, 0, 0));
  dn_recur_next(&it, &w);
  dn_wall_format(w, 0, b);
  CHECK_STR(b, "20261127T120000");
  dn_recur_free(&it);
  dn_rrule_parse("FREQ=YEARLY", &r);
  dn_recur_init(&it, &r, dn_wall_make(1965, 6, 15, 0, 0, 0), NULL);
  dn_recur_skip(&it, dn_wall_make(2026, 7, 1, 0, 0, 0));
  dn_recur_next(&it, &w);
  dn_wall_format(w, DN_WP_DATE, b);
  CHECK_STR(b, "20270615");
  dn_recur_free(&it);
  /* never: February 30th; stops at 2200 */
  dn_rrule_parse("FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=30", &r);
  dn_recur_init(&it, &r, dn_wall_make(2026, 1, 1, 0, 0, 0), NULL);
  CHECK_INT(dn_recur_next(&it, &w), DN_ENOTFOUND);
  dn_recur_free(&it);
  /* never, by the second: stops on its budget */
  dn_rrule_parse("FREQ=SECONDLY;BYMONTH=2;BYMONTHDAY=30", &r);
  dn_recur_init(&it, &r, dn_wall_make(2026, 1, 1, 0, 0, 0), NULL);
  CHECK_INT(dn_recur_next(&it, &w), DN_ENOTFOUND);
  dn_recur_free(&it);
  /* a huge set (every second of every hour of each day) is refused, not built */
  dn_rrule_parse("FREQ=DAILY;BYHOUR=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23;BYMINUTE=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59;BYSECOND=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19", &r);
  dn_recur_init(&it, &r, dn_wall_make(2026, 1, 1, 0, 0, 0), NULL);
  CHECK_INT(dn_recur_next(&it, &w), DN_ENOTFOUND);
  CHECK_INT(it.err, DN_ELIMIT);
  dn_recur_free(&it);
  /* a UTC UNTIL beside a time in Berlin: 09:00 CET is 08:00 UTC, so the last is the 3rd */
  dn_rrule_parse("FREQ=DAILY;UNTIL=20260103T080000Z", &r);
  dn_recur_init(&it, &r, dn_wall_make(2026, 1, 1, 9, 0, 0), dn_zone_find("Europe/Berlin"));
  n = 0;
  while (dn_recur_next(&it, &w) == DN_OK) n++;
  CHECK_INT(n, 3);
  dn_recur_free(&it);
  /* an UNTIL date takes in all of that day */
  dn_rrule_parse("FREQ=DAILY;UNTIL=20260103", &r);
  dn_recur_init(&it, &r, dn_wall_make(2026, 1, 1, 9, 0, 0), NULL);
  n = 0;
  while (dn_recur_next(&it, &w) == DN_OK) n++;
  CHECK_INT(n, 3);
  dn_recur_free(&it);
}

static void recur_tests(void)
{
  RUN(recur_walls);
  RUN(recur_zones);
  RUN(recur_rules);
  RUN(recur_dateutil);
  RUN(recur_skip_and_bounds);
}
