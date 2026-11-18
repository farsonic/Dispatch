/*
 * pimwin.c - the Calendar, People and Tasks windows (pimwin.h), in the family's dialog pattern
 * (cs_dialog.c: MUI's own gadgets, OK and Cancel at the bottom right, Esc cancels), each fitting
 * 640x480. They show and change pim.h's forms; nothing here touches the pim core itself. Text in
 * the forms is UTF-8, in the gadgets Latin-1 (the Amiga's fonts).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "draw.h"
#include "pim.h"
#include "pimwin.h"
#include "cs_dialog.h"
#include "cs_util.h"
#include "cs_lang.h"
#include "cs_jobs.h"
#include "../core/charset.h"
#include "../core/datetime.h"
#include "../core/header.h"
#include "../core/ical.h"

extern DnTime dp_now(void);
extern int dp_tzoff(void);
enum { W_RECUR = 2100, W_FIND, W_ZONE, W_CATS, W_BOOK, W_LIST, W_FILTER, W_ADD, W_TO, W_CC, W_BCC, W_DISMISS, W_DISMISSALL,
       W_SNOOZE, W_OPEN, W_TOGGLE, W_NEW, W_DELETE, W_ALLDAY, W_REMIND };
static const ULONG ends_ok[] = { CS_ID_OK, 0 };

/* ---------------------------------------------------------------- small helpers */
static void l1(const char *u, char *out, int cap) { DnBuf b; dn_buf_init(&b); dn_utf8_to_latin1(u ? u : "", u ? strlen(u) : 0, &b); cs_strlcpy(out, dn_buf_str(&b), (size_t)cap); dn_buf_free(&b); }
static void to_u8(const char *l, char *out, int cap) { DnBuf b; dn_buf_init(&b); dn_latin1_to_utf8(l ? l : "", l ? strlen(l) : 0, &b); cs_strlcpy(out, dn_buf_str(&b), (size_t)cap); dn_buf_free(&b); }
static const char *str_of(Object *o) { const char *s = o ? (const char *)cs_get(o, MUIA_String_Contents) : NULL; return s ? s : ""; }
static void get_u8(Object *o, char *out, int cap) { to_u8(str_of(o), out, cap); }
static Object *str_u8(const char *utf8, int max) { char b[1000]; l1(utf8, b, sizeof b); return cs_string(b, max); }
static Object *note(const char *english)
{
  static char w[8][400];
  static int k;
  char *b = w[k++ & 7];
  cs_wrap(tr(english), b, sizeof w[0], 66);
  return TextObject, MUIA_Text_Contents, (ULONG)b, MUIA_Font, MUIV_Font_Tiny, End;
}
/* a list: as many lines high as height has, and wide enough for a line of 56 characters (the
   dialogs' lists show names with addresses, times with titles) */
