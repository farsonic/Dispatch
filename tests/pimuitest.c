/*
 * pimuitest.c - native tests of what the Calendar, People and Tasks windows do, through amiga/pim.h
 * on the real core (amiga/pim_core.c), and of the calendar view's geometry (amiga/calview.c):
 * appointments and meetings made, changed, repeated, moved, copied, deleted (the series or one
 * occurrence), invitations sent and answered (REQUEST, REPLY, COUNTER, CANCEL through the
 * Outbox), Find a Time, calendars added, hidden, opened and subscribed, searched, exported;
 * contacts and groups edited, favourites, vCards, Merge Duplicates; tasks edited, Follow Up,
 * completed, reported; reminders of events, tasks and messages, snoozed and dismissed.
 *   cc ... core/(all) amiga/pim_core.c amiga/calview.c amiga/lang.c amiga/cs_lang.c tests/pimuitest.c
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../amiga/pim.h"
#include "../amiga/calview.h"
#include "../amiga/lang.h"
#include "../core/itip.h"
#include "../core/header.h"
#include "../core/transfer.h"
#include "../core/datetime.h"
#include "../core/tasks.h"

static int t_run, t_fail;
static const char *t_name = "";
#define CHECK(c) do { t_run++; if (!(c)) { t_fail++; printf("FAIL %s (%s:%d): %s\n", t_name, __FILE__, __LINE__, #c); } } while (0)
#define CHECK_INT(g, w) do { long g_ = (long)(g), w_ = (long)(w); t_run++; if (g_ != w_) { t_fail++; printf("FAIL %s (%s:%d): %s = %ld, want %ld\n", t_name, __FILE__, __LINE__, #g, g_, w_); } } while (0)
#define CHECK_STR(g, w) do { const char *g_ = (g), *w_ = (w); t_run++; if (!g_ || strcmp(g_, w_)) { t_fail++; printf("FAIL %s (%s:%d): %s = \"%s\", want \"%s\"\n", t_name, __FILE__, __LINE__, #g, g_ ? g_ : "(null)", w_); } } while (0)
#define RUN(f) do { t_name = #f; f(); } while (0)

/* what main.c gives pim_core.c: the clock (2026-11-18 09:00 UTC, a Wednesday), the zone (UTC+1), Monday */
static DnTime now_ = 1794992400u;
DnTime dp_now(void) { return now_; }
int dp_tzoff(void) { return 60; }
int dp_week_start(void) { return 1; }
const char *const dp_month_names[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September",
                                         "October", "November", "December" };

static char tmpdir[512];
static DnStore *fresh(const char *name)
{
  static char d[700];
  char cmd[2000];
  DnStore *s = NULL;
  DnAccount *a;
  snprintf(d, sizeof d, "%s/%s", tmpdir, name);
  snprintf(cmd, sizeof cmd, "mkdir -p '%s' && cd '%s' && rm -f store.txt store.new store.old f*.mbx f*.idx f*.new "
           "cal*.ics cal*.new cal*.old ab*.vcf ab*.new ab*.old people.txt people.new people.old freebusy.ics freebusy.new freebusy.old", d, d);
  if (system(cmd) != 0) printf("could not make %s\n", d);
  pim_close();
  if (dn_store_open(d, &s)) return NULL;
  a = dn_account_add(s, DN_ACC_IMAP, "Work", "bob@example.com");
  if (a) dn_compose_set(&a->fullname, "Bob Smith");
  return s;
}
static DnTime at(int y, int mo, int d, int h, int mi) { return dn_time_make(y, mo, d, h, mi, 0, 60); }
static long day_of(int y, int mo, int d) { return dn_days_from_civil(y, mo, d); }
static DnFolder *outbox(DnStore *s) { return dn_folder_of_kind(s, s->acc[s->nacc - 1]->id, FK_OUTBOX); }
/* the last message in the Outbox, its bytes */
static char *last_out(DnStore *s, size_t *n)
{
  DnFolder *f = outbox(s);
  DnBuf b;
  if (!f || dn_folder_load(s, f) || !f->nmsg) return NULL;
  dn_buf_init(&b);
  if (dn_msg_read(s, f, f->msg[f->nmsg - 1].id, &b)) { dn_buf_free(&b); return NULL; }
  *n = b.n;
  return dn_buf_take(&b);
}
static int count_out(DnStore *s) { DnFolder *f = outbox(s); int i, k = 0; if (!f || dn_folder_load(s, f)) return -1; for (i = 0; i < f->nmsg; i++) if (!(f->msg[i].flags & MF_GONE)) k++; return k; }

