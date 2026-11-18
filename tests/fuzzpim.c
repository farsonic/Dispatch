/*
 * fuzzpim.c - a mutation fuzzer for what reads calendars and cards strangers send: iCalendar
 * (content lines, items, VTIMEZONE, recurrence and its expansion, the views' layouts, reminders,
 * free/busy), vCard 2.1/3.0/4.0, and invitations in mail (iTIP). Built with ASan/UBSan; a work
 * bound fails it too: no input may take more than 2 seconds of CPU.
 *
 *   dispatch_fuzzpim [iterations] [seed]      (tools/test.sh runs 1000)
 *   dispatch_fuzzpim -r file                  run one input
 *
 * Each input is written to $TMP/dispatch_fuzzpim_last.ics first; one over the time bound is kept
 * as $TMP/dispatch_fuzzpim_crash.ics, the slowest so far as dispatch_fuzzpim_slowest.ics. SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../core/dn.h"
#include "../core/datetime.h"
#include "../core/recur.h"
#include "../core/ical.h"
#include "../core/calendar.h"
#include "../core/itip.h"
#include "../core/vcard.h"

static const char *const seeds[] = {
  "BEGIN:VCALENDAR\r\nMETHOD:REQUEST\r\nBEGIN:VTIMEZONE\r\nTZID:W. Europe Standard Time\r\nBEGIN:STANDARD\r\nDTSTART:16010101T030000\r\n"
  "TZOFFSETFROM:+0200\r\nTZOFFSETTO:+0100\r\nRRULE:FREQ=YEARLY;INTERVAL=1;BYDAY=-1SU;BYMONTH=10\r\nEND:STANDARD\r\nBEGIN:DAYLIGHT\r\n"
  "DTSTART:16010101T020000\r\nTZOFFSETFROM:+0100\r\nTZOFFSETTO:+0200\r\nRRULE:FREQ=YEARLY;INTERVAL=1;BYDAY=-1SU;BYMONTH=3\r\nEND:DAYLIGHT\r\n"
  "END:VTIMEZONE\r\nBEGIN:VEVENT\r\nORGANIZER;CN=Ada:mailto:ada@example.org\r\nATTENDEE;ROLE=REQ-PARTICIPANT;PARTSTAT=NEEDS-ACTION;RSVP=TRUE;CN=\"B, b\":\r\n"
  " mailto:bob@example.com\r\nUID:u1@example.org\r\nSUMMARY:Budget\r\nDTSTART;TZID=W. Europe Standard Time:20261124T100000\r\n"
  "DTEND;TZID=W. Europe Standard Time:20261124T113000\r\nRRULE:FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1;COUNT=13\r\n"
  "EXDATE;TZID=W. Europe Standard Time:20261231T100000\r\nX-MICROSOFT-CDO-BUSYSTATUS:TENTATIVE\r\nBEGIN:VALARM\r\nTRIGGER:-PT15M\r\n"
  "ACTION:DISPLAY\r\nEND:VALARM\r\nEND:VEVENT\r\nBEGIN:VEVENT\r\nUID:u1@example.org\r\nRECURRENCE-ID;TZID=W. Europe Standard Time:20261231T100000\r\n"
  "DTSTART:20270102T090000Z\r\nDTEND:20270102T100000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n",
  "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:a1\nDTSTART;VALUE=DATE:20261224\nDTEND;VALUE=DATE:20261226\nCATEGORIES:A\\,b,C\nRRULE:FREQ=YEARLY;BYWEEKNO=1,-1;BYDAY=MO\n"
  "END:VEVENT\nBEGIN:VEVENT\nUID:a2\nDTSTART:20261120T070000\nDURATION:P1DT2H\nRDATE;VALUE=PERIOD:20261121T070000/PT1H,20261122\nRRULE:FREQ=HOURLY;INTERVAL=5;BYHOUR=7,12;COUNT=9\nEND:VEVENT\n"
  "BEGIN:VTODO\nUID:t1\nDUE;VALUE=DATE:20261120\nRRULE:FREQ=DAILY;BYMONTHDAY=-1,1;UNTIL=20270101\nX-DISPATCH-MESSAGE:mid:<a@b>\nBEGIN:VALARM\nTRIGGER;RELATED=END:-P1D\nEND:VALARM\nEND:VTODO\n"
  "BEGIN:VJOURNAL\nUID:j1\nDTSTART:20261118T120000Z\nX-DISPATCH-DURATION:PT25M\nEND:VJOURNAL\n"
  "BEGIN:VFREEBUSY\nFREEBUSY;FBTYPE=BUSY:20261118T090000Z/20261118T100000Z,20261118T130000Z/PT30M\nEND:VFREEBUSY\nEND:VCALENDAR\n",
  "BEGIN:VCALENDAR\nBEGIN:VTIMEZONE\nTZID:X\nBEGIN:DAYLIGHT\nDTSTART:20070311T020000\nTZOFFSETFROM:-0500\nTZOFFSETTO:-0400\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\n"
  "END:DAYLIGHT\nBEGIN:STANDARD\nDTSTART:20071104T020000\nTZOFFSETFROM:-0400\nTZOFFSETTO:-0500\nRDATE:20081102T020000,20091101T020000\nEND:STANDARD\nEND:VTIMEZONE\n"
  "BEGIN:VEVENT\nUID:z\nDTSTART;TZID=X:20261101T013000\nRRULE:FREQ=WEEKLY;BYDAY=SU;WKST=SU;INTERVAL=2;BYSECOND=0,30\nEND:VEVENT\nEND:VCALENDAR\n",
  "BEGIN:VCARD\r\nVERSION:2.1\r\nN;ENCODING=QUOTED-PRINTABLE;CHARSET=ISO-8859-1:M=FCller;J=FCrgen\r\nTEL;WORK;VOICE:+49 30 1\r\n"
  "ADR;WORK;ENCODING=QUOTED-PRINTABLE:;;Stra=DFe=\r\n 1;Berlin;;10115;DE\r\nPHOTO;JPEG;ENCODING=BASE64:\r\n /9j/4AAQSkZJRgABAQAAAQABAAD/2wBD\r\n\r\nEND:VCARD\r\n"
  "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ada\r\nitem1.EMAIL;type=INTERNET;type=pref:ada@example.org\r\nBDAY:--1210\r\nX-ADDRESSBOOKSERVER-KIND:group\r\n"
  "X-ADDRESSBOOKSERVER-MEMBER:urn:uuid:x\r\nEND:VCARD\r\nBEGIN:VCARD\r\nVERSION:4.0\r\nKIND:group\r\nFN:E\r\nMEMBER:mailto:c@example.net\r\n"
  "PHOTO:data:image/png;base64,iVBORw0KGgo=\r\nTEL;VALUE=uri;TYPE=\"voice,cell\":tel:+1-555\r\nEND:VCARD\r\n"
};
static const char *const tokens[] = {
  "\r\n", "\n", "\r\n ", "\r\n\t", ":", ";", ",", "=", "\"", "\\", "\\n", "^", "^'", "BEGIN:VEVENT\r\n", "END:VEVENT\r\n",
  "BEGIN:VCALENDAR\r\n", "END:VCALENDAR\r\n", "BEGIN:VALARM\r\n", "BEGIN:VTIMEZONE\r\n", "BEGIN:VCARD\r\n", "END:VCARD\r\n",
  "RRULE:FREQ=", "SECONDLY", "MINUTELY", "YEARLY", ";BYDAY=", "-1SU", "53MO", ";BYSETPOS=", "-366", ";BYMONTHDAY=-31",
  ";BYYEARDAY=366", ";BYWEEKNO=-53", ";COUNT=", ";UNTIL=", "99991231T235959Z", "19000101", ";INTERVAL=", "100000",
  "DTSTART:", ";TZID=", "Europe/Berlin", "/mozilla.org/x/America/New_York", ";VALUE=DATE", "T250000", "20260230",
  "DURATION:", "-P", "PT", "P99999W", "TZOFFSETTO:", "+2400", "-0000", "TRIGGER:", "EXDATE:", "RDATE;VALUE=PERIOD:", "/P1D",
  "ENCODING=QUOTED-PRINTABLE", "=\r\n", "=ZZ", "CHARSET=koi8-r", "ENCODING=b", "data:", ";base64,", "\0", "\377", "\303",
  "item1.", "MEMBER:", "mailto:", "urn:uuid:", "PARTSTAT=", "METHOD:CANCEL\r\n", "RECURRENCE-ID:", "SEQUENCE:99999999999"
};

static size_t mutate(const char *in, size_t n, char *out, size_t cap)
{
  size_t len = n < cap ? n : cap, k;
  int ops = 1 + (int)(dn_random() % 8), i;
  memcpy(out, in, len);
  for (i = 0; i < ops; i++) {
    u32 r = dn_random();
    size_t at = len ? dn_random() % (u32)(len + 1) : 0;
    switch (r % 6) {
    case 0: if (len) out[dn_random() % (u32)len] ^= (char)(1 << (dn_random() % 8)); break;
    case 1: if (len) out[dn_random() % (u32)len] = (char)dn_random(); break;
    case 2: {
      const char *t = tokens[dn_random() % (sizeof tokens / sizeof tokens[0])];
      size_t tl = strlen(t);
      if (!tl) tl = 1;
      if (len + tl < cap) { memmove(out + at + tl, out + at, len - at); memcpy(out + at, t, tl); len += tl; }
      break;
    }
    case 3: {
      size_t cut = dn_random() % 64;
      if (at + cut > len) cut = len - at;
      memmove(out + at, out + at + cut, len - at - cut);
      len -= cut;
      break;
    }
    case 4: {
      size_t from = len ? dn_random() % (u32)len : 0, pl = dn_random() % 200, rep = 1 + dn_random() % 50;
      if (from + pl > len) pl = len - from;
      for (k = 0; k < rep && len + pl < cap && pl; k++) {
        memmove(out + at + pl, out + at, len - at);
        memcpy(out + at, out + from, pl);
        len += pl;
      }
      break;
    }
    default: if (len) len = dn_random() % (u32)len + 1; break;
    }
  }
  return len;
}

static void exercise(const char *d, size_t n)
{
  DnIcal c;
  DnBuf b;
  DnContact **v;
  int nv, i;
  dn_buf_init(&b);
  if (dn_ical_read(d, n, &c) == DN_OK) {
    DnCalSet set;
    DnCal cal, *cp = &cal;
    DnInstList l;
    dn_ical_write(c.item, c.n, c.method, c.name, &b);
    memset(&set, 0, sizeof set);
    memset(&cal, 0, sizeof cal);
    cal.kind = DN_CAL_EVENTS;
    cal.visible = 1;
    cal.item = c.item;
    cal.n = c.n;
    set.cal = &cp;
    set.ncal = 1;
    set.view = dn_zone_find("Europe/Berlin");
    if (dn_cal_instances(&set, NULL, dn_time_make(2026, 1, 1, 0, 0, 0, 0), dn_time_make(2028, 1, 1, 0, 0, 0, 0), &l) == DN_OK) {
      long days[42];
      DnLayout lay;
      int nd = dn_view_days(DN_VIEW_MONTH, dn_days_from_civil(2026, 11, 18), 1, 0, days);
      if (dn_layout_days(&l, days, 7, set.view, &lay) == DN_OK) dn_layout_free(&lay);
      if (dn_layout_month(&l, days, nd / 7, 3, &lay) == DN_OK) dn_layout_free(&lay);
      dn_insts_free(&l);
    }
    {
      DnReminderList rl;
      DnBusyList fb;
      DnHit *h;
      int nh;
      DnBuf e;
      if (dn_cal_reminders(&set, dn_time_make(2026, 1, 1, 0, 0, 0, 0), dn_time_make(2027, 1, 1, 0, 0, 0, 0), &rl) == DN_OK) dn_reminders_free(&rl);
      if (dn_cal_freebusy(&set, dn_time_make(2026, 1, 1, 0, 0, 0, 0), dn_time_make(2027, 1, 1, 0, 0, 0, 0), NULL, 0, &fb) == DN_OK) dn_busy_free(&fb);
      if (dn_cal_search(&set, 0xF, "budget a", &h, &nh) == DN_OK) dn_free(h);
      dn_buf_init(&e);
      dn_cal_export(&set, &cal, dn_time_make(2026, 11, 1, 0, 0, 0, 0), dn_time_make(2026, 12, 1, 0, 0, 0, 0), &e);
      dn_buf_free(&e);
    }
    for (i = 0; i < c.n; i++) {
      DnCalTime occ;
      dn_item_next(c.item[i], set.view, dn_time_make(2026, 6, 1, 0, 0, 0, 0), &occ);
    }
    dn_ical_free(&c);
  }
  /* the same as an invitation in mail */
  {
    DnBuf m;
    DnInvite inv;
    const char *me = "bob@example.com";
    dn_buf_init(&m);
    dn_buf_adds(&m, "Subject: x\r\nContent-Type: text/calendar; method=REQUEST\r\n\r\n");
    dn_buf_add(&m, d, n);
    if (!m.oom && dn_invite_read(m.p, m.n, &me, 1, &inv) == DN_OK) {
      DnBuf r;
      dn_buf_init(&r);
      dn_itip_reply(inv.ev, me, "Bob", DN_PS_ACCEPTED, "x", NULL, NULL, 1, &r);
      dn_buf_free(&r);
      dn_invite_free(&inv);
    }
    dn_buf_free(&m);
  }
  if (dn_vcard_read(d, n, &v, &nv) == DN_OK) {
    for (i = 0; i < nv; i++) {
      dn_buf_clear(&b);
      dn_vcard_write(v[i], 3, &b);
      dn_vcard_write(v[i], 4, &b);
      dn_contact_free(v[i]);
    }
    dn_free(v);
  }
  {
    /* bits of it as a rule, a time, a duration, a zone name */
    char s[200];
    size_t k = n < sizeof s - 1 ? n : sizeof s - 1;
    DnRRule r;
    DnWall w;
    long dur;
    memcpy(s, d, k);
    s[k] = 0;
    if (dn_rrule_parse(s, &r) == DN_OK) {
      DnRecur it;
      int j = 0;
      dn_recur_init(&it, &r, dn_wall_make(2026, 11, 18, 9, 30, 0), dn_zone_find("America/New_York"));
      dn_recur_skip(&it, dn_wall_make(2027, 1, 1, 0, 0, 0));
      while (j++ < 200 && dn_recur_next(&it, &w) == DN_OK) ;
      dn_recur_free(&it);
      dn_buf_clear(&b);
      dn_rrule_format(&r, &b);
    }
    dn_wall_parse(s, &w, NULL);
    dn_ic_duration(s, &dur);
    dn_zone_find(s);
  }
  dn_buf_free(&b);
}