static Object *list_object(Object **list, const char *height)
{
  return ListviewObject, MUIA_Listview_List, *list = ListObject, InputListFrame,
    MUIA_List_ConstructHook, MUIV_List_ConstructHook_String, MUIA_List_DestructHook, MUIV_List_DestructHook_String, End,
    MUIA_CycleChain, 1, MUIA_FixHeightTxt, (ULONG)height, End;
}
static Object *width_of(void) { return RectangleObject, MUIA_FixWidthTxt, (ULONG)"MMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMM", MUIA_FixHeight, 1, End; }   /* lang: as is */
static Object *button_id(const char *label, ULONG id)
{
  Object *b = CsButton(tr(label));
  if (b) DoMethod(b, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, id);
  return b;
}
static void list_add(Object *list, const char *row) { DoMethod(list, MUIM_List_InsertSingle, (ULONG)row, MUIV_List_Insert_Bottom); }
static LONG list_active(Object *list) { LONG a = (LONG)cs_get(list, MUIA_List_Active); return a == MUIV_List_Active_Off ? -1 : a; }
static void day_text(long day, char *b, int cap)
{
  int y, m, d;
  if (day == PIM_NODAY) { b[0] = 0; return; }
  dn_civil_from_days(day, &y, &m, &d);
  snprintf(b, (size_t)cap, "%04d-%02d-%02d", y, m, d);
}
static long text_day(const char *s) { while (*s == ' ') s++; return *s ? dn_day_parse(s, strlen(s)) : PIM_NODAY; }
static int text_minute(const char *s)
{
  int h = 0, m = 0, n = 0;
  while (*s == ' ') s++;
  while (*s >= '0' && *s <= '9' && n < 3) { h = h * 10 + (*s++ - '0'); n++; }
  if (!n) return -1;
  if (*s == ':' || *s == '.') { s++; n = 0; while (*s >= '0' && *s <= '9' && n < 3) { m = m * 10 + (*s++ - '0'); n++; } }
  while (*s == ' ') s++;
  if ((*s == 'p' || *s == 'P') && h < 12) h += 12;
  if ((*s == 'a' || *s == 'A') && h == 12) h = 0;
  return h > 23 || m > 59 ? -1 : h * 60 + m;
}
static void minute_text(int m, char *b, int cap) { snprintf(b, (size_t)cap, "%02d:%02d", m / 60, m % 60); }
static const char *wd2_of(int w);
static void when_text(DnTime t, char *b, int cap)
{
  DnTm tm;
  dn_time_split(t, dp_tzoff(), &tm);
  snprintf(b, (size_t)cap, "%s %d.%d.%04d %02d:%02d", tr(wd2_of(dn_wday(dn_local_day(t, dp_tzoff())))),
           tm.day, tm.month, tm.year, tm.hour, tm.min);
}
static const char *const wd2[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static void cat_to(char *b, const char *s, size_t cap) { size_t n = strlen(b); if (n < cap) cs_strlcpy(b + n, s, cap - n); }
static int has_word(const char *hay, const char *w)
{
  size_t n = strlen(w);
  const char *p;
  if (!n) return 0;
  for (p = hay; *p; p++) if (!strncmp(p, w, n)) return 1;
  return 0;
}
static int has_fold(const char *hay, const char *w)
{
  size_t n = strlen(w), i;
  const char *p;
  for (p = hay; *p; p++) {
    for (i = 0; i < n && p[i]; i++) { char a = p[i], b = w[i]; if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; if (a != b) break; }
    if (i == n) return 1;
  }
  return n == 0;
}
static const char *wd2_of(int w) { return wd2[w >= 0 && w < 7 ? w : 0]; }
static int bad(const char *english) { cs_ask("_OK", "%s", tr(english)); return 0; }

/* ---------------------------------------------------------------- the appointment window */
static const char *const showas[] = { "Free", "Tentative", "Busy", "Out of Office", "Working Elsewhere", NULL };
static const char *const remlab[] = { "None", "0 minutes", "5 minutes", "10 minutes", "15 minutes", "30 minutes", "1 hour", "2 hours", "1 day", "1 week", NULL };
static const int remmin[] = { -1, 0, 5, 10, 15, 30, 60, 120, 1440, 10080 };
static const char *const implab[] = { "Low", "Normal", "High", NULL };
static int imp_index(int imp) { return imp == DN_IMP_LOW ? 0 : imp == DN_IMP_HIGH ? 2 : 1; }
static int imp_of(int i) { return i == 0 ? DN_IMP_LOW : i == 2 ? DN_IMP_HIGH : DN_IMP_NORMAL; }
static int rem_index(int m) { int i, best = 0; for (i = 0; i < 10; i++) if (remmin[i] == m) return i; for (i = 1; i < 10; i++) if (remmin[i] <= m) best = i; return m < 0 ? 0 : best; }

static struct {
  Object *subj, *loc, *sday, *stime, *eday, *etime, *allday, *zone, *rec, *att, *show, *rem, *cal, *cats, *priv, *imp, *notes;
  PimEventForm *f;
  u32 calids[16]; int ncal;
} ew;
static void rec_label(void)
{
  static char b[200];
  long day; int m;
  DnTime t;
  day = text_day(str_of(ew.sday)); m = text_minute(str_of(ew.stime));
  t = day != PIM_NODAY ? pim_zone_time(ew.f->zone, day, m < 0 ? 0 : m) : ew.f->start;
  pim_recur_text(&ew.f->recur, t, b, sizeof b);
  set(ew.rec, MUIA_Text_Contents, (ULONG)b);
}
static void put_times(void)
{
  char b[24];
  long d; int m;
  pim_zone_split(ew.f->zone, ew.f->start, &d, &m);
  day_text(d, b, sizeof b); set(ew.sday, MUIA_String_Contents, (ULONG)b);
  minute_text(m, b, sizeof b); set(ew.stime, MUIA_String_Contents, (ULONG)b);
  pim_zone_split(ew.f->zone, ew.f->allday ? ew.f->end - 1 : ew.f->end, &d, &m);
  day_text(d, b, sizeof b); set(ew.eday, MUIA_String_Contents, (ULONG)b);
  minute_text(m, b, sizeof b); set(ew.etime, MUIA_String_Contents, (ULONG)b);
}
/* the gadgets into the form; 0 (and a word to the user) when a time can't be read */
static int read_event(PimEventForm *f, int quiet)
{
  long sd = text_day(str_of(ew.sday)), ed = text_day(str_of(ew.eday));
  int sm = text_minute(str_of(ew.stime)), em = text_minute(str_of(ew.etime));
  get_u8(ew.subj, f->title, sizeof f->title);
  get_u8(ew.loc, f->location, sizeof f->location);
  get_u8(ew.notes, f->notes, sizeof f->notes);
  get_u8(ew.cats, f->categories, sizeof f->categories);
  if (ew.att) get_u8(ew.att, f->attendees, sizeof f->attendees);
  f->allday = (int)cs_get(ew.allday, MUIA_Selected);
  f->busy = (int)cs_get(ew.show, MUIA_Cycle_Active);
  f->reminder = remmin[cs_get(ew.rem, MUIA_Cycle_Active)];
  f->isprivate = (int)cs_get(ew.priv, MUIA_Selected);
  f->importance = imp_of((int)cs_get(ew.imp, MUIA_Cycle_Active));
  if (ew.cal && ew.ncal) f->calendar = ew.calids[cs_get(ew.cal, MUIA_Cycle_Active)];
  if (!f->organizer) return 1;
  if (sd == PIM_NODAY || sd < -50000) return quiet ? 0 : bad("That isn't a day Dispatch can read: write it as 2026-11-20 or 20.11.2026.");
  if (ed == PIM_NODAY || ed < -50000) ed = sd;
  if (f->allday) {
    f->start = (DnTime)(sd * 86400L - dp_tzoff() * 60L);
    f->end = (DnTime)((ed + 1) * 86400L - dp_tzoff() * 60L);
    if (f->end <= f->start) f->end = f->start + 86400;
  } else {
    if (sm < 0 || em < 0) return quiet ? 0 : bad("Write the times as 14:30.");
    f->start = pim_zone_time(f->zone, sd, sm);
    f->end = pim_zone_time(f->zone, ed, em);
    if (f->end < f->start) return quiet ? 0 : bad("The end is before the start.");
  }
  return 1;
}
static void event_each(ULONG id)
{
  PimEventForm *f = ew.f;
  switch (id) {
  case W_ALLDAY: {
    int on = (int)cs_get(ew.allday, MUIA_Selected);
    set(ew.stime, MUIA_Disabled, on); set(ew.etime, MUIA_Disabled, on);
    break;
  }
  case W_RECUR:
    if (read_event(f, 1) || 1) { if (pw_recurrence(&f->recur, f->start)) rec_label(); }
    break;
  case W_ZONE: {
    char z[48];
    PimEventForm g = *f;
    if (!read_event(&g, 1)) g = *f;
    cs_strlcpy(z, f->zone, sizeof z);
    if (pw_zone(z, sizeof z)) {
      /* the same instants, shown in the new zone */
      f->start = g.start; f->end = g.end;
      cs_strlcpy(f->zone, z, sizeof f->zone);
      put_times();
      { char b[60]; l1(z[0] ? z : tr("This computer's time"), b, sizeof b); set(ew.zone, MUIA_Text_Contents, (ULONG)b); }
    }
    break;
  }
  case W_CATS: {
    char c[200];
    cs_strlcpy(c, str_of(ew.cats), sizeof c);
    if (pw_categories(c, sizeof c)) set(ew.cats, MUIA_String_Contents, (ULONG)c);
    break;
  }
  case W_BOOK: {
    char to[1000], cc[600] = "", bcc[600] = "";
    cs_strlcpy(to, str_of(ew.att), sizeof to);
    if (pw_address_book(to, cc, bcc, sizeof to)) {
      if (cc[0]) { if (to[0]) cat_to(to, "; ", sizeof to); cat_to(to, cc, sizeof to); }
      set(ew.att, MUIA_String_Contents, (ULONG)to);
    }
    break;
  }
  case W_FIND: {
    PimEventForm g = *f;
    if (!read_event(&g, 0)) break;
    if (pw_find_time(&g)) { f->start = g.start; f->end = g.end; f->allday = 0; set(ew.allday, MUIA_Selected, FALSE); put_times(); }
    break;
  }
  }
}
int pw_event(PimEventForm *f)
{
  Object *w, *grp, *buttons, *orgline = NULL;
  static const char *calnames[17];
  static char calbuf[16][60];
  char title[200], b[200];
  int meeting = f->attendees[0] != 0 || !f->organizer, r = PW_CANCEL, i, ro = f->readonly, other = !f->organizer;
  ULONG got;
  memset(&ew, 0, sizeof ew);
  ew.f = f;
  if (!f->id) {
    PimCal cl[16];
    int n = pim_calendar_list(ui.store, DN_CAL_EVENTS, cl, 16);
    for (i = 0; i < n; i++) if (!cl[i].readonly) { ew.calids[ew.ncal] = cl[i].id; l1(cl[i].name, calbuf[ew.ncal], sizeof calbuf[0]); calnames[ew.ncal] = calbuf[ew.ncal]; ew.ncal++; }
    calnames[ew.ncal] = NULL;
  }
  l1(f->title, b, 120);
  snprintf(title, sizeof title, "%s - %s", b[0] ? b : tr(meeting ? "Untitled Meeting" : "Untitled Appointment"), tr(meeting ? "Meeting" : "Appointment"));
  if (other) {
    PimAttendee a[1];
    char who[200];
    who[0] = 0;
    if (pim_event_attendees(ui.store, f->id, a, 1) == 1) { char n[100], ad[120]; l1(a[0].name, n, sizeof n); l1(a[0].addr, ad, sizeof ad); snprintf(who, sizeof who, "%s: %s <%s>", tr("Organizer"), n, ad); }
    orgline = TextObject, MUIA_Text_Contents, (ULONG)who, End;
  }
  grp = ColGroup(2),
    Child, CsLabel(tr("Subject:"), 0), Child, ew.subj = str_u8(f->title, 150),
    Child, CsLabel(tr("Location:"), 0), Child, ew.loc = str_u8(f->location, 150),
    Child, CsLabel(tr("Start time:"), 0), Child, HGroup, Child, ew.sday = cs_string("", 12), Child, ew.stime = cs_string("", 8),
      Child, cs_check("All day event", f->allday, &ew.allday), End,
    Child, CsLabel(tr("End time:"), 0), Child, HGroup, Child, ew.eday = cs_string("", 12), Child, ew.etime = cs_string("", 8), Child, HSpace(0), End,
    Child, CsLabel(tr("Time zone:"), 0), Child, HGroup, Child, ew.zone = TextObject, TextFrame, MUIA_Text_Contents, (ULONG)"", End,
      Child, button_id("Time _Zones...", W_ZONE), End,
    Child, CsLabel(tr("Recurrence:"), 0), Child, HGroup, Child, ew.rec = TextObject, TextFrame, MUIA_Text_Contents, (ULONG)"", End,
      Child, button_id("_Recurrence...", W_RECUR), End,
    Child, CsLabel(tr("Attendees:"), 0), Child, HGroup, Child, ew.att = str_u8(f->attendees, 990),
      Child, button_id("_Address Book...", W_BOOK), Child, button_id("_Find a Time...", W_FIND), End,
    Child, CsLabel(tr("Show as:"), 0), Child, HGroup, Child, ew.show = cs_cycle(showas), Child, CsLabel(tr("Reminder:"), 0), Child, ew.rem = cs_cycle(remlab), End,
    Child, CsLabel(tr("Categories:"), 0), Child, HGroup, Child, ew.cats = str_u8(f->categories, 190), Child, button_id("Categori_ze...", W_CATS), End,
    Child, CsLabel(tr("Importance:"), 0), Child, HGroup, Child, ew.imp = cs_cycle(implab), Child, cs_check("Private", f->isprivate, &ew.priv), Child, HSpace(0), End,
    Child, CsLabel(tr("Notes:"), 0), Child, ew.notes = str_u8(f->notes, 990),
  End;
  if (grp && ew.ncal > 1) DoMethod(grp, OM_ADDMEMBER, (ULONG)CsLabel(tr("Calendar:"), 0)), DoMethod(grp, OM_ADDMEMBER, (ULONG)(ew.cal = cs_cycle(calnames)));
  if (other) buttons = HGroup, Child, button_id("_Accept", PW_ACCEPT + 2150), Child, button_id("_Tentative", PW_TENTATIVE + 2150),
      Child, button_id("_Decline", PW_DECLINE + 2150), Child, button_id("_Propose New Time...", PW_PROPOSE + 2150), Child, button_id("Respond with _Email", PW_EMAIL + 2150), End;
  else buttons = HGroup, Child, meeting ? button_id("_Send", PW_SEND + 2150) : HSpace(0), Child, f->id && !ro ? button_id("_Delete", PW_DELETE + 2150) : HSpace(0),
      Child, HSpace(0), End;
  w = cs_dialog_window(title, VGroup, Child, buttons, Child, grp,
        Child, orgline ? orgline : (Object *)note(ro ? "This calendar is only read here: Copy to My Calendar to change the appointment." :
                                                  f->occ ? "You are changing this occurrence only; Edit Series changes them all." :
                                                  "Attendees: the people to invite, separated by semicolons; Send mails them the invitation."),
      End, ro ? "_Close" : "_Save & Close");
  if (!w) return PW_CANCEL;
  set(ew.show, MUIA_Cycle_Active, f->busy);
  set(ew.rem, MUIA_Cycle_Active, rem_index(f->reminder));
  set(ew.imp, MUIA_Cycle_Active, imp_index(f->importance));
  put_times();
  { char z[60]; l1(f->zone[0] ? f->zone : tr("This computer's time"), z, sizeof z); set(ew.zone, MUIA_Text_Contents, (ULONG)z); }
  rec_label();
  if (f->allday) { set(ew.stime, MUIA_Disabled, TRUE); set(ew.etime, MUIA_Disabled, TRUE); }
  if (other || ro || (f->occ && f->recurring)) { /* an occurrence has no recurrence of its own; someone else's meeting keeps its times */ }
  if (other || ro) {
    Object *o[] = { ew.subj, ew.loc, ew.sday, ew.stime, ew.eday, ew.etime, ew.allday, ew.att, ew.notes };
    for (i = 0; i < 9; i++) set(o[i], MUIA_Disabled, TRUE);
  }
  if (f->occ && f->recurring) set(ew.rec, MUIA_Disabled, TRUE);
  DoMethod(ew.allday, MUIM_Notify, MUIA_Selected, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, W_ALLDAY);
  set(w, MUIA_Window_ActiveObject, (ULONG)ew.subj);
  {
    static const ULONG ends[] = { CS_ID_OK, PW_SEND + 2150, PW_DELETE + 2150, PW_ACCEPT + 2150, PW_TENTATIVE + 2150, PW_DECLINE + 2150, PW_PROPOSE + 2150, PW_EMAIL + 2150, 0 };
    for (;;) {
      got = cs_run_modal(w, ends, event_each);
      if (got == CS_ID_OK && ro) { r = PW_CANCEL; break; }
      if (got == CS_ID_OK || got == PW_SEND + 2150) {
        if (!read_event(f, 0)) continue;
        if (!f->title[0] && f->organizer) { cs_strlcpy(f->title, tr(meeting ? "Untitled Meeting" : "Untitled Appointment"), sizeof f->title); to_u8(f->title, f->title, sizeof f->title); }
        if (got == PW_SEND + 2150 && !strchr(f->attendees, '@')) { bad("Add the people to invite: their addresses go in Attendees."); continue; }
        r = got == CS_ID_OK ? PW_SAVE : PW_SEND;
        break;
      }
      if (got >= PW_DELETE + 2150 && got <= PW_EMAIL + 2150) { read_event(f, 1); r = (int)(got - 2150); break; }
      r = PW_CANCEL;
      break;
    }
  }
  MUI_DisposeObject(w);
  return r;
}

/* ---------------------------------------------------------------- recurrence */
static struct { Object *kind, *every, *days[7], *end, *count, *until; } rw;
static const char *const reckinds[] = { "Does not repeat", "Daily", "Every weekday", "Weekly", "Monthly (the same day)", "Monthly (the same weekday)", "Yearly", NULL };
static const char *const endkinds[] = { "No end date", "End after (times)", "End by (day)", NULL };
int pw_recurrence(PimRecur *r, DnTime start)
{
  Object *w;
  char b[24], c[16];
  int i, kind = r->kind == PIM_RECUR_OTHER ? -1 : r->kind, ok = 0;
  long day = dn_local_day(start, dp_tzoff());
  memset(&rw, 0, sizeof rw);
  if (kind < 0) {
    char msg[300], rl[200];
    l1(r->rule, rl, sizeof rl);
    snprintf(msg, sizeof msg, tr("This event repeats by a rule the window can't show (%s). Replace it?"), rl);
    if (cs_ask("_Replace|_Cancel", "%s", msg) != 1) return 0;
    kind = PIM_RECUR_WEEKLY;
  }
  snprintf(b, sizeof b, "%d", r->interval > 0 ? r->interval : 1);
  snprintf(c, sizeof c, "%ld", r->count > 0 ? r->count : 10L);
  w = cs_dialog_window("Appointment Recurrence", VGroup,
    Child, ColGroup(2),
      Child, CsLabel(tr("Repeats:"), 0), Child, rw.kind = cs_cycle(reckinds),
      Child, CsLabel(tr("Every (days, weeks, months, years):"), 0), Child, rw.every = cs_string(b, 3),
    End,
    Child, CsTitle(tr("On (weekly)")),
    Child, HGroup,
      Child, cs_check(wd2[1], 0, &rw.days[1]), Child, cs_check(wd2[2], 0, &rw.days[2]), Child, cs_check(wd2[3], 0, &rw.days[3]),
      Child, cs_check(wd2[4], 0, &rw.days[4]), Child, cs_check(wd2[5], 0, &rw.days[5]), Child, cs_check(wd2[6], 0, &rw.days[6]),
      Child, cs_check(wd2[0], 0, &rw.days[0]),
    End,
    Child, CsTitle(tr("Range of recurrence")),
    Child, ColGroup(2),
      Child, CsLabel(tr("Ends:"), 0), Child, rw.end = cs_cycle(endkinds),
      Child, CsLabel(tr("Times:"), 0), Child, rw.count = cs_string(c, 5),
      Child, CsLabel(tr("Last day:"), 0), Child, rw.until = cs_string("", 12),
    End,
  End, NULL);
  if (!w) return 0;
  set(rw.kind, MUIA_Cycle_Active, kind);
  set(rw.every, MUIA_String_Accept, (ULONG)"0123456789");
  set(rw.count, MUIA_String_Accept, (ULONG)"0123456789");
  for (i = 0; i < 7; i++) set(rw.days[i], MUIA_Selected, (r->weekdays ? r->weekdays : 1u << dn_wday(day)) & (1u << i) ? TRUE : FALSE);
  set(rw.end, MUIA_Cycle_Active, r->count > 0 ? 1 : r->until != PIM_NODAY ? 2 : 0);
  day_text(r->until != PIM_NODAY ? r->until : day + 90, b, sizeof b);
  set(rw.until, MUIA_String_Contents, (ULONG)b);
  while (cs_run_modal(w, ends_ok, NULL) == CS_ID_OK) {
    PimRecur n;
    int e = (int)cs_get(rw.end, MUIA_Cycle_Active);
    memset(&n, 0, sizeof n);
    n.kind = (int)cs_get(rw.kind, MUIA_Cycle_Active);
    n.interval = atoi(str_of(rw.every));
    if (n.interval < 1) n.interval = 1;
    if (n.interval > 99) n.interval = 99;
    for (i = 0; i < 7; i++) if (cs_get(rw.days[i], MUIA_Selected)) n.weekdays |= 1u << i;
    n.until = PIM_NODAY;
    if (e == 1) { n.count = atol(str_of(rw.count)); if (n.count < 1) { bad("How many times? Write a number from 1."); continue; } }
    if (e == 2) { n.until = text_day(str_of(rw.until)); if (n.until == PIM_NODAY || n.until < day) { bad("The last day must be a day on or after the start."); continue; } }
    *r = n;
    ok = 1;
    break;
  }
  MUI_DisposeObject(w);
  return ok;
}

/* ---------------------------------------------------------------- Find a Time, zones, categories */
int pw_find_time(PimEventForm *f)
{
  static DnTime t[40];
  Object *w, *list, *lv;
  char who[300], msg[400], row[80];
  int n, i, ok = 0;
  long day = dn_local_day(f->start, dp_tzoff());
  if (day < dn_local_day(dp_now(), dp_tzoff())) day = dn_local_day(dp_now(), dp_tzoff());
  cs_job_begin("Find a Time");
  n = pim_find_time(ui.store, f, day, 7, t, 40, who, sizeof who);
  cs_job_end();
  if (!n) return bad("No free time was found in the next seven days between 8:00 and 18:00.");
  {
    char wl[300];
    l1(who, wl, sizeof wl);
    if (wl[0]) snprintf(msg, sizeof msg, tr("Free for you and for %s (the others' time is not known):"), wl);
    else cs_strlcpy(msg, tr("Free in your calendar (the attendees' time is known only from free/busy files they sent):"), sizeof msg);
  }
  w = cs_dialog_window("Find a Time", VGroup, Child, CsLabel(msg, MUIO_Label_LeftAligned), Child, lv = list_object(&list, "\n\n\n\n\n\n\n\n\n\n"), End, "_Use This Time");
  if (!w) return 0;
  for (i = 0; i < n; i++) { when_text(t[i], row, sizeof row); list_add(list, row); }
  set(list, MUIA_List_Active, 0);
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CS_ID_OK);
  if (cs_run_modal(w, ends_ok, NULL) == CS_ID_OK && (i = (int)list_active(list)) >= 0 && i < n) {
    DnTime len = f->end > f->start ? f->end - f->start : 1800;
    f->start = t[i]; f->end = t[i] + len;
    ok = 1;
  }
  MUI_DisposeObject(w);
  return ok;
}
static Object *zlist, *zfilter;
static int zmap[700], nz;
static void zone_fill(void)
{
  int i, n = pim_zone_count();
  char f[60];
  cs_strlcpy(f, str_of(zfilter), sizeof f);
  DoMethod(zlist, MUIM_List_Clear);
  nz = 0;
  set(zlist, MUIA_List_Quiet, TRUE);
  if (!f[0]) { list_add(zlist, tr("This computer's time")); zmap[nz++] = -1; }
  for (i = 0; i < n && nz < 700; i++) {
    const char *z = pim_zone_name(i);
    if (f[0] && !has_fold(z, f)) continue;
    list_add(zlist, z);
    zmap[nz++] = i;
  }
  set(zlist, MUIA_List_Quiet, FALSE);
}
static void zone_each(ULONG id) { if (id == W_FILTER) zone_fill(); }
int pw_zone(char *zone, int cap)
{
  Object *w, *lv;
  int ok = 0, i;
  w = cs_dialog_window("Time Zones", VGroup,
    Child, HGroup, Child, CsLabel(tr("Find:"), 0), Child, zfilter = cs_string("", 40), End,
    Child, lv = list_object(&zlist, "\n\n\n\n\n\n\n\n\n\n\n\n"),
    Child, note("The appointment's times are kept in the zone chosen, so they stay right when the clocks change there."),
  End, NULL);
  if (!w) return 0;
  zone_fill();
  for (i = 0; i < nz; i++) if ((zmap[i] < 0 && !zone[0]) || (zmap[i] >= 0 && !strcmp(pim_zone_name(zmap[i]), zone))) { set(zlist, MUIA_List_Active, i); break; }
  DoMethod(zfilter, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, W_FILTER);
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CS_ID_OK);
  set(w, MUIA_Window_ActiveObject, (ULONG)zfilter);
  if (cs_run_modal(w, ends_ok, zone_each) == CS_ID_OK && (i = (int)list_active(zlist)) >= 0 && i < nz) {
    cs_strlcpy(zone, zmap[i] < 0 ? "" : pim_zone_name(zmap[i]), (size_t)cap);
    ok = 1;
  }
  MUI_DisposeObject(w);
  return ok;
}
static Object *clist, *cstr;
static void cats_each(ULONG id)
{
  LONG a = list_active(clist), k = 0, i;
  char b[200];
  if (id != W_ADD && id != W_LIST) return;
  for (i = 0; i < DN_MAX_CATS; i++) if (ui.store->cat[i].name) {
    if (k++ == a) {
      char n[60];
      l1(ui.store->cat[i].name, n, sizeof n);
      cs_strlcpy(b, str_of(cstr), sizeof b);
      if (has_word(b, n)) return;
      if (b[0]) cat_to(b, ", ", sizeof b);
      cat_to(b, n, sizeof b);
      set(cstr, MUIA_String_Contents, (ULONG)b);
      return;
    }
  }
}
int pw_categories(char *cats, int cap)
{
  Object *w, *lv;
  int i, ok = 0;
  w = cs_dialog_window("Color Categories", VGroup,
    Child, HGroup, Child, lv = list_object(&clist, "\n\n\n\n\n\n\n"), Child, VGroup, MUIA_Weight, 0, Child, button_id("_Add", W_ADD), Child, VSpace(0), End, End,
    Child, ColGroup(2), Child, CsLabel(tr("Categories:"), 0), Child, cstr = cs_string(cats, cap - 1), End,
  End, NULL);
  if (!w) return 0;
  for (i = 0; i < DN_MAX_CATS; i++) if (ui.store->cat[i].name) { char n[60]; l1(ui.store->cat[i].name, n, sizeof n); list_add(clist, n); }
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, W_LIST);
  if (cs_run_modal(w, ends_ok, cats_each) == CS_ID_OK) { cs_strlcpy(cats, str_of(cstr), (size_t)cap); ok = 1; }
  MUI_DisposeObject(w);
  return ok;
}
void pw_tracking(u32 id)
{
  static const char *const roles[] = { "Required", "Optional", "Organizer", "For information" };
  static const char *const resp[] = { "None", "Accepted", "Declined", "Tentative", "Delegated", "Completed", "In Process" };
  PimAttendee a[40];
  Object *w, *list;
  int n = pim_event_attendees(ui.store, id, a, 40), i;
  if (!n) { bad("No one is invited to this appointment."); return; }
  w = cs_dialog_window("Tracking", VGroup, Child, CsLabel(tr("Name, attendance and response:"), MUIO_Label_LeftAligned), Child, list_object(&list, "\n\n\n\n\n\n\n\n"), Child, width_of(), End, NULL);
  if (!w) return;
  for (i = 0; i < n; i++) {
    char row[300], nm[100], ad[120];
    l1(a[i].name, nm, sizeof nm); l1(a[i].addr, ad, sizeof ad);
    snprintf(row, sizeof row, "%s%s%s%s  -  %s, %s", nm, nm[0] ? " <" : "", ad, nm[0] ? ">" : "", tr(roles[a[i].role >= 0 && a[i].role < 4 ? a[i].role : 0]),
             tr(resp[a[i].response >= 0 && a[i].response < 7 ? a[i].response : 0]));
    list_add(list, row);
  }
  cs_run_modal(w, ends_ok, NULL);
  MUI_DisposeObject(w);
}