/* ---------------------------------------------------------------- appointments */
static void appointments(void)
{
  DnStore *s = fresh("pui_appt");
  PimEventForm f, g;
  PimEvent ev[40];
  u32 id, id2;
  int n;
  CHECK(s != NULL);
  if (!s) return;
  pim_event_form(&f, at(2026, 11, 20, 14, 0), 0);
  CHECK_INT(f.end - f.start, 3600);
  CHECK_INT(f.reminder, 15);
  strcpy(f.title, "Dentist"); strcpy(f.location, "Main Street 1"); strcpy(f.categories, "Red category, Personal");
  strcpy(f.notes, "Bring the card."); f.isprivate = 1; f.importance = DN_IMP_HIGH; f.busy = PIM_BUSY_OOF;
  CHECK_INT(pim_event_save(s, &f, &id), DN_OK);
  CHECK(id != 0);
  CHECK_INT(pim_event_get(s, id, 0, 0, &g), DN_OK);
  CHECK_STR(g.title, "Dentist");
  CHECK_STR(g.location, "Main Street 1");
  CHECK_STR(g.categories, "Red category, Personal");
  CHECK_STR(g.notes, "Bring the card.");
  CHECK_INT(g.start, at(2026, 11, 20, 14, 0));
  CHECK_INT(g.end, at(2026, 11, 20, 15, 0));
  CHECK(g.isprivate && g.importance == DN_IMP_HIGH && g.busy == PIM_BUSY_OOF && g.reminder == 15 && g.organizer && !g.readonly);
  CHECK_INT(g.recur.kind, PIM_RECUR_NONE);
  /* in the week's events, and laid out */
  n = pim_events(s, at(2026, 11, 16, 0, 0), at(2026, 11, 23, 0, 0), ev, 40);
  CHECK_INT(n, 1);
  CHECK(n == 1 && ev[0].id == id && ev[0].isprivate && ev[0].reminder && ev[0].busy == PIM_BUSY_OOF && !ev[0].meeting);
  {
    long days[42];
    int nd = dn_view_days(DN_VIEW_WORKWEEK, day_of(2026, 11, 18), 1, 0x3E, days);
    DnLayout l;
    CvGeom geo;
    CvRect area = { 0, 0, 499, 299 };
    int col, minute, hit;
    CHECK_INT(nd, 5);
    CHECK_INT(pim_layout_days(days, nd, &l), DN_OK);
    CHECK_INT(l.nbox, 1);
    cv_days(&geo, &l, n, days, nd, DN_VIEW_WORKWEEK, area, 10, 40, 8);
    CHECK_INT(geo.nbox, 1);
    CHECK_INT(geo.box[0].col, 4);                         /* Friday */
    CHECK_INT(geo.hourh, 24);
    CHECK_INT(geo.box[0].r.y0, geo.hours.y0 + 6 * 24);    /* 14:00, six hours below 8:00 */
    CHECK_INT(geo.box[0].r.y1 - geo.box[0].r.y0 + 1, 24);
    hit = cv_hit(&geo, (geo.box[0].r.x0 + geo.box[0].r.x1) / 2, geo.box[0].r.y0 + 3, &col, &minute);
    CHECK_INT(hit, 0);
    CHECK_INT(col, 4);
    CHECK_INT(minute, 14 * 60);
    hit = cv_hit(&geo, geo.cell[1].x0 + 5, geo.hours.y0 + 24 + 13, &col, &minute);   /* Tuesday 9:30 */
    CHECK_INT(hit, -1);
    CHECK_INT(col, 1);
    CHECK_INT(minute, 9 * 60 + 30);
    CHECK_INT(cv_scroll_to(&geo, 20 * 60), 20 - geo.hours_shown + 1);
    CHECK_INT(cv_scroll_to(&geo, 9 * 60), 8);
    dn_layout_free(&l);
  }
  /* Move: to Monday 9:00, still an hour */
  CHECK_INT(pim_event_move(s, id, 0, at(2026, 11, 23, 9, 0)), DN_OK);
  CHECK_INT(pim_event_get(s, id, 0, 0, &g), DN_OK);
  CHECK_INT(g.start, at(2026, 11, 23, 9, 0));
  CHECK_INT(g.end, at(2026, 11, 23, 10, 0));
  /* in another zone: given in New York's time, kept there */
  pim_event_form(&f, pim_zone_time("America/New_York", day_of(2026, 11, 24), 9 * 60), 0);
  strcpy(f.title, "Call New York"); strcpy(f.zone, "America/New_York");
  CHECK_INT(pim_event_save(s, &f, &id2), DN_OK);
  CHECK_INT(pim_event_get(s, id2, 0, 0, &g), DN_OK);
  CHECK_STR(g.zone, "America/New_York");
  CHECK_INT(g.start, at(2026, 11, 24, 15, 0));
  {
    long d; int m;
    pim_zone_split(g.zone, g.start, &d, &m);
    CHECK(d == day_of(2026, 11, 24) && m == 9 * 60);
  }
  CHECK(pim_zone_count() > 300);
  CHECK(pim_zone_find("Europe/Berlin") >= 0 && !strcmp(pim_zone_name(pim_zone_find("Europe/Berlin")), "Europe/Berlin"));
  /* all day */
  pim_event_form(&f, at(2026, 11, 25, 12, 0), 1);
  strcpy(f.title, "Holiday");
  CHECK_INT(pim_event_save(s, &f, &id2), DN_OK);
  CHECK_INT(pim_event_get(s, id2, 0, 0, &g), DN_OK);
  CHECK(g.allday && g.start == at(2026, 11, 25, 0, 0) && g.end == at(2026, 11, 26, 0, 0) && g.busy == PIM_BUSY_FREE);
  /* copy (to the same calendar: a new UID) and the .ics */
  {
    DnBuf b;
    u32 nid;
    dn_buf_init(&b);
    CHECK_INT(pim_event_ics(s, id, &b), DN_OK);
    CHECK(strstr(dn_buf_str(&b), "SUMMARY:Dentist") && strstr(dn_buf_str(&b), "CLASS:PRIVATE"));
    dn_buf_free(&b);
    CHECK_INT(pim_event_copy(s, id, 0, &nid), DN_OK);
    CHECK(nid != id);
  }
  /* Search Calendar */
  n = pim_calendar_search(s, "dentist", ev, 40);
  CHECK_INT(n, 2);
  CHECK_INT(pim_event_remove(s, id, 0), DN_OK);
  CHECK_INT(pim_calendar_search(s, "dentist", ev, 40), 1);
  CHECK_INT(pim_event_get(s, id, 0, 0, &g), DN_ENOTFOUND);
  pim_close();
  dn_store_close(s);
}

/* ---------------------------------------------------------------- recurrence */
static void recurring(void)
{
  DnStore *s = fresh("pui_recur");
  PimEventForm f, g;
  PimEvent ev[60];
  u32 id, xid;
  int n, i;
  char txt[200];
  if (!s) { CHECK(0); return; }
  /* Mondays and Wednesdays at 10, five times */
  pim_event_form(&f, at(2026, 11, 23, 10, 0), 0);
  strcpy(f.title, "Stand-up");
  f.recur.kind = PIM_RECUR_WEEKLY; f.recur.weekdays = (1u << 1) | (1u << 3); f.recur.count = 5;
  CHECK_INT(pim_event_save(s, &f, &id), DN_OK);
  n = pim_events(s, at(2026, 11, 1, 0, 0), at(2027, 1, 1, 0, 0), ev, 60);
  CHECK_INT(n, 5);
  CHECK(n == 5 && ev[0].recurring && ev[1].start == at(2026, 11, 25, 10, 0) && ev[4].start == at(2026, 12, 7, 10, 0));
  CHECK_INT(pim_event_get(s, id, 0, 1, &g), DN_OK);
  CHECK_INT(g.recur.kind, PIM_RECUR_WEEKLY);
  CHECK_INT(g.recur.weekdays, (1u << 1) | (1u << 3));
  CHECK_INT(g.recur.count, 5);
  CHECK(g.recurring);
  pim_recur_text(&g.recur, g.start, txt, sizeof txt);
  CHECK_STR(txt, "Every week on Monday, Wednesday, 5 times");
  lang_set(LANG_DE);
  pim_recur_text(&g.recur, g.start, txt, sizeof txt);
  CHECK_STR(txt, "Jede Woche am Montag, Mittwoch, 5 Mal");
  lang_set(LANG_EN);
  /* one occurrence changed: an exception of its own, the series as it was */
  CHECK_INT(pim_event_get(s, id, ev[2].start, 0, &g), DN_OK);
  CHECK_INT(g.occ, at(2026, 11, 30, 10, 0));
  CHECK_INT(g.start, at(2026, 11, 30, 10, 0));
  strcpy(g.title, "Stand-up (moved)"); g.start = at(2026, 11, 30, 11, 0); g.end = at(2026, 11, 30, 11, 30);
  CHECK_INT(pim_event_save(s, &g, &xid), DN_OK);
  CHECK(xid != id);
  n = pim_events(s, at(2026, 11, 1, 0, 0), at(2027, 1, 1, 0, 0), ev, 60);
  CHECK_INT(n, 5);
  for (i = 0; i < n; i++) if (ev[i].id == xid) break;
  CHECK(i < n && !strcmp(ev[i].title, "Stand-up (moved)") && ev[i].start == at(2026, 11, 30, 11, 0));
  /* opening that occurrence again finds the exception */
  CHECK_INT(pim_event_get(s, xid, 0, 0, &g), DN_OK);
  CHECK_STR(g.title, "Stand-up (moved)");
  /* Delete Occurrence: the Wednesday after */
  CHECK_INT(pim_event_remove(s, id, at(2026, 11, 25, 10, 0)), DN_OK);
  CHECK_INT(pim_events(s, at(2026, 11, 1, 0, 0), at(2027, 1, 1, 0, 0), ev, 60), 4);
  /* the exception's occurrence too */
  CHECK_INT(pim_event_remove(s, xid, at(2026, 11, 30, 11, 0)), DN_OK);
  CHECK_INT(pim_events(s, at(2026, 11, 1, 0, 0), at(2027, 1, 1, 0, 0), ev, 60), 3);
  /* the series changed to every weekday until 4 December, then the whole series deleted */
  CHECK_INT(pim_event_get(s, id, 0, 1, &g), DN_OK);
  g.recur.kind = PIM_RECUR_WEEKDAYS; g.recur.count = 0; g.recur.until = day_of(2026, 12, 4);
  CHECK_INT(pim_event_save(s, &g, NULL), DN_OK);
  CHECK_INT(pim_events(s, at(2026, 11, 1, 0, 0), at(2027, 1, 1, 0, 0), ev, 60), 8);   /* 23.11-4.12 without 25 and 30.11 */
  CHECK_INT(pim_event_get(s, id, 0, 1, &g), DN_OK);
  CHECK_INT(g.recur.kind, PIM_RECUR_WEEKDAYS);
  CHECK_INT(g.recur.until, day_of(2026, 12, 4));
  pim_recur_text(&g.recur, g.start, txt, sizeof txt);
  CHECK_STR(txt, "Every weekday, until 2026-12-04");
  /* monthly on the last Monday, yearly */
  {
    PimRecur r;
    memset(&r, 0, sizeof r); r.kind = PIM_RECUR_MONTHLY_NTH; r.interval = 1; r.until = PIM_NODAY;
    pim_recur_text(&r, at(2026, 11, 30, 10, 0), txt, sizeof txt);
    CHECK_STR(txt, "Every month on the last Monday");
    r.kind = PIM_RECUR_YEARLY;
    pim_recur_text(&r, at(2026, 11, 30, 10, 0), txt, sizeof txt);
    CHECK_STR(txt, "Every year on 30 November");
    r.kind = PIM_RECUR_DAILY; r.interval = 3;
    pim_recur_text(&r, at(2026, 11, 30, 10, 0), txt, sizeof txt);
    CHECK_STR(txt, "Every 3 days");
  }
  pim_event_form(&f, at(2026, 11, 30, 10, 0), 0);
  strcpy(f.title, "Review"); f.recur.kind = PIM_RECUR_MONTHLY_NTH; f.recur.count = 3;
  CHECK_INT(pim_event_save(s, &f, &id), DN_OK);
  n = pim_events(s, at(2026, 11, 29, 0, 0), at(2027, 3, 1, 0, 0), ev, 60);
  for (i = 0; i < n && ev[i].id != id; i++) ;
  CHECK(i < n);
  {
    int k = 0;
    for (i = 0; i < n; i++) if (ev[i].id == id) { k++; if (k == 2) CHECK_INT(ev[i].start, at(2026, 12, 28, 10, 0)); if (k == 3) CHECK_INT(ev[i].start, at(2027, 1, 25, 10, 0)); }
    CHECK_INT(k, 3);
  }
  CHECK_INT(pim_event_get(s, id, 0, 1, &g), DN_OK);
  CHECK_INT(g.recur.kind, PIM_RECUR_MONTHLY_NTH);
  CHECK_INT(pim_event_remove(s, id, 0), DN_OK);
  CHECK_INT(pim_events(s, at(2026, 11, 29, 0, 0), at(2027, 3, 1, 0, 0), ev, 60), 4);
  pim_close();
  dn_store_close(s);
}