static void keep(const char *name, const char *d, size_t n, int say)
{
  char path[600];
  const char *t = getenv("TMP");
  FILE *fp;
  snprintf(path, sizeof path, "%s/%s", t && *t ? t : "/tmp", name);
  if ((fp = fopen(path, "wb"))) { fwrite(d, 1, n, fp); fclose(fp); if (say) printf("fuzzpim: the input is in %s\n", path); }
}

int main(int argc, char **argv)
{
  long iters = argc > 1 ? atol(argv[1]) : 3000, i;
  u32 seed = argc > 2 ? (u32)atol(argv[2]) : (u32)time(NULL);
  static char buf[65536];
  double worst = 0;
  clock_t start = clock();
  if (argc > 2 && !strcmp(argv[1], "-r")) {
    FILE *fp = fopen(argv[2], "rb");
    size_t n;
    if (!fp) { printf("fuzzpim: can't read %s\n", argv[2]); return 2; }
    n = fread(buf, 1, sizeof buf, fp);
    fclose(fp);
    exercise(buf, n);
    printf("fuzzpim: %s read without trouble\n", argv[2]);
    return 0;
  }
  dn_random_seed(seed);
  for (i = 0; i < (long)(sizeof seeds / sizeof seeds[0]); i++) exercise(seeds[i], strlen(seeds[i]));
  for (i = 0; i < iters; i++) {
    const char *s = seeds[dn_random() % (sizeof seeds / sizeof seeds[0])];
    size_t n = mutate(s, strlen(s), buf, sizeof buf);
    clock_t t0;
    double dt;
    keep("dispatch_fuzzpim_last.ics", buf, n, 0);
    t0 = clock();
    exercise(buf, n);
    dt = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (dt > worst) { worst = dt; keep("dispatch_fuzzpim_slowest.ics", buf, n, 0); }
    if (dt > 2.0) { printf("fuzzpim: an input took %.1f s (the bound is 2 s)\n", dt); keep("dispatch_fuzzpim_crash.ics", buf, n, 1); return 1; }
    if ((double)(clock() - start) / CLOCKS_PER_SEC > 600) break;
  }
  dn_zones_release();
  printf("fuzzpim: %ld inputs (seed %u), slowest %.3f s, nothing found\n", i, seed, worst);
  return 0;
}