/* ---------------------------------------------------------------- contacts */
int pw_contact(PimContactForm *f)
{
  Object *w, *name, *comp, *job, *em[3], *ph[4], *adr, *web, *bday, *cats, *notes, *fav, *mem = NULL;
  char title[200], b[120];
  int ok = 0, i;
  l1(f->name, b, sizeof b);
  snprintf(title, sizeof title, "%s - %s", b[0] ? b : tr(f->group ? "Untitled Group" : "Untitled Contact"), tr(f->group ? "Contact Group" : "Contact"));
  day_text(f->birthday, b, sizeof b);
  if (f->group)
    w = cs_dialog_window(title, VGroup, Child, ColGroup(2),
      Child, CsLabel(tr("Name:"), 0), Child, name = str_u8(f->name, 110),
      Child, CsLabel(tr("Members:"), 0), Child, HGroup, Child, mem = str_u8(f->members, 990), Child, button_id("_Address Book...", W_BOOK), End,
      Child, CsLabel(tr("Notes:"), 0), Child, notes = str_u8(f->notes, 990), End,
      Child, note("Members: names or addresses separated by semicolons; a contact's details come from the contact."), End, "_Save & Close");
  else
    w = cs_dialog_window(title, VGroup, Child, ColGroup(4),
      Child, CsLabel(tr("Full name:"), 0), Child, name = str_u8(f->name, 110), Child, CsLabel(tr("Company:"), 0), Child, comp = str_u8(f->company, 110),
      Child, CsLabel(tr("Job title:"), 0), Child, job = str_u8(f->jobtitle, 110), Child, CsLabel(tr("Birthday:"), 0), Child, bday = cs_string(b, 12),
      Child, CsLabel(tr("Email:"), 0), Child, em[0] = str_u8(f->email[0], 110), Child, CsLabel(tr("Business:"), 0), Child, ph[0] = str_u8(f->phone[0], 40),
      Child, CsLabel(tr("Email 2:"), 0), Child, em[1] = str_u8(f->email[1], 110), Child, CsLabel(tr("Home:"), 0), Child, ph[1] = str_u8(f->phone[1], 40),
      Child, CsLabel(tr("Email 3:"), 0), Child, em[2] = str_u8(f->email[2], 110), Child, CsLabel(tr("Mobile:"), 0), Child, ph[2] = str_u8(f->phone[2], 40),
      Child, CsLabel(tr("Web page:"), 0), Child, web = str_u8(f->web, 150), Child, CsLabel(tr("Fax:"), 0), Child, ph[3] = str_u8(f->phone[3], 40),
      End,
      Child, ColGroup(2),
      Child, CsLabel(tr("Address:"), 0), Child, adr = str_u8(f->address, 230),
      Child, CsLabel(tr("Categories:"), 0), Child, HGroup, Child, cats = str_u8(f->categories, 190), Child, button_id("Categori_ze...", W_CATS), End,
      Child, CsLabel(tr("Notes:"), 0), Child, notes = str_u8(f->notes, 990),
      End,
      Child, cs_check("Favorite", f->favorite, &fav), End, "_Save & Close");
  if (!w) return 0;
  set(w, MUIA_Window_ActiveObject, (ULONG)name);
  {
    static const ULONG ends[] = { CS_ID_OK, W_BOOK, W_CATS, 0 };
    ULONG r;
    for (;;) {
      r = cs_run_modal(w, ends, NULL);
      if (r == W_BOOK && mem) {
        char to[1000], cc[600] = "", bcc[600] = "";
        cs_strlcpy(to, str_of(mem), sizeof to);
        if (pw_address_book(to, cc, bcc, sizeof to)) set(mem, MUIA_String_Contents, (ULONG)to);
        continue;
      }
      if (r == W_CATS && !f->group) { char c[200]; cs_strlcpy(c, str_of(cats), sizeof c); if (pw_categories(c, sizeof c)) set(cats, MUIA_String_Contents, (ULONG)c); continue; }
      if (r != CS_ID_OK) break;
      get_u8(name, f->name, sizeof f->name);
      get_u8(notes, f->notes, sizeof f->notes);
      if (f->group) {
        get_u8(mem, f->members, sizeof f->members);
        if (!f->name[0]) { bad("Give the group a name."); continue; }
      } else {
        get_u8(comp, f->company, sizeof f->company); get_u8(job, f->jobtitle, sizeof f->jobtitle);
        for (i = 0; i < 3; i++) get_u8(em[i], f->email[i], sizeof f->email[i]);
        for (i = 0; i < 4; i++) get_u8(ph[i], f->phone[i], sizeof f->phone[i]);
        get_u8(adr, f->address, sizeof f->address); get_u8(web, f->web, sizeof f->web); get_u8(cats, f->categories, sizeof f->categories);
        f->favorite = (int)cs_get(fav, MUIA_Selected);
        f->birthday = text_day(str_of(bday));
        if (f->birthday < -50000) f->birthday = PIM_NODAY;
        for (i = 0; i < 3; i++) if (f->email[i][0] && !strchr(f->email[i], '@')) break;
        if (i < 3) { bad("An e-mail address has an @ in it: someone@example.com."); continue; }
        if (!f->name[0] && !f->email[0][0] && !f->company[0]) { bad("Give the contact a name or an address."); continue; }
        if (!f->name[0]) cs_strlcpy(f->name, f->company[0] ? f->company : f->email[0], sizeof f->name);
      }
      ok = 1;
      break;
    }
  }
  MUI_DisposeObject(w);
  return ok;
}