/* ---------------------------------------------------------------- meetings I organize */
static void organizing(void)
{
  DnStore *s = fresh("pui_org");
  PimEventForm f, g;
  PimAttendee at_[8];
  DnCompose c;
  u32 id, acc;
  char *raw;
  size_t n;
  if (!s) { CHECK(0); return; }
  acc = s->acc[s->nacc - 1]->id;
  pim_event_form(&f, at(2026, 11, 26, 10, 0), 0);
  strcpy(f.title, "Budget review"); strcpy(f.location, "Room 2");
  strcpy(f.attendees, "Ada Lovelace <ada@example.org>; carl@example.net");
  CHECK_INT(pim_event_save(s, &f, &id), DN_OK);
  CHECK_INT(pim_event_get(s, id, 0, 0, &g), DN_OK);
  CHECK_STR(g.attendees, "Ada Lovelace <ada@example.org>; carl@example.net");
  CHECK(g.organizer && !g.sent);
  /* Invite Attendees: a REQUEST to both, into the Outbox */
  dn_compose_init(&c);
  CHECK_INT(pim_event_mail(s, acc, id, PIM_MAIL_INVITE, &c), DN_OK);
  CHECK_INT(c.to.n, 2);
  CHECK_STR(c.calendar_method, "REQUEST");
  CHECK(c.calendar && strstr(c.calendar, "ORGANIZER;CN=\"Bob Smith\":mailto:bob@example.com"));
  CHECK_INT(pim_mail_send(s, acc, &c), DN_OK);
  dn_compose_free(&c);
  CHECK_INT(count_out(s), 1);
  raw = last_out(s, &n);
  CHECK(raw && strstr(raw, "method=REQUEST") && strstr(raw, "To: Ada Lovelace <ada@example.org>, carl@example.net"));
  dn_free(raw);
  CHECK_INT(pim_event_get(s, id, 0, 0, &g), DN_OK);
  CHECK(g.sent);
  /* Ada answers: her REPLY applied to my copy; Tracking shows it */
  {
    DnItem *rep = dn_item_new(DN_ITEM_EVENT);
    DnIcal ic;
    DnBuf ics, mail;
    int what;
    PimEvent ev[4];
    CHECK_INT(pim_events(s, at(2026, 11, 26, 0, 0), at(2026, 11, 27, 0, 0), ev, 4), 1);
    CHECK(ev[0].meeting && ev[0].organizer);
    dn_buf_init(&ics);
    CHECK_INT(pim_event_ics(s, id, &ics), DN_OK);
    CHECK_INT(dn_ical_read(ics.p, ics.n, &ic), DN_OK);
    dn_item_free(rep);
    rep = ic.n ? ic.item[0] : NULL;
    if (rep) {
      DnBuf r;
      dn_buf_init(&r);
      CHECK_INT(dn_itip_reply(rep, "ada@example.org", "Ada Lovelace", DN_PS_ACCEPTED, NULL, NULL, NULL, now_, &r), DN_OK);
      dn_buf_init(&mail);
      dn_buf_printf(&mail, "From: ada@example.org\r\nTo: bob@example.com\r\nSubject: Accepted: Budget review\r\nMIME-Version: 1.0\r\n"
                           "Content-Type: text/calendar; method=REPLY; charset=utf-8\r\n\r\n%s", dn_buf_str(&r));
      CHECK_INT(pim_invite_apply(s, mail.p, mail.n, &what), DN_OK);
      CHECK_INT(what, DN_ITIP_REPLY);
      dn_buf_free(&mail); dn_buf_free(&r);
    }
    dn_ical_free(&ic);
    dn_buf_free(&ics);
  }
  CHECK_INT(pim_event_attendees(s, id, at_, 8), 3);
  CHECK(!strcmp(at_[0].addr, "bob@example.com") && at_[0].role == DN_ROLE_CHAIR);
  CHECK(!strcmp(at_[1].addr, "ada@example.org") && at_[1].response == DN_PS_ACCEPTED);
  CHECK(!strcmp(at_[2].addr, "carl@example.net") && at_[2].response == DN_PS_NEEDS_ACTION);
  /* moved: the update goes out with a higher SEQUENCE; Contact Attendees; Forward */
  CHECK_INT(pim_event_move(s, id, 0, at(2026, 11, 26, 15, 0)), DN_OK);
  dn_compose_init(&c);
  CHECK_INT(pim_event_mail(s, acc, id, PIM_MAIL_INVITE, &c), DN_OK);
  CHECK(c.calendar && strstr(c.calendar, "SEQUENCE:2"));
  dn_compose_free(&c);
  dn_compose_init(&c);
  CHECK_INT(pim_event_mail(s, acc, id, PIM_MAIL_CONTACT, &c), DN_OK);
  CHECK_INT(c.to.n, 2);
  CHECK_STR(c.subject, "Budget review");
  dn_compose_free(&c);
  dn_compose_init(&c);
  CHECK_INT(pim_event_mail(s, acc, id, PIM_MAIL_FORWARD, &c), DN_OK);
  CHECK_STR(c.subject, "FW: Budget review");
  CHECK(c.natt == 1 && !strcmp(c.att[0].name, "Budget review.ics") && strstr(c.att[0].data, "BEGIN:VEVENT"));
  dn_compose_free(&c);
  /* Find a Time: Carl's free/busy is known (a VFREEBUSY in a calendar), busy 9-12 on the 27th */
  {
    static const char fb[] = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//t//t//EN\r\nBEGIN:VFREEBUSY\r\nUID:fb1@example.net\r\nDTSTAMP:20261118T090000Z\r\n"
                             "ORGANIZER:mailto:carl@example.net\r\nATTENDEE:mailto:carl@example.net\r\nDTSTART:20261127T000000Z\r\nDTEND:20261128T000000Z\r\n"
                             "FREEBUSY:20261127T080000Z/20261127T110000Z\r\nEND:VFREEBUSY\r\nEND:VCALENDAR\r\n";
    DnTime t[16];
    char who[100];
    int k, ad, up;
    CHECK_INT(pim_calendar_import(s, 0, fb, sizeof fb - 1, &ad, &up), DN_OK);
    CHECK_INT(pim_event_get(s, id, 0, 0, &g), DN_OK);
    k = pim_find_time(s, &g, day_of(2026, 11, 27), 1, t, 16, who, sizeof who);
    CHECK_STR(who, "carl@example.net");
    CHECK(k >= 2);
    CHECK_INT(t[0], at(2026, 11, 27, 8, 0));             /* before Carl's 9 to 12 */
    CHECK_INT(t[1], at(2026, 11, 27, 12, 0));
    /* my own time counts, but not the meeting being moved: on the 26th its own 15:00 is offered,
       another appointment's time is not */
    {
      PimEventForm o;
      int i, own = 0, clash = 0;
      pim_event_form(&o, at(2026, 11, 26, 9, 0), 0);
      strcpy(o.title, "Other");
      CHECK_INT(pim_event_save(s, &o, NULL), DN_OK);
      k = pim_find_time(s, &g, day_of(2026, 11, 26), 1, t, 16, who, sizeof who);
      for (i = 0; i < k; i++) { if (t[i] == at(2026, 11, 26, 15, 0)) own = 1; if (t[i] > at(2026, 11, 26, 8, 0) && t[i] < at(2026, 11, 26, 10, 0)) clash = 1; }
      CHECK(own);
      CHECK(!clash);
    }
  }
  /* Cancel Meeting: a CANCEL to both, the meeting marked cancelled */
  dn_compose_init(&c);
  CHECK_INT(pim_event_mail(s, acc, id, PIM_MAIL_CANCEL, &c), DN_OK);
  CHECK_STR(c.calendar_method, "CANCEL");
  CHECK_STR(c.subject, "Canceled: Budget review");
  CHECK_INT(pim_mail_send(s, acc, &c), DN_OK);
  dn_compose_free(&c);
  CHECK_INT(count_out(s), 2);
  {
    PimEvent ev[4];
    int i, k = pim_events(s, at(2026, 11, 26, 0, 0), at(2026, 11, 27, 0, 0), ev, 4);
    CHECK_INT(k, 2);                               /* (and "Other") */
    for (i = 0; i < k && ev[i].id != id; i++) ;
    CHECK(i < k && ev[i].cancelled);
  }
  pim_close();
  dn_store_close(s);
}