/* ---------------------------------------------------------------- tasks */
int pw_task(PimTaskForm *f)
{
  static const char *const status[] = { "Not Started", "In Progress", "Completed", "Deferred", NULL };
  Object *w, *subj, *sday, *dday, *st, *pct, *imp, *rem, *rday, *rtime, *rec, *cats, *notes;
  char title[200], b[120], s1[16], s2[16], s3[16], s4[8], p[8];
  int ok = 0;
  l1(f->title, b, sizeof b);
  snprintf(title, sizeof title, "%s - %s", b[0] ? b : tr("Untitled Task"), tr("Task"));
  day_text(f->start, s1, sizeof s1); day_text(f->due, s2, sizeof s2);
  if (f->remind) { long d; int m; pim_zone_split("", f->remind, &d, &m); day_text(d, s3, sizeof s3); minute_text(m, s4, sizeof s4); }
  else { day_text(f->due != PIM_NODAY ? f->due : dn_local_day(dp_now(), dp_tzoff()), s3, sizeof s3); cs_strlcpy(s4, "08:00", sizeof s4); }
  snprintf(p, sizeof p, "%d", f->percent);
  w = cs_dialog_window(title, VGroup, Child, ColGroup(2),
    Child, CsLabel(tr("Subject:"), 0), Child, subj = str_u8(f->title, 150),
    Child, CsLabel(tr("Start date:"), 0), Child, HGroup, Child, sday = cs_string(s1, 12), Child, CsLabel(tr("Due date:"), 0), Child, dday = cs_string(s2, 12), End,
    Child, CsLabel(tr("Status:"), 0), Child, HGroup, Child, st = cs_cycle(status), Child, CsLabel(tr("% Complete:"), 0), Child, pct = cs_string(p, 3), End,
    Child, CsLabel(tr("Priority:"), 0), Child, imp = cs_cycle(implab),
    Child, CsLabel(tr("Reminder:"), 0), Child, HGroup, Child, cs_check("", f->remind != 0, &rem), Child, rday = cs_string(s3, 12), Child, rtime = cs_string(s4, 8), Child, HSpace(0), End,
    Child, CsLabel(tr("Recurrence:"), 0), Child, HGroup, Child, rec = TextObject, TextFrame, MUIA_Text_Contents, (ULONG)"", End, Child, button_id("_Recurrence...", W_RECUR), End,
    Child, CsLabel(tr("Categories:"), 0), Child, HGroup, Child, cats = str_u8(f->categories, 190), Child, button_id("Categori_ze...", W_CATS), End,
    Child, CsLabel(tr("Notes:"), 0), Child, notes = str_u8(f->notes, 990), End,
    Child, note(f->frommsg ? "This task stands for a flagged message: completing it completes the message's flag." : "Dates as 2026-11-20; leave the due date empty for none."),
  End, "_Save & Close");
  if (!w) return 0;
  set(st, MUIA_Cycle_Active, f->status); set(imp, MUIA_Cycle_Active, imp_index(f->importance));
  set(pct, MUIA_String_Accept, (ULONG)"0123456789");
  {
    char t[200];
    pim_recur_text(&f->recur, (DnTime)((f->due != PIM_NODAY ? f->due : f->start != PIM_NODAY ? f->start : dn_local_day(dp_now(), dp_tzoff())) * 86400L - dp_tzoff() * 60L + 43200L), t, sizeof t);
    set(rec, MUIA_Text_Contents, (ULONG)t);
  }
  set(w, MUIA_Window_ActiveObject, (ULONG)subj);
  for (;;) {
    static const ULONG tends[] = { CS_ID_OK, W_RECUR, W_CATS, 0 };
    ULONG r = cs_run_modal(w, tends, NULL);
    if (r == W_RECUR) {
      long d = text_day(str_of(dday));
      if (d == PIM_NODAY) d = text_day(str_of(sday));
      if (d == PIM_NODAY) d = dn_local_day(dp_now(), dp_tzoff());
      if (pw_recurrence(&f->recur, (DnTime)(d * 86400L - dp_tzoff() * 60L + 43200L))) { char t[200]; pim_recur_text(&f->recur, (DnTime)(d * 86400L - dp_tzoff() * 60L + 43200L), t, sizeof t); set(rec, MUIA_Text_Contents, (ULONG)t); }
      continue;
    }
    if (r == W_CATS) { char c[200]; cs_strlcpy(c, str_of(cats), sizeof c); if (pw_categories(c, sizeof c)) set(cats, MUIA_String_Contents, (ULONG)c); continue; }
    if (r != CS_ID_OK) break;
    get_u8(subj, f->title, sizeof f->title);
    if (!f->title[0]) { bad("Give the task a subject."); continue; }
    get_u8(notes, f->notes, sizeof f->notes); get_u8(cats, f->categories, sizeof f->categories);
    f->start = text_day(str_of(sday)); f->due = text_day(str_of(dday));
    if (f->start < -50000) { if (str_of(sday)[0]) { bad("That isn't a day Dispatch can read: write it as 2026-11-20 or 20.11.2026."); continue; } f->start = PIM_NODAY; }
    if (f->due < -50000) { if (str_of(dday)[0]) { bad("That isn't a day Dispatch can read: write it as 2026-11-20 or 20.11.2026."); continue; } f->due = PIM_NODAY; }
    f->status = (int)cs_get(st, MUIA_Cycle_Active);
    f->percent = atoi(str_of(pct)); if (f->percent > 100) f->percent = 100;
    if (f->status == PIM_TS_COMPLETED) f->percent = 100;
    f->importance = imp_of((int)cs_get(imp, MUIA_Cycle_Active));
    if (cs_get(rem, MUIA_Selected)) {
      long d = text_day(str_of(rday));
      int m = text_minute(str_of(rtime));
      if (d < -50000 || m < 0) { bad("Write the reminder's day as 2026-11-20 and its time as 8:00."); continue; }
      f->remind = pim_zone_time("", d, m);
    } else f->remind = 0;
    ok = 1;
    break;
  }
  MUI_DisposeObject(w);
  return ok;
}