/* ---------------------------------------------------------------- invitations from others */
static char *invite_mail(const char *method, int seq, size_t *n)
{
  DnBuf b, ics;
  dn_buf_init(&ics);
  dn_buf_printf(&ics, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//t//t//EN\r\nMETHOD:%s\r\nBEGIN:VEVENT\r\nUID:plan-42@example.org\r\nSEQUENCE:%d\r\n"
                "DTSTAMP:20261118T080000Z\r\nDTSTART:20261201T130000Z\r\nDTEND:20261201T140000Z\r\nSUMMARY:Planning\r\nLOCATION:Hall\r\n"
                "ORGANIZER;CN=Ada Lovelace:mailto:ada@example.org\r\nATTENDEE;PARTSTAT=NEEDS-ACTION;RSVP=TRUE:mailto:bob@example.com\r\n"
                "ATTENDEE;PARTSTAT=ACCEPTED:mailto:ada@example.org\r\n%sEND:VEVENT\r\nEND:VCALENDAR\r\n", method, seq,
                !strcmp(method, "CANCEL") ? "STATUS:CANCELLED\r\n" : "");
  dn_buf_init(&b);
  dn_buf_printf(&b, "From: Ada Lovelace <ada@example.org>\r\nTo: bob@example.com\r\nCc: dora@example.net\r\nSubject: Planning\r\nMIME-Version: 1.0\r\n"
                "Content-Type: multipart/alternative; boundary=\"b\"\r\n\r\n--b\r\nContent-Type: text/plain\r\n\r\nCome.\r\n"
                "--b\r\nContent-Type: text/calendar; charset=utf-8; method=%s\r\nContent-Transfer-Encoding: base64\r\n\r\n", method);
  dn_base64_encode(ics.p, ics.n, 76, "\r\n", &b);
  dn_buf_adds(&b, "\r\n--b--\r\n");
  dn_buf_free(&ics);
  *n = b.n;
  return dn_buf_take(&b);
}
static void invitations(void)
{
  DnStore *s = fresh("pui_inv");
  PimInvite inv;
  PimEvent ev[8];
  PimEventForm f;
  char err[160], *raw, *out;
  size_t n, on;
  u32 acc;
  int k;
  if (!s) { CHECK(0); return; }
  acc = s->acc[s->nacc - 1]->id;
  raw = invite_mail("REQUEST", 0, &n);
  CHECK_INT(pim_invite(s, raw, n, &inv), DN_OK);
  CHECK_INT(inv.method, DN_ITIP_REQUEST);
  CHECK_STR(inv.title, "Planning");
  CHECK_STR(inv.location, "Hall");
  CHECK_STR(inv.organizer, "Ada Lovelace");
  CHECK_STR(inv.org_addr, "ada@example.org");
  CHECK_INT(inv.start, at(2026, 12, 1, 14, 0));
  CHECK(!inv.incal);
  /* Tentative: in the calendar as tentative, the REPLY in the Outbox */
  CHECK_INT(pim_invite_respond(s, acc, raw, n, 1, err, sizeof err), DN_OK);
  CHECK_INT(pim_events(s, at(2026, 12, 1, 0, 0), at(2026, 12, 2, 0, 0), ev, 8), 1);
  CHECK(ev[0].meeting && !ev[0].organizer && ev[0].response == DN_PS_TENTATIVE && ev[0].busy == PIM_BUSY_TENTATIVE);
  out = last_out(s, &on);
  CHECK(out && strstr(out, "method=REPLY") && strstr(out, "Subject: Tentative: Planning") && strstr(out, "To: Ada Lovelace <ada@example.org>"));
  dn_free(out);
  CHECK_INT(pim_invite(s, raw, n, &inv), DN_OK);
  CHECK(inv.incal);
  CHECK_INT(inv.partstat, DN_PS_TENTATIVE);
  /* from the calendar: Accept, then Propose New Time (a COUNTER), then Respond with Email */
  CHECK_INT(pim_event_respond(s, acc, ev[0].id, 0, 0, 0, NULL, err, sizeof err), DN_OK);
  CHECK_INT(pim_events(s, at(2026, 12, 1, 0, 0), at(2026, 12, 2, 0, 0), ev, 8), 1);
  CHECK(ev[0].response == DN_PS_ACCEPTED && ev[0].busy == PIM_BUSY_BUSY);
  out = last_out(s, &on);
  CHECK(out && strstr(out, "Subject: Accepted: Planning"));
  dn_free(out);
  CHECK_INT(pim_event_respond(s, acc, ev[0].id, 3, at(2026, 12, 2, 10, 0), at(2026, 12, 2, 11, 0), "Wednesday is better.", err, sizeof err), DN_OK);
  out = last_out(s, &on);
  CHECK(out && strstr(out, "method=COUNTER") && strstr(out, "Subject: New Time Proposed: Planning"));
  dn_free(out);
  {
    DnCompose c;
    dn_compose_init(&c);
    CHECK_INT(pim_events(s, at(2026, 12, 1, 0, 0), at(2026, 12, 2, 0, 0), ev, 8), 1);
    CHECK_INT(pim_event_mail(s, acc, ev[0].id, PIM_MAIL_ORGANIZER, &c), DN_OK);
    CHECK(c.to.n == 1 && !strcmp(c.to.a[0].addr, "ada@example.org"));
    CHECK_STR(c.subject, "RE: Planning");
    dn_compose_free(&c);
  }
  /* someone else's meeting: only my reminder and categories change, not its time */
  CHECK_INT(pim_event_get(s, ev[0].id, 0, 0, &f), DN_OK);
  CHECK(!f.organizer);
  f.start = at(2026, 12, 1, 8, 0); f.end = at(2026, 12, 1, 9, 0); f.reminder = 60; strcpy(f.categories, "Work");
  CHECK_INT(pim_event_save(s, &f, NULL), DN_OK);
  CHECK_INT(pim_event_get(s, ev[0].id, 0, 0, &f), DN_OK);
  CHECK(f.start == at(2026, 12, 1, 14, 0) && f.reminder == 60 && !strcmp(f.categories, "Work"));
  CHECK_INT(pim_event_respond(s, acc, ev[0].id, 0, 0, 0, NULL, err, sizeof err), DN_OK);
  /* the organizer cancels: the meeting is marked cancelled */
  dn_free(raw);
  raw = invite_mail("CANCEL", 1, &n);
  CHECK_INT(pim_invite_apply(s, raw, n, &k), DN_OK);
  CHECK_INT(k, DN_ITIP_CANCEL);
  CHECK_INT(pim_events(s, at(2026, 12, 1, 0, 0), at(2026, 12, 2, 0, 0), ev, 8), 1);
  CHECK(ev[0].cancelled);
  /* Decline a new one: not in the calendar, the answer sent */
  dn_free(raw);
  raw = invite_mail("REQUEST", 3, &n);
  k = count_out(s);
  CHECK_INT(pim_invite_respond(s, acc, raw, n, 2, err, sizeof err), DN_OK);
  CHECK_INT(count_out(s), k + 1);
  CHECK_INT(pim_events(s, at(2026, 12, 1, 0, 0), at(2026, 12, 2, 0, 0), ev, 8), 0);
  /* Propose New Time straight from the message */
  CHECK_INT(pim_invite_respond_ex(s, acc, raw, n, 3, at(2026, 12, 3, 9, 0), at(2026, 12, 3, 10, 0), NULL, err, sizeof err), DN_OK);
  out = last_out(s, &on);
  CHECK(out && strstr(out, "method=COUNTER"));
  dn_free(out);
  /* Reply with Meeting: the message's people, without me */
  CHECK_INT(pim_meeting_from_message(s, raw, n, &f), DN_OK);
  CHECK_STR(f.title, "Planning");
  CHECK_STR(f.attendees, "Ada Lovelace <ada@example.org>; dora@example.net");
  dn_free(raw);
  pim_close();
  dn_store_close(s);
}

/* ---------------------------------------------------------------- calendars */
static void calendars(void)
{
  DnStore *s = fresh("pui_cals");
  PimCal cl[8];
  PimEvent ev[8];
  PimEventForm f;
  u32 home, sub, id;
  int n, i, ad, up;
  static const char ics[] = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//t//t//EN\r\nX-WR-CALNAME:Holidays\r\nBEGIN:VEVENT\r\nUID:h1@example.org\r\n"
                            "DTSTAMP:20261118T080000Z\r\nDTSTART;VALUE=DATE:20261225\r\nDTEND;VALUE=DATE:20261226\r\nSUMMARY:Christmas Day\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
  char host[80], path[200];
  if (!s) { CHECK(0); return; }
  n = pim_calendar_list(s, DN_CAL_EVENTS, cl, 8);
  CHECK_INT(n, 1);
  CHECK_INT(pim_calendar_remove(s, cl[0].id), DN_EINVAL);       /* the last one */
  CHECK_INT(pim_calendar_add(s, "Home", &home), DN_OK);
  pim_event_form(&f, at(2026, 12, 24, 18, 0), 0);
  strcpy(f.title, "Dinner"); f.calendar = home;
  CHECK_INT(pim_event_save(s, &f, &id), DN_OK);
  CHECK_INT(pim_events(s, at(2026, 12, 24, 0, 0), at(2026, 12, 27, 0, 0), ev, 8), 1);
  CHECK_INT(pim_calendar_show(s, home, 0), DN_OK);
  CHECK_INT(pim_events(s, at(2026, 12, 24, 0, 0), at(2026, 12, 27, 0, 0), ev, 8), 0);
  CHECK_INT(pim_events_cal(s, home, at(2026, 12, 24, 0, 0), at(2026, 12, 27, 0, 0), ev, 8), 1);
  CHECK_INT(pim_calendar_show(s, home, 1), DN_OK);
  /* Internet Calendars: read-only, its address kept */
  CHECK(pim_url_split("https://calendars.example.org/holidays.ics", host, sizeof host, path, sizeof path));
  CHECK_STR(host, "calendars.example.org");
  CHECK_STR(path, "/holidays.ics");
  CHECK(pim_url_split("webcal://example.org", host, sizeof host, path, sizeof path) && !strcmp(path, "/"));
  CHECK(!pim_url_split("http://example.org/x.ics", host, sizeof host, path, sizeof path));
  CHECK(!pim_url_split("https://user@example.org/x.ics", host, sizeof host, path, sizeof path));
  CHECK(!pim_url_split("https://example.org:8443/x.ics", host, sizeof host, path, sizeof path));
  CHECK_INT(pim_calendar_open(s, NULL, ics, sizeof ics - 1, "https://calendars.example.org/holidays.ics", &sub), DN_OK);
  n = pim_calendar_list(s, DN_CAL_EVENTS, cl, 8);
  CHECK_INT(n, 3);
  for (i = 0; i < n && cl[i].id != sub; i++) ;
  CHECK(i < n && cl[i].readonly && !strcmp(cl[i].name, "Holidays") && cl[i].source && !strcmp(cl[i].source, "https://calendars.example.org/holidays.ics"));
  CHECK_INT(pim_events(s, at(2026, 12, 24, 0, 0), at(2026, 12, 27, 0, 0), ev, 8), 2);
  for (i = 0; i < 2 && ev[i].calendar != sub; i++) ;
  CHECK(i < 2 && ev[i].readonly && ev[i].allday);
  /* not to be changed; copied to my calendar instead */
  if (i < 2) {
    u32 nid;
    CHECK_INT(pim_event_get(s, ev[i].id, 0, 0, &f), DN_OK);
    CHECK(f.readonly);
    CHECK_INT(pim_event_save(s, &f, NULL), DN_EINVAL);
    CHECK_INT(pim_event_remove(s, ev[i].id, 0), DN_EINVAL);
    CHECK_INT(pim_event_copy(s, ev[i].id, 0, &nid), DN_OK);
    CHECK_INT(pim_events(s, at(2026, 12, 24, 0, 0), at(2026, 12, 27, 0, 0), ev, 8), 3);
  }
  /* refreshed: the new copy replaces the old */
  {
    static const char ics2[] = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//t//t//EN\r\nBEGIN:VEVENT\r\nUID:h2@example.org\r\nDTSTAMP:20261118T080000Z\r\n"
                               "DTSTART;VALUE=DATE:20261226\r\nDTEND;VALUE=DATE:20261227\r\nSUMMARY:Boxing Day\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    CHECK_INT(pim_calendar_refresh(s, sub, ics2, sizeof ics2 - 1), DN_OK);
    CHECK_INT(pim_events_cal(s, sub, at(2026, 12, 20, 0, 0), at(2026, 12, 31, 0, 0), ev, 8), 1);
    CHECK(!strcmp(ev[0].title, "Boxing Day") && ev[0].readonly);
  }
  /* Save Calendar / Email Calendar, and import into another */
  {
    DnBuf b;
    dn_buf_init(&b);
    CHECK_INT(pim_calendar_export(s, home, 0, 0, &b), DN_OK);
    CHECK(strstr(dn_buf_str(&b), "SUMMARY:Dinner") != NULL);
    CHECK_INT(pim_calendar_import(s, 0, b.p, b.n, &ad, &up), DN_OK);
    CHECK_INT(ad, 1);
    CHECK_INT(pim_calendar_import(s, 0, b.p, b.n, &ad, &up), DN_OK);
    CHECK_INT(ad, 0);
    dn_buf_free(&b);
    dn_buf_init(&b);
    CHECK_INT(pim_calendar_export(s, home, at(2027, 1, 1, 0, 0), at(2027, 2, 1, 0, 0), &b), DN_OK);
    CHECK(strstr(dn_buf_str(&b), "SUMMARY:Dinner") == NULL);
    dn_buf_free(&b);
  }
  CHECK_INT(pim_calendar_remove(s, sub), DN_OK);
  CHECK_INT(pim_calendar_remove(s, home), DN_OK);
  CHECK_INT(pim_calendar_list(s, DN_CAL_EVENTS, cl, 8), 1);
  /* kept on disk: opened again */
  pim_close();
  CHECK_INT(pim_events(s, at(2026, 12, 24, 0, 0), at(2026, 12, 27, 0, 0), ev, 8), 2);   /* the copies made above */
  pim_close();
  dn_store_close(s);
}