/* ---------------------------------------------------------------- the Reminders window */
#define NREM 40
static PimReminder rems[NREM];
static int nrems;
static Object *rlist, *rsnooze;
static void rem_fill(void)
{
  DnTime now = dp_now();
  int i;
  nrems = pim_reminders(ui.store, 0, now, rems, NREM);
  nrems += pim_mail_reminders(ui.store, now, rems + nrems, NREM - nrems);
  DoMethod(rlist, MUIM_List_Clear);
  for (i = 0; i < nrems; i++) {
    char row[300], t[160], w[60];
    long mins = rems[i].start > now ? (long)(rems[i].start - now + 59) / 60 : -(long)((now - rems[i].start) / 60);
    l1(rems[i].title, t, sizeof t);
    if (rems[i].kind == PIM_REM_MAIL) snprintf(w, sizeof w, "%s", tr("Follow up"));
    else if (mins > 0 && mins < 120) snprintf(w, sizeof w, tr("in %ld minutes"), mins);
    else if (mins >= 120) when_text(rems[i].start, w, sizeof w);
    else if (mins > -60) snprintf(w, sizeof w, tr("%ld minutes overdue"), -mins);
    else when_text(rems[i].start, w, sizeof w);
    snprintf(row, sizeof row, "%s  -  %s  (%s)", t, w, tr(rems[i].kind == PIM_REM_EVENT ? "Appointment" : rems[i].kind == PIM_REM_TASK ? "Task" : "Message"));
    list_add(rlist, row);
  }
  if (nrems) set(rlist, MUIA_List_Active, 0);
}
static void rem_done(PimReminder *r, DnTime until)
{
  if (r->kind == PIM_REM_MAIL) {
    DnFolder *f = dn_folder_get(ui.store, r->folder);
    if (!f) return;
    if (until) dn_msg_set_due(ui.store, f, r->msg, until);
    else mc_flags(ui.store, f, r->msg, 0, MF_REMINDER);
    return;
  }
  if (until) pim_reminder_snooze(ui.store, r, until);
  else pim_reminder_dismiss(ui.store, r, dp_now());
}
static int rem_changed;
static void rem_each(ULONG id)
{
  static const long snz[] = { 5, 10, 15, 30, 60, 120, 240, 1440, 10080 };
  LONG a = list_active(rlist);
  int i;
  if (id == W_DISMISSALL) { for (i = 0; i < nrems; i++) rem_done(&rems[i], 0); rem_changed = 1; rem_fill(); }
  if (id == W_DISMISSALL || id == W_DISMISS || id == W_SNOOZE) {
    if (id != W_DISMISSALL && a >= 0 && a < nrems) { if (id == W_DISMISS) rem_done(&rems[a], 0); else rem_done(&rems[a], dp_now() + (DnTime)snz[cs_get(rsnooze, MUIA_Cycle_Active)] * 60); rem_changed = 1; rem_fill(); }
    if (!nrems) DoMethod(app, MUIM_Application_ReturnID, CS_ID_OK);      /* nothing left: the window goes */
    return;
  }
  if (a < 0 || a >= nrems) return;
}
static PimReminder rem_open;
int pw_reminders(void)
{
  static const char *const snzlab[] = { "5 minutes", "10 minutes", "15 minutes", "30 minutes", "1 hour", "2 hours", "4 hours", "1 day", "1 week", NULL };
  static const ULONG ends[] = { CS_ID_OK, W_OPEN, 0 };
  Object *w, *lv;
  ULONG r;
  rem_changed = 0;
  w = cs_dialog_window("Reminders", VGroup,
    Child, lv = list_object(&rlist, "\n\n\n\n\n\n\n"), Child, width_of(),
    Child, HGroup, Child, button_id("_Dismiss All", W_DISMISSALL), Child, HSpace(0), Child, button_id("_Open Item", W_OPEN), Child, button_id("D_ismiss", W_DISMISS), End,
    Child, HGroup, Child, CsLabel(tr("Click Snooze to be reminded again in:"), 0), Child, rsnooze = cs_cycle(snzlab), Child, button_id("_Snooze", W_SNOOZE), End,
  End, "_Close");
  if (!w) return 0;
  rem_fill();
  set(rsnooze, MUIA_Cycle_Active, 0);
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, W_OPEN);
  r = cs_run_modal(w, ends, rem_each);
  memset(&rem_open, 0, sizeof rem_open);
  if (r == W_OPEN) { LONG a = list_active(rlist); if (a >= 0 && a < nrems) rem_open = rems[a]; }
  MUI_DisposeObject(w);
  if (rem_open.kind || rem_open.id || rem_open.msg) return 2;
  return rem_changed;
}
const PimReminder *pw_reminder_opened(void) { return &rem_open; }