/* ---------------------------------------------------------------- contacts */
static void contacts(void)
{
  DnStore *s = fresh("pui_ppl");
  PimContactForm f, g;
  PimContact pc[20];
  u32 ada, ada2, team, keep[8], drop[8];
  int n;
  DnAddrList l;
  DnBuf b;
  if (!s) { CHECK(0); return; }
  pim_contact_form(&f, 0);
  strcpy(f.name, "Ada Lovelace"); strcpy(f.company, "Analytical Engines"); strcpy(f.jobtitle, "Programmer");
  strcpy(f.email[0], "ada@example.org"); strcpy(f.email[1], "ada.l@example.net");
  strcpy(f.phone[0], "+44 20 1234"); strcpy(f.phone[2], "+44 77 5555");
  strcpy(f.address, "12 St James's Square, London"); strcpy(f.web, "https://example.org/ada");
  strcpy(f.notes, "Likes numbers."); strcpy(f.categories, "Friends"); f.birthday = day_of(1815, 12, 10);
  CHECK_INT(pim_contact_save(s, &f, &ada), DN_OK);
  CHECK_INT(pim_contact_get(s, ada, &g), DN_OK);
  CHECK_STR(g.name, "Ada Lovelace");
  CHECK_STR(g.company, "Analytical Engines");
  CHECK_STR(g.jobtitle, "Programmer");
  CHECK_STR(g.email[0], "ada@example.org");
  CHECK_STR(g.email[1], "ada.l@example.net");
  CHECK_STR(g.phone[0], "+44 20 1234");
  CHECK_STR(g.phone[2], "+44 77 5555");
  CHECK_STR(g.address, "12 St James's Square, London");
  CHECK_STR(g.web, "https://example.org/ada");
  CHECK_STR(g.categories, "Friends");
  CHECK_INT(g.birthday, day_of(1815, 12, 10));
  /* edited: a phone taken away, the name changed */
  strcpy(g.phone[2], ""); strcpy(g.name, "Augusta Ada King");
  CHECK_INT(pim_contact_save(s, &g, NULL), DN_OK);
  CHECK_INT(pim_contact_get(s, ada, &g), DN_OK);
  CHECK(!g.phone[2][0] && !strcmp(g.name, "Augusta Ada King"));
  /* another, the favourite: first in the list */
  CHECK_INT(pim_contact_add(s, "Carl Gauss", "carl@example.net", &ada2), DN_OK);
  CHECK_INT(pim_contact_favorite(s, ada2, 1), DN_OK);
  n = pim_contacts(s, NULL, pc, 20);
  CHECK_INT(n, 2);
  CHECK(n == 2 && pc[0].id == ada2 && pc[0].favorite && pc[1].id == ada);
  CHECK_INT(pim_contacts(s, "analytical", pc, 20), 1);
  /* a contact group: a contact and a bare address */
  pim_contact_form(&f, 1);
  strcpy(f.name, "Team"); strcpy(f.members, "carl@example.net; Dora <dora@example.com>");
  CHECK_INT(pim_contact_save(s, &f, &team), DN_OK);
  CHECK_INT(pim_contact_get(s, team, &g), DN_OK);
  CHECK(g.group);
  CHECK_STR(g.members, "Carl Gauss <carl@example.net>; dora@example.com");   /* (a bare address keeps no name) */
  memset(&l, 0, sizeof l);
  CHECK_INT(pim_contact_addresses(s, team, &l), DN_OK);
  CHECK_INT(l.n, 2);
  dn_addrlist_free(&l);
  memset(&l, 0, sizeof l);
  CHECK_INT(pim_contact_addresses(s, ada, &l), DN_OK);
  CHECK(l.n == 1 && !strcmp(l.a[0].addr, "ada@example.org"));
  dn_addrlist_free(&l);
  /* Forward Contact, Export, Import */
  dn_buf_init(&b);
  CHECK_INT(pim_contact_vcard(s, ada, &b), DN_OK);
  CHECK(strstr(dn_buf_str(&b), "FN:Augusta Ada King") && strstr(dn_buf_str(&b), "VERSION:3.0"));
  dn_buf_free(&b);
  dn_buf_init(&b);
  CHECK_INT(pim_contacts_export(s, &b), DN_OK);
  CHECK(strstr(dn_buf_str(&b), "Carl Gauss") != NULL);
  dn_buf_free(&b);
  {
    static const char vcf[] = "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ada L.\r\nN:L.;Ada;;;\r\nEMAIL:ada@example.org\r\nEND:VCARD\r\n";
    int ad, up;
    CHECK_INT(pim_contacts_import(s, vcf, sizeof vcf - 1, &ad, &up), DN_OK);
    CHECK_INT(ad, 1);
  }
  /* Merge Duplicates: the two Adas share an address */
  n = pim_duplicates(s, keep, drop, 8);
  CHECK_INT(n, 1);
  if (n == 1) {
    CHECK_INT(pim_contact_merge(s, keep[0], drop[0]), DN_OK);
    CHECK_INT(pim_duplicates(s, keep, drop, 8), 0);
  }
  CHECK_INT(pim_contacts(s, NULL, pc, 20), 3);
  CHECK_INT(pim_contact_delete(s, team), DN_OK);
  CHECK_INT(pim_contacts(s, NULL, pc, 20), 2);
  pim_close();
  dn_store_close(s);
}