/* ---------------------------------------------------------------- the Address Book */
static Object *alist, *afind, *ato, *acc, *abcc;
static PimContact acon[200];
static int nacon;
static void book_fill(void)
{
  char f[80], row[300];
  int i;
  to_u8(str_of(afind), f, sizeof f);
  nacon = pim_contacts(ui.store, f, acon, 200);
  DoMethod(alist, MUIM_List_Clear);
  set(alist, MUIA_List_Quiet, TRUE);
  for (i = 0; i < nacon; i++) {
    char n[100], e[120], co[100];
    l1(acon[i].name, n, sizeof n); l1(acon[i].email, e, sizeof e); l1(acon[i].company, co, sizeof co);
    if (acon[i].group) snprintf(row, sizeof row, "%s  (%s)", n, tr("Contact group"));
    else snprintf(row, sizeof row, "%s  <%s>%s%s", n, e, co[0] ? "  " : "", co);
    list_add(alist, row);
  }
  set(alist, MUIA_List_Quiet, FALSE);
}
static void book_add(Object *field)
{
  LONG a = list_active(alist);
  char b[1000], who[300];
  if (a < 0 || a >= nacon) return;
  if (acon[a].group) l1(acon[a].name, who, sizeof who);
  else { DnAddr ad; DnBuf t; ad.name = (char *)acon[a].name; ad.addr = (char *)acon[a].email; dn_buf_init(&t); dn_addr_display(&ad, &t); l1(dn_buf_str(&t), who, sizeof who); dn_buf_free(&t); }
  cs_strlcpy(b, str_of(field), sizeof b);
  if (b[0]) cat_to(b, "; ", sizeof b);
  cat_to(b, who, sizeof b);
  set(field, MUIA_String_Contents, (ULONG)b);
}
static void book_each(ULONG id)
{
  if (id == W_FILTER) book_fill();
  else if (id == W_TO || id == W_LIST) book_add(ato);
  else if (id == W_CC) book_add(acc);
  else if (id == W_BCC) book_add(abcc);
}
int pw_address_book(char *to, char *cc, char *bcc, int cap)
{
  Object *w, *lv;
  int ok = 0;
  w = cs_dialog_window("Address Book: Contacts", VGroup,
    Child, HGroup, Child, CsLabel(tr("Search:"), 0), Child, afind = cs_string("", 60), End,
    Child, lv = list_object(&alist, "\n\n\n\n\n\n\n\n\n"), Child, width_of(),
    Child, ColGroup(2),
      Child, button_id("_To ->", W_TO), Child, ato = cs_string(to, cap - 1),
      Child, button_id("_Cc ->", W_CC), Child, acc = cs_string(cc, cap - 1),
      Child, button_id("_Bcc ->", W_BCC), Child, abcc = cs_string(bcc, cap - 1),
    End,
  End, NULL);
  if (!w) return 0;
  book_fill();
  DoMethod(afind, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, W_FILTER);
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, W_LIST);
  set(w, MUIA_Window_ActiveObject, (ULONG)afind);
  if (cs_run_modal(w, ends_ok, book_each) == CS_ID_OK) {
    cs_strlcpy(to, str_of(ato), (size_t)cap); cs_strlcpy(cc, str_of(acc), (size_t)cap); cs_strlcpy(bcc, str_of(abcc), (size_t)cap);
    ok = 1;
  }
  MUI_DisposeObject(w);
  return ok;
}

/* ---------------------------------------------------------------- calendars */
static Object *kl;
static PimCal kcal[24];
static int nkcal;
static void cals_fill(void)
{
  int i;
  LONG a = kl ? list_active(kl) : 0;
  nkcal = pim_calendar_list(ui.store, DN_CAL_EVENTS, kcal, 24);
  DoMethod(kl, MUIM_List_Clear);
  for (i = 0; i < nkcal; i++) {
    char row[200], n[80];
    l1(kcal[i].name, n, sizeof n);
    snprintf(row, sizeof row, "%s %s%s", kcal[i].visible ? "[x]" : "[ ]", n, kcal[i].source ? tr("  (Internet calendar)") : kcal[i].readonly ? tr("  (read-only)") : "");
    list_add(kl, row);
  }
  if (a >= 0 && a < nkcal) set(kl, MUIA_List_Active, a);
}
static void cals_each(ULONG id)
{
  LONG a = list_active(kl);
  if (id == W_NEW) {
    char n[60] = "";
    if (cs_ask_string("Add Calendar", "Name:", n, sizeof n) && n[0]) { char u[120]; to_u8(n, u, sizeof u); pim_calendar_add(ui.store, u, NULL); }
    cals_fill();
    return;
  }
  if (a < 0 || a >= nkcal) return;
  if (id == W_TOGGLE || id == W_LIST) { pim_calendar_show(ui.store, kcal[a].id, !kcal[a].visible); cals_fill(); }
  if (id == W_DELETE) {
    char n[80];
    l1(kcal[a].name, n, sizeof n);
    if (cs_ask("_Delete|_Cancel", "Delete the calendar %s and everything in it?", n) == 1) {
      if (pim_calendar_remove(ui.store, kcal[a].id) == DN_EINVAL) bad("This is your only calendar: it can't be deleted.");
      cals_fill();
    }
  }
}
void pw_calendars(void)
{
  Object *w, *lv;
  w = cs_dialog_window("Show Calendar", HGroup,
    Child, lv = list_object(&kl, "\n\n\n\n\n\n\n"),
    Child, VGroup, MUIA_Weight, 0, Child, button_id("_Show/Hide", W_TOGGLE), Child, button_id("_Add Calendar...", W_NEW), Child, button_id("_Delete", W_DELETE),
      Child, VSpace(0), End,
  End, NULL);
  if (!w) return;
  cals_fill();
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, W_LIST);
  cs_run_modal(w, ends_ok, cals_each);
  MUI_DisposeObject(w);
  kl = NULL;
}
u32 pw_pick_calendar(const char *title, int writable)
{
  PimCal cl[24];
  u32 ids[24];
  Object *w, *list, *lv;
  int n = pim_calendar_list(ui.store, DN_CAL_EVENTS, cl, 24), i, k = 0;
  u32 r = 0;
  w = cs_dialog_window(title, VGroup, Child, lv = list_object(&list, "\n\n\n\n\n\n"), End, NULL);
  if (!w) return 0;
  for (i = 0; i < n; i++) if (!writable || !cl[i].readonly) { char b[80]; l1(cl[i].name, b, sizeof b); list_add(list, b); ids[k++] = cl[i].id; }
  if (k == 1) { MUI_DisposeObject(w); return ids[0]; }
  set(list, MUIA_List_Active, 0);
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CS_ID_OK);
  if (cs_run_modal(w, ends_ok, NULL) == CS_ID_OK && (i = (int)list_active(list)) >= 0 && i < k) r = ids[i];
  MUI_DisposeObject(w);
  return r;
}
int pw_pick_event(const char *title, PimEvent *e, int n)
{
  Object *w, *list, *lv;
  int i, r = -1;
  w = cs_dialog_window(title, VGroup, Child, lv = list_object(&list, "\n\n\n\n\n\n\n\n\n\n"), Child, width_of(), End, "_Open");
  if (!w) return -1;
  for (i = 0; i < n; i++) {
    char row[300], t[160], wtx[60], loc[100];
    l1(e[i].title, t, sizeof t); l1(e[i].location, loc, sizeof loc);
    when_text(e[i].start, wtx, sizeof wtx);
    snprintf(row, sizeof row, "%s  %s%s%s%s", wtx, t, loc[0] ? "  (" : "", loc, loc[0] ? ")" : "");
    list_add(list, row);
  }
  set(list, MUIA_List_Active, 0);
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CS_ID_OK);
  if (cs_run_modal(w, ends_ok, NULL) == CS_ID_OK) r = (int)list_active(list);
  MUI_DisposeObject(w);
  return r >= 0 && r < n ? r : -1;
}