/* ---------------------------------------------------------------- tasks */
static void tasks(void)
{
  DnStore *s = fresh("pui_tasks");
  PimTaskForm f, g;
  PimTask pt[20];
  DnCompose c;
  u32 id, id2;
  int n;
  if (!s) { CHECK(0); return; }
  pim_task_form(&f);
  strcpy(f.title, "Write the report"); strcpy(f.notes, "Chapter 3 first."); strcpy(f.categories, "Work");
  f.start = day_of(2026, 11, 18); f.due = day_of(2026, 11, 20); f.status = PIM_TS_IN_PROGRESS; f.percent = 25; f.importance = DN_IMP_HIGH;
  f.remind = at(2026, 11, 20, 9, 0);
  CHECK_INT(pim_task_save(s, &f, &id), DN_OK);
  CHECK_INT(pim_task_get(s, id, &g), DN_OK);
  CHECK_STR(g.title, "Write the report");
  CHECK_STR(g.notes, "Chapter 3 first.");
  CHECK_STR(g.categories, "Work");
  CHECK(g.start == day_of(2026, 11, 18) && g.due == day_of(2026, 11, 20));
  CHECK(g.status == PIM_TS_IN_PROGRESS && g.percent == 25 && g.importance == DN_IMP_HIGH);
  CHECK_INT(g.remind, at(2026, 11, 20, 9, 0));
  n = pim_tasks(s, PIM_TASKS_ACTIVE, pt, 20);
  CHECK(n == 1 && pt[0].importance == DN_IMP_HIGH && pt[0].group == DN_TG_THIS_WEEK);
  CHECK_INT(pt[0].remind, at(2026, 11, 20, 9, 0));        /* (round 4) the list shows the reminder */
  {
    /* (round 4) notes: made, changed, listed newest first, deleted */
    PimNote nt[8];
    u32 n1 = 0, n2 = 0;
    CHECK_INT(pim_note_save(s, 0, "Shopping\nmilk, bread", &n1), DN_OK);
    CHECK_INT(pim_note_save(s, 0, "Ideas", &n2), DN_OK);
    CHECK_INT(pim_note_save(s, n1, "Shopping\nmilk, bread, tea", NULL), DN_OK);
    CHECK_INT(pim_notes(s, nt, 8), 2);
    CHECK(nt[0].id == n1 && !strcmp(nt[0].title, "Shopping") && strstr(nt[0].text, "tea"));
    CHECK_INT(pim_note_delete(s, n2), DN_OK);
    CHECK_INT(pim_notes(s, nt, 8), 1);
  }
  /* Follow Up: Tomorrow, No Date */
  CHECK_INT(pim_task_follow(s, id, DN_FOLLOW_TOMORROW, 0), DN_OK);
  CHECK_INT(pim_task_get(s, id, &g), DN_OK);
  CHECK_INT(g.due, day_of(2026, 11, 19));
  CHECK_INT(pim_task_follow(s, id, DN_FOLLOW_NO_DATE, 0), DN_OK);
  CHECK_INT(pim_task_get(s, id, &g), DN_OK);
  CHECK_INT(g.due, PIM_NODAY);
  CHECK_INT(pim_task_follow(s, id, DN_FOLLOW_CUSTOM, day_of(2026, 11, 27)), DN_OK);
  CHECK_INT(pim_task_get(s, id, &g), DN_OK);
  CHECK_INT(g.due, day_of(2026, 11, 27));
  /* Send Status Report */
  dn_compose_init(&c);
  CHECK_INT(pim_task_report(s, id, &c), DN_OK);
  CHECK_STR(c.subject, "Task Status Report: Write the report");
  CHECK(c.text && strstr(c.text, "Status: In Progress") && strstr(c.text, "% Complete: 25%") && strstr(c.text, "Due date: 2026-11-27") && strstr(c.text, "Priority: High"));
  dn_compose_free(&c);
  /* a weekly one: completed, it moves on a week */
  pim_task_form(&f);
  strcpy(f.title, "Water the plants"); f.due = day_of(2026, 11, 18); f.recur.kind = PIM_RECUR_WEEKLY;
  CHECK_INT(pim_task_save(s, &f, &id2), DN_OK);
  CHECK_INT(pim_task_get(s, id2, &g), DN_OK);
  CHECK_INT(g.recur.kind, PIM_RECUR_WEEKLY);
  CHECK_INT(pim_task_done(s, id2, 1), DN_OK);
  CHECK_INT(pim_task_get(s, id2, &g), DN_OK);
  CHECK(g.due == day_of(2026, 11, 25) && g.status != PIM_TS_COMPLETED);
  CHECK_INT(pim_tasks(s, PIM_TASKS_COMPLETED, pt, 20), 1);
  /* marked complete through the form */
  CHECK_INT(pim_task_get(s, id, &g), DN_OK);
  g.status = PIM_TS_COMPLETED;
  CHECK_INT(pim_task_save(s, &g, NULL), DN_OK);
  CHECK_INT(pim_tasks(s, PIM_TASKS_COMPLETED, pt, 20), 2);
  CHECK_INT(pim_tasks(s, PIM_TASKS_ACTIVE, pt, 20), 1);
  CHECK_INT(pim_task_delete(s, id), DN_OK);
  CHECK_INT(pim_tasks(s, PIM_TASKS_ALL, pt, 20), 2);
  /* German: the report's words */
  lang_set(LANG_DE);
  dn_compose_init(&c);
  CHECK_INT(pim_task_report(s, id2, &c), DN_OK);
  CHECK(c.subject && !strncmp(c.subject, "Aufgabenstatusbericht: ", 23));
  dn_compose_free(&c);
  lang_set(LANG_EN);
  pim_close();
  dn_store_close(s);
}

/* ---------------------------------------------------------------- reminders */
static void reminders(void)
{
  DnStore *s = fresh("pui_rem");
  PimEventForm f;
  PimTaskForm t;
  PimReminder r[8];
  u32 id, tid;
  int n;
  if (!s) { CHECK(0); return; }
  /* an appointment at 10:20 with 15 minutes' reminder: due at 10:05 (local), i.e. 09:05 UTC */
  pim_event_form(&f, now_ + 20 * 60, 0);
  strcpy(f.title, "Call the bank");
  CHECK_INT(pim_event_save(s, &f, &id), DN_OK);
  pim_task_form(&t);
  strcpy(t.title, "Pay the bill"); t.due = day_of(2026, 11, 18); t.remind = now_ + 30 * 60;
  CHECK_INT(pim_task_save(s, &t, &tid), DN_OK);
  CHECK_INT(pim_reminders(s, 0, now_, r, 8), 0);
  CHECK_INT(pim_reminders(s, 0, now_ + 10 * 60, r, 8), 1);
  CHECK(r[0].kind == PIM_REM_EVENT && r[0].id == id && !strcmp(r[0].title, "Call the bank") && r[0].start == now_ + 20 * 60);
  now_ += 40 * 60;
  n = pim_reminders(s, 0, now_, r, 8);
  CHECK_INT(n, 2);
  CHECK(n == 2 && r[1].kind == PIM_REM_TASK && r[1].id == tid);
  /* the task's snoozed for 5 minutes, the event's dismissed */
  CHECK_INT(pim_reminder_snooze(s, &r[1], now_ + 300), DN_OK);
  CHECK_INT(pim_reminder_dismiss(s, &r[0], now_), DN_OK);
  CHECK_INT(pim_reminders(s, 0, now_, r, 8), 0);
  CHECK_INT(pim_reminders(s, 0, now_ + 300, r, 8), 1);
  CHECK(r[0].kind == PIM_REM_TASK);
  CHECK_INT(pim_reminder_dismiss(s, &r[0], now_ + 300), DN_OK);
  CHECK_INT(pim_reminders(s, 0, now_ + 3600, r, 8), 0);
  /* a series' reminders: one line, its latest occurrence */
  {
    PimEventForm d;
    u32 did;
    pim_event_form(&d, now_ - 3 * 86400 + 600, 0);
    strcpy(d.title, "Daily check"); d.recur.kind = PIM_RECUR_DAILY;
    CHECK_INT(pim_event_save(s, &d, &did), DN_OK);
    n = pim_reminders(s, 0, now_, r, 8);
    CHECK_INT(n, 1);
    CHECK(n == 1 && r[0].id == did && r[0].start == now_ + 600);
    CHECK_INT(pim_reminder_dismiss(s, &r[0], now_), DN_OK);
    CHECK_INT(pim_reminders(s, 0, now_, r, 8), 0);
  }
  /* kept over a restart */
  pim_close();
  CHECK_INT(pim_reminders(s, 0, now_ + 3600, r, 8), 0);
  /* a flagged message with a reminder */
  {
    DnFolder *in = dn_folder_of_kind(s, s->acc[s->nacc - 1]->id, FK_INBOX);
    static const char m[] = "From: ada@example.org\r\nTo: bob@example.com\r\nSubject: Contract\r\n\r\nPlease sign.\r\n";
    u32 mid;
    CHECK(in != NULL);
    if (in) {
      CHECK_INT(dn_msg_add(s, in, m, sizeof m - 1, 0, now_, &mid), DN_OK);
      CHECK_INT(dn_folder_load(s, in), DN_OK);
      CHECK_INT(dn_msg_set_due(s, in, mid, now_ - 60), DN_OK);
      CHECK_INT(dn_msg_set_flags(s, in, mid, MF_FLAGGED | MF_REMINDER, 0), DN_OK);
      n = pim_mail_reminders(s, now_, r, 8);
      CHECK_INT(n, 1);
      CHECK(n == 1 && r[0].kind == PIM_REM_MAIL && r[0].folder == in->id && r[0].msg == mid && !strcmp(r[0].title, "Contract"));
      CHECK_INT(pim_reminder_dismiss(s, &r[0], now_), DN_EINVAL);
      dn_msg_set_flags(s, in, mid, 0, MF_REMINDER);
      CHECK_INT(pim_mail_reminders(s, now_, r, 8), 0);
    }
  }
  now_ -= 40 * 60;
  pim_close();
  dn_store_close(s);
}

/* ---------------------------------------------------------------- the month view's geometry */
static void month_geometry(void)
{
  DnStore *s = fresh("pui_month");
  PimEventForm f;
  PimEvent ev[40];
  long days[42];
  int nd, n, lanes, i, col, minute;
  DnLayout l;
  CvGeom g;
  CvRect area = { 10, 20, 709, 439 };
  if (!s) { CHECK(0); return; }
  for (i = 0; i < 6; i++) {
    pim_event_form(&f, at(2026, 11, 18, 8 + i, 0), 0);
    snprintf(f.title, sizeof f.title, "Meeting %d", i + 1);
    pim_event_save(s, &f, NULL);
  }
  pim_event_form(&f, at(2026, 11, 23, 0, 0), 1);
  f.end = at(2026, 11, 26, 0, 0);
  strcpy(f.title, "Conference");
  pim_event_save(s, &f, NULL);
  nd = dn_view_days(DN_VIEW_MONTH, day_of(2026, 11, 18), 1, 0x3E, days);
  CHECK_INT(nd, 42);
  CHECK_INT(days[0], day_of(2026, 10, 26));
  n = pim_events(s, (DnTime)(days[0] * 86400L - 3600), (DnTime)((days[nd - 1] + 1) * 86400L - 3600), ev, 40);
  CHECK_INT(n, 7);
  lanes = cv_month_lanes(area, 6, 11);
  CHECK_INT(lanes, 3);
  CHECK_INT(pim_layout_month(days, 6, lanes, &l), DN_OK);
  cv_month(&g, &l, n, days, nd, area, 11);
  CHECK_INT(g.cell[0].x0, 10);
  CHECK_INT(g.cell[7].y0, g.cell[0].y1 + 1);
  CHECK_INT(g.more[23], 3);                       /* six on the 18th (the 24th cell), three shown */
  {
    int bars = 0, conf = -1;
    for (i = 0; i < g.nbox; i++) { if (g.box[i].col == 23) bars++; if (!strcmp(ev[g.box[i].ev].title, "Conference")) conf = i; }
    CHECK_INT(bars, 3);
    CHECK(conf >= 0 && g.box[conf].col == 28 && g.box[conf].r.x1 > g.cell[30].x0);   /* Monday 23rd to Wednesday 25th */
    if (conf >= 0) {
      CHECK_INT(cv_hit(&g, g.cell[29].x0 + 4, g.box[conf].r.y0 + 2, &col, &minute), g.box[conf].ev);
      CHECK_INT(col, 29);
      CHECK_INT(minute, -1);
    }
  }
  dn_layout_free(&l);
  pim_close();
  dn_store_close(s);
}

int main(void)
{
  const char *t = getenv("TMP");
  snprintf(tmpdir, sizeof tmpdir, "%s/dispatch_pimui", t && *t ? t : "/tmp");
  lang_init();
  RUN(appointments);
  RUN(recurring);
  RUN(organizing);
  RUN(invitations);
  RUN(calendars);
  RUN(contacts);
  RUN(tasks);
  RUN(reminders);
  RUN(month_geometry);
  pim_close();
  dn_zones_release();
  printf("pimuitest: %d tests, %d failed\n", t_run, t_fail);
  return t_fail != 0;
}