/* ---------------------------------------------------------------- (round 4) the Notes window */
#define NNOTE 60
static PimNote notes_v[NNOTE];
static int nnotes;
static Object *nlist, *ntext;
static u32 note_cur;
static void notes_fill(u32 select)
{
  int i;
  nnotes = pim_notes(ui.store, notes_v, NNOTE);
  set(nlist, MUIA_List_Quiet, TRUE);
  DoMethod(nlist, MUIM_List_Clear);
  for (i = 0; i < nnotes; i++) {
    char row[200], t[120], w[60];
    l1(notes_v[i].title, t, sizeof t);
    when_text(notes_v[i].modified, w, sizeof w);
    snprintf(row, sizeof row, "%s  -  %s", t[0] ? t : tr("(no subject)"), w);
    list_add(nlist, row);
  }
  set(nlist, MUIA_List_Quiet, FALSE);
  for (i = 0; i < nnotes; i++) if (notes_v[i].id == select) { set(nlist, MUIA_List_Active, i); break; }
}
/* the note's text shown with | between its lines (the string gadget has one line) */
static void notes_show(void)
{
  LONG a = list_active(nlist);
  char b[1000];
  size_t i;
  if (a < 0 || a >= nnotes) { note_cur = 0; set(ntext, MUIA_String_Contents, (ULONG)""); return; }
  note_cur = notes_v[a].id;
  l1(notes_v[a].text, b, sizeof b);
  for (i = 0; b[i]; i++) if (b[i] == '\n') b[i] = '|';
  set(ntext, MUIA_String_Contents, (ULONG)b);
}
static void notes_each(ULONG id)
{
  char b[1000], u[2000];
  size_t i;
  if (id == W_LIST) { notes_show(); return; }
  if (id == W_NEW) { note_cur = 0; set(nlist, MUIA_List_Active, MUIV_List_Active_Off); set(ntext, MUIA_String_Contents, (ULONG)""); set(_win(ntext), MUIA_Window_ActiveObject, (ULONG)ntext); return; }
  if (id == W_ADD) {
    u32 got = 0;
    cs_strlcpy(b, str_of(ntext), sizeof b);
    if (!b[0]) return;
    for (i = 0; b[i]; i++) if (b[i] == '|') b[i] = '\n';
    to_u8(b, u, sizeof u);
    if (pim_note_save(ui.store, note_cur, u, &got)) { bad("The note could not be kept."); return; }
    notes_fill(got);
    note_cur = got;
    return;
  }
  if (id == W_DELETE && note_cur) {
    if (cs_ask("_Delete|_Cancel", "%s", tr("Delete this note?")) != 1) return;
    pim_note_delete(ui.store, note_cur);
    note_cur = 0;
    notes_fill(0);
    set(ntext, MUIA_String_Contents, (ULONG)"");
  }
}
void pw_notes(void)
{
  Object *w, *lv;
  note_cur = 0;
  w = cs_dialog_window("Notes", VGroup,
    Child, lv = list_object(&nlist, "\n\n\n\n\n\n\n"), Child, width_of(),
    Child, ColGroup(2), Child, CsLabel(tr("Text of the note:"), 0), Child, ntext = cs_string("", 990), End,
    Child, HGroup, Child, button_id("_New Note", W_NEW), Child, button_id("_Save Note", W_ADD), Child, button_id("De_lete", W_DELETE), Child, HSpace(0), End,
    Child, note("Lines of a note are separated by |. Its first line is its title."),
  End, "_Close");
  if (!w) return;
  notes_fill(0);
  if (nnotes) { set(nlist, MUIA_List_Active, 0); notes_show(); }
  DoMethod(nlist, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, W_LIST);
  cs_run_modal(w, ends_ok, notes_each);
  MUI_DisposeObject(w);
}
