/*
 * pimcmd.c - what the Calendar, People and Tasks commands do, and their states: the Calendar,
 * Appointment and Meeting tabs, People and Tasks, the Home tab's New items, meeting invitations
 * in mail (Accept, Tentative, Decline, Propose New Time, Respond with Email), Reply with Meeting,
 * Add to Tasks, Add Sender to Contacts, the Address Book, the Reminders window (and the timer
 * that opens it when something is due), Internet Calendars, import and export of .ics and .vcf.
 * main.c hands every command to pc_command first and asks pc_state for their states.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "draw.h"
#include "pim.h"
#include "pimwin.h"
#include "pimcmd.h"
#include "../core/dav.h"
#include "proto_ui.h"
#include "net_amiga.h"
#include "cs_dialog.h"
#include "cs_jobs.h"
#include "cs_util.h"
#include "cs_lang.h"
#include "../core/charset.h"
#include "../core/datetime.h"
#include "../core/header.h"
#include "../core/http.h"
#include "../core/tasks.h"
#include "../core/itip.h"

extern DnTime dp_now(void);
extern int dp_tzoff(void);

/* what is selected in the calendar, for the states (read again at every ID_PIMCHG) */
static struct { u32 id; DnTime start; int ok; PimEventForm f; } se;
static int busy_cmd;                 /* a command is running (the timer waits) */

static void refresh(int m) { if (pimv[m]) DoMethod(pimv[m], MUIM_Pim_Refresh); }
void pc_refresh_all(void) { int m; for (m = 1; m < 4; m++) refresh(m); }
static u32 sel(int m) { return pimv[m] ? (u32)cs_get(pimv[m], MUIA_Pim_Selected) : 0; }
static void sel_event_read(void)
{
  u32 id = sel(1);
  DnTime st = pimv[1] ? (DnTime)cs_get(pimv[1], MUIA_Pim_SelStart) : 0;
  se.id = id; se.start = st;
  se.ok = id && !pim_event_get(ui.store, id, st, 0, &se.f);
}
static void select_event(u32 id, DnTime start)
{
  SetAttrs(pimv[1], MUIA_Pim_Selected, id, MUIA_Pim_SelStart, start, TAG_DONE);
  sel_event_read();
  refresh(1);
}
static u32 account(void)
{
  DnAccount *a = dp_account();
  int i;
  if (a && a->kind != DN_ACC_LOCAL) return a->id;
  for (i = 0; i < ui.store->nacc; i++) if (ui.store->acc[i]->kind != DN_ACC_LOCAL) return ui.store->acc[i]->id;
  return a ? a->id : ui.store->nacc ? ui.store->acc[0]->id : 0;
}
static void sent(u32 acc) { if (!prefs.offline && ui_proto_available()) ui_sync_start(ui.store, acc, 1); dp_refresh_folders(); }
static void to_u8(const char *l, char *out, int cap) { DnBuf b; dn_buf_init(&b); dn_latin1_to_utf8(l ? l : "", l ? strlen(l) : 0, &b); cs_strlcpy(out, dn_buf_str(&b), (size_t)cap); dn_buf_free(&b); }
static void l1(const char *u, char *out, int cap) { dp_l1(u, out, cap); }
static int ask_u8(const char *title, const char *label, char *out, int cap)
{
  char b[300];
  l1(out, b, sizeof b);
  if (!cs_ask_string(title, label, b, sizeof b) || !b[0]) return 0;
  to_u8(b, out, cap);
  return 1;
}
/* a file's bytes (at most 4 MB), NULL if it can't be read */
static char *read_file(const char *path, size_t *n)
{
  BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
  char *p = NULL;
  LONG len;
  *n = 0;
  if (!fh) return NULL;
  Seek(fh, 0, OFFSET_END);
  len = Seek(fh, 0, OFFSET_BEGINNING);
  if (len >= 0 && len < 4L * 1024 * 1024 && (p = (char *)dn_alloc((size_t)len + 1))) {
    if (Read(fh, p, len) != len) { dn_free(p); p = NULL; }
    else { p[len] = 0; *n = (size_t)len; }
  }
  Close(fh);
  return p;
}
static int write_file(const char *path, const char *data, size_t n)
{
  BPTR fh = Open((STRPTR)path, MODE_NEWFILE);
  int ok;
  if (!fh) return 0;
  ok = Write(fh, (APTR)data, (LONG)n) == (LONG)n;
  Close(fh);
  return ok;
}
static int save_as(const char *title, const char *name, const DnBuf *b)
{
  char path[256];
  snprintf(path, sizeof path, "RAM:%s", name);
  if (!cs_file_request(1, title, path, sizeof path, NULL)) return 0;
  if (!write_file(path, b->p ? b->p : "", b->n)) { dp_status("%s could not be written.", path); return 0; }
  dp_status("Saved as %s.", path);
  return 1;
}
static void safe_name(const char *utf8, const char *ext, char *out, int cap)
{
  int i;
  l1(utf8 && *utf8 ? utf8 : "Calendar", out, cap - 5);
  for (i = 0; out[i]; i++) if (strchr("/:\\\"*?<>|", out[i])) out[i] = '_';
  cs_strlcpy(out + strlen(out), ext, (size_t)cap - strlen(out));
}

/* ---------------------------------------------------------------- appointments */
/* a new appointment's start: the day and time selected in the calendar, else the next half hour */
static DnTime new_start(int *allday)
{
  long d = pimv[1] ? (long)cs_get(pimv[1], MUIA_Pim_Day) : dn_local_day(dp_now(), dp_tzoff());
  LONG m = pimv[1] && ui.module == 1 ? (LONG)cs_get(pimv[1], MUIA_Pim_SelMinute) : -1;
  DnTime now = dp_now();
  if (ui.module == 1 && m >= 0) return (DnTime)(d * 86400L - dp_tzoff() * 60L + m * 60L);
  if (ui.module == 1 && d != dn_local_day(now, dp_tzoff())) { if (allday && (int)cs_get(pimv[1], MUIA_Pim_View) == DN_VIEW_MONTH) *allday = 1; return (DnTime)(d * 86400L - dp_tzoff() * 60L + 9 * 3600L); }
  now += 1800 - (now + (DnTime)(dp_tzoff() * 60)) % 1800;
  return now;
}
static int invite(u32 id, int what)
{
  DnCompose c;
  u32 acc = account();
  int r;
  dn_compose_init(&c);
  if ((r = pim_event_mail(ui.store, acc, id, what, &c)) || (r = pim_mail_send(ui.store, acc, &c))) {
    dn_compose_free(&c);
    if (r == DN_ENOTFOUND) dp_status("Invitations are mailed from an account with a server: add one in File > Add Account.");
    else dp_status("The invitation could not be made: %s", tr(dn_strerror(r)));
    return r;
  }
  dn_compose_free(&c);
  sent(acc);
  dp_status(what == PIM_MAIL_CANCEL ? "The cancellation is in the Outbox." : "The invitation is in the Outbox.");
  return DN_OK;
}
static void respond_event(u32 id, int answer)
{
  char err[160], comment[300] = "";
  DnTime ns = 0, ne = 0;
  u32 acc = account();
  if (answer == 3) {
    PimEventForm f;
    if (pim_event_get(ui.store, id, 0, 1, &f)) return;
    ns = f.start;
    if (!dlg_date("Propose New Time", &ns)) return;
    ne = ns + (f.end > f.start ? f.end - f.start : 3600);
    ask_u8("Propose New Time", "A note to the organizer (or none):", comment, sizeof comment);
  }
  if (pim_event_respond(ui.store, acc, id, answer, ns, ne, comment, err, sizeof err)) { dp_status("%s", tr(err)); return; }
  sent(acc);
  dp_status(answer == 2 ? "Declined: the organizer is told (the answer waits in the Outbox)." : answer == 3 ? "Your proposal is in the Outbox." :
            "In your calendar; the answer to the organizer waits in the Outbox.");
  if (answer == 2) select_event(0, 0); else sel_event_read();
  refresh(1);
}
static void mail_about(u32 id, int what)
{
  DnCompose c;
  dn_compose_init(&c);
  if (pim_event_mail(ui.store, account(), id, what, &c)) { dn_compose_free(&c); dp_status("There is no one to write to."); return; }
  compose_open_with(&c);
  dn_compose_free(&c);
}
/* the appointment window on f, and what came of it */
static void edit_event(PimEventForm *f)
{
  u32 id;
  int was = f->id != 0, r = pw_event(f);
  switch (r) {
  case PW_SAVE: case PW_SEND:
    if (pim_event_save(ui.store, f, &id)) { dp_status("The appointment could not be saved."); return; }
    select_event(id, f->occ ? f->start : f->start);
    SetAttrs(pimv[1], MUIA_Pim_SelStart, f->start, TAG_DONE);
    if (r == PW_SEND) invite(id, PIM_MAIL_INVITE);
    else if (was && f->organizer && f->sent && f->attendees[0] &&
             cs_ask("_Send Update|_Don't Send", "%s", tr("Send the people invited an update?")) == 1) invite(id, PIM_MAIL_INVITE);
    else dp_status(was ? "The appointment is saved." : "The appointment is in the calendar.");
    break;
  case PW_DELETE: pc_command(ID_APPT_DELETE, -1); break;
  case PW_ACCEPT: case PW_TENTATIVE: case PW_DECLINE: case PW_PROPOSE: respond_event(f->id, r - PW_ACCEPT); break;
  case PW_EMAIL: mail_about(f->id, PIM_MAIL_ORGANIZER); break;
  }
  refresh(1);
}
static void new_event(int allday, int meeting, int recurring, const char *attendees)
{
  PimEventForm f;
  int ad = allday;
  DnTime t = new_start(&ad);
  dp_show_module(1);
  pim_event_form(&f, t, ad);
  if (attendees) cs_strlcpy(f.attendees, attendees, sizeof f.attendees);
  if (recurring) { f.recur.kind = PIM_RECUR_WEEKLY; if (!pw_recurrence(&f.recur, f.start)) return; }
  if (meeting && !f.attendees[0]) f.attendees[0] = 0;
  edit_event(&f);
}
/* the selected appointment: the occurrence (series 0) or the series (1) into f */
static int selected(PimEventForm *f, int series)
{
  u32 id = sel(1);
  DnTime st = (DnTime)cs_get(pimv[1], MUIA_Pim_SelStart);
  if (!id || ui.module != 1) { dp_status("Select an appointment in the calendar first."); return 0; }
  return pim_event_get(ui.store, id, st, series, f) == DN_OK;
}
/* opening one of a series asks which */
static int which(void)
{
  if (!se.ok || !se.f.recurring || se.f.occ == 0) return 0;
  return cs_ask("Just _This One|The _Entire Series|_Cancel", "%s", tr("This is one of a series. Open this occurrence or the whole series?"));
}
/* a change of the selected appointment through its form: fn changes f; 1 saved */
static int change_sel(void (*fn)(PimEventForm *f, long v), long v)
{
  PimEventForm f;
  if (!selected(&f, 0)) return 0;
  if (f.readonly) { dp_status("This calendar is only read here: Copy to My Calendar to change the appointment."); return 0; }
  fn(&f, v);
  if (pim_event_save(ui.store, &f, NULL)) { dp_status("The appointment could not be saved."); return 0; }
  sel_event_read();
  refresh(1);
  return 1;
}
static void f_busy(PimEventForm *f, long v) { f->busy = (int)v; }
static void f_rem(PimEventForm *f, long v) { f->reminder = (int)v; }
static void f_priv(PimEventForm *f, long v) { f->isprivate = !f->isprivate; }
static void f_imp(PimEventForm *f, long v) { f->importance = f->importance == DN_IMP_HIGH ? DN_IMP_NORMAL : DN_IMP_HIGH; }
static char cats_buf[200];
static void f_cats(PimEventForm *f, long v) { to_u8(cats_buf, f->categories, sizeof f->categories); }

static void delete_selected(int occurrence)
{
  PimEventForm f;
  u32 id = sel(1);
  DnTime st = (DnTime)cs_get(pimv[1], MUIA_Pim_SelStart);
  int a, occ = occurrence;
  if (!selected(&f, 0)) return;
  if (f.readonly) { dp_status("This calendar is only read here: it can't be changed."); return; }
  if (!occ && f.recurring && f.occ) {
    a = cs_ask("Just _This One|The _Entire Series|_Cancel", "%s", tr("This is one of a series. Delete this occurrence or the whole series?"));
    if (!a) return;
    occ = a == 1;
  }
  if (!f.organizer && f.response != DN_PS_DECLINED) {
    a = cs_ask("_Decline and Delete|_Delete|_Cancel", "%s", tr("Tell the organizer you won't come?"));
    if (!a) return;
    if (a == 1 && !occ) { respond_event(id, 2); return; }
  } else if (f.organizer && f.sent && f.attendees[0] && !occ) {
    a = cs_ask("_Send Cancellation|_Delete Without|_Cancel", "%s", tr("Send the people invited a cancellation?"));
    if (!a) return;
    if (a == 1) invite(id, PIM_MAIL_CANCEL);
  } else if (cs_ask("_Delete|_Cancel", "%s", tr(occ ? "Delete this occurrence?" : "Delete this appointment?")) != 1) return;
  if (pim_event_remove(ui.store, id, occ ? (f.occ ? f.occ : st) : 0)) dp_status("The appointment could not be deleted.");
  else dp_status(occ ? "The occurrence is deleted." : "The appointment is deleted.");
  select_event(0, 0);
}

/* ---------------------------------------------------------------- Internet calendars */
static int fetch(const char *url, DnBuf *out)
{
  char host[120], path[400];
  DnHttp *h = NULL;
  DnNet *net;
  int r, k = 0;
  if (!pim_url_split(url, host, sizeof host, path, sizeof path)) {
    cs_ask("_OK", "%s", tr("Dispatch fetches calendars only over https: give an address that starts https:// (or webcal://)."));
    return DN_EINVAL;
  }
  if (!(net = dn_amiga_net()) || !dn_amiga_net_ready()) { dp_status("No TCP/IP stack is running."); return DN_ENONET; }
  cs_job_begin("Internet Calendars");
  r = dn_https_get(net, host, path, NULL, &h);
  if (!r) {
    while ((r = dn_http_step(h, 100)) == DN_EAGAIN) if (cs_progress(++k % 100, 100)) { r = DN_EBREAK; break; }
    if (!r && dn_http_status(h) != 200) { dp_status("The server answered %d: no calendar there.", dn_http_status(h)); r = DN_ENOTFOUND; }
    else if (!r) dn_buf_add(out, dn_http_body(h)->p ? dn_http_body(h)->p : "", dn_http_body(h)->n);
    else if (r != DN_EBREAK) dp_status("%s", dn_http_error(h));
  } else dp_status("%s", tr(dn_strerror(r)));
  if (h) dn_http_free(h);
  cs_job_end();
  return r;
}
static void subscribe(void)
{
  char url[300] = "", host[120], path[400];
  DnBuf b;
  u32 id;
  if (!cs_ask_string("Internet Calendars", "The calendar's address (https):", url, sizeof url) || !url[0]) return;
  if (!strstr(url, "://")) { char t[300]; snprintf(t, sizeof t, "https://%s", url); cs_strlcpy(url, t, sizeof url); }   /* (an address without its scheme) */
  if (!pim_url_split(url, host, sizeof host, path, sizeof path)) {
    cs_ask("_OK", "%s", tr("Dispatch fetches calendars only over https: give an address that starts https:// (or webcal://)."));
    return;
  }
  if (cs_ask("_Subscribe|_Cancel", "Dispatch will fetch this calendar from the web now, and again when you Refresh it:\n%s", url) != 1) return;
  dn_buf_init(&b);
  if (!fetch(url, &b)) {
    if (pim_calendar_open(ui.store, NULL, b.p ? b.p : "", b.n, url, &id)) dp_status("That address gave no calendar Dispatch can read.");
    else { dp_status("The Internet calendar is added; it is only read here."); dp_show_module(1); refresh(1); }
  }
  dn_buf_free(&b);
}
static void import_file(int kind);
/* Open Shared Calendar: a calendar someone shares on the account's CalDAV server (its address,
   kept in dav.shared and synced from then on), or a calendar file */
static void open_shared(void)
{
  DnAccount *a = NULL;
  char url[300] = "";
  int i;
  for (i = 0; i < ui.store->nacc && !a; i++) if (dn_dav_configured(ui.store->acc[i])) a = ui.store->acc[i];
  if (!a) { import_file(1); return; }
  i = cs_ask("_Server...|_File...|_Cancel", "%s", tr("Open a calendar someone shares with you on your calendar server, or a calendar file?"));
  if (i == 2) { import_file(1); return; }
  if (i != 1) return;
  if (!cs_ask_string("Open Shared Calendar", "The calendar's address on the server:", url, sizeof url) || !url[0]) return;
  {
    DnUrl base, u;
    const char *home = dn_kv_get(&a->kv, "dav.calhome"), *old = dn_kv_get(&a->kv, "dav.shared");
    DnBuf b;
    if (dn_url_parse(home ? home : dn_kv_get(&a->kv, "dav.url"), &base) || dn_url_resolve(&base, url, &u)) {
      cs_ask("_OK", "%s", tr("That isn't an address Dispatch can use: give its path on the server or an https:// address."));
      return;
    }
    dn_buf_init(&b);
    if (old && *old) { dn_buf_adds(&b, old); dn_buf_addc(&b, '\n'); }
    dn_buf_adds(&b, url);
    if (!b.oom) { dn_kv_set(&a->kv, "dav.shared", b.p); dn_store_touch(ui.store); dn_store_save(ui.store); }
    dn_buf_free(&b);
  }
  dp_show_module(1);
  dp_command(ID_SENDRECV, -1);
}
static void refresh_subscriptions(void)
{
  PimCal cl[24];
  int n = pim_calendar_list(ui.store, DN_CAL_EVENTS, cl, 24), i, k = 0;
  char urls[24][300];
  u32 ids[24];
  int m = 0;
  for (i = 0; i < n; i++) if (cl[i].source) { cs_strlcpy(urls[m], cl[i].source, sizeof urls[0]); ids[m++] = cl[i].id; }
  for (i = 0; i < m; i++) {
    DnBuf b;
    dn_buf_init(&b);
    if (!fetch(urls[i], &b) && !pim_calendar_refresh(ui.store, ids[i], b.p ? b.p : "", b.n)) k++;
    dn_buf_free(&b);
  }
  if (!m) dp_status("No Internet calendar is subscribed to.");
  else dp_status("%d Internet calendars brought up to date.", k);
  refresh(1);
}
static int has_subscription(void)
{
  PimCal cl[24];
  int n = pim_calendar_list(ui.store, DN_CAL_EVENTS, cl, 24), i;
  for (i = 0; i < n; i++) if (cl[i].source) return 1;
  return 0;
}

/* ---------------------------------------------------------------- files in */
static void import_file(int calendar_only)
{
  char path[256], name[100];
  char *data;
  size_t n;
  int ad = 0, up = 0;
  cs_strlcpy(path, "RAM:", sizeof path);
  if (!cs_file_request(0, calendar_only ? "Open Calendar" : "Import Calendar or Contacts", path, sizeof path, calendar_only ? "#?.(ics|ifb|vcs)" : "#?.(ics|vcs|ifb|vcf)")) return;
  if (!(data = read_file(path, &n))) { dp_status("%s could not be read.", path); return; }
  cs_strlcpy(name, (const char *)FilePart((STRPTR)path), sizeof name);
  if (strrchr(name, '.')) *strrchr(name, '.') = 0;
  if (strstr(data, "BEGIN:VCARD")) {
    if (calendar_only) dp_status("That file holds contacts, not a calendar.");
    else if (pim_contacts_import(ui.store, data, n, &ad, &up)) dp_status("Those contacts could not be read.");
    else { dp_status("Contacts: %d added, %d updated.", ad, up); refresh(2); }
  } else if (strstr(data, "BEGIN:VCALENDAR")) {
    if (calendar_only) {
      char u[200];
      u32 id;
      int a = cs_ask("_Open as a Calendar|_Import into Mine|_Cancel", "%s", tr("Open the file as a calendar of its own (only read), or bring its events into your calendar?"));
      to_u8(name, u, sizeof u);
      if (a == 1) { if (pim_calendar_open(ui.store, u, data, n, NULL, &id)) dp_status("That file holds no calendar Dispatch can read."); else dp_status("The calendar is open."); }
      else if (a == 2) { if (pim_calendar_import(ui.store, 0, data, n, &ad, &up)) dp_status("That file holds no calendar Dispatch can read."); else dp_status("Calendar: %d added, %d updated.", ad, up); }
    } else if (pim_calendar_import(ui.store, 0, data, n, &ad, &up)) dp_status("That file holds no calendar Dispatch can read.");
    else dp_status("Calendar: %d added, %d updated.", ad, up);
    refresh(1);
  } else dp_status("That file is neither an iCalendar (.ics) nor a vCard (.vcf).");
  dn_free(data);
}

/* ---------------------------------------------------------------- people */
static void edit_contact(PimContactForm *f)
{
  u32 id;
  if (!pw_contact(f)) return;
  if (pim_contact_save(ui.store, f, &id)) { dp_status("The contact could not be saved."); return; }
  set(pimv[2], MUIA_Pim_Selected, id);
  dp_status("The contact is saved.");
  refresh(2);
}
static int sel_contact(PimContactForm *f)
{
  u32 id = sel(2);
  if (!id || ui.module != 2 || pim_contact_get(ui.store, id, f)) { dp_status("Select a contact first."); return 0; }
  return 1;
}
static void contact_addresses(u32 id, char *out, int cap)
{
  DnAddrList l;
  DnBuf b;
  int i;
  memset(&l, 0, sizeof l);
  out[0] = 0;
  if (pim_contact_addresses(ui.store, id, &l)) return;
  dn_buf_init(&b);
  for (i = 0; i < l.n; i++) { if (i) dn_buf_adds(&b, "; "); dn_addr_display(&l.a[i], &b); }
  cs_strlcpy(out, dn_buf_str(&b), (size_t)cap);
  dn_buf_free(&b);
  dn_addrlist_free(&l);
}
static void merge(void)
{
  u32 keep[40], drop[40];
  int n = pim_duplicates(ui.store, keep, drop, 40), i, k = 0, a;
  for (i = 0; i < n; i++) {
    PimContactForm x, y;
    char nx[120], ny[120], msg[400];
    if (pim_contact_get(ui.store, keep[i], &x) || pim_contact_get(ui.store, drop[i], &y)) continue;
    l1(x.name, nx, sizeof nx); l1(y.name, ny, sizeof ny);
    snprintf(msg, sizeof msg, tr("%s and %s look like the same person. Merge them into one contact?"), nx, ny);
    a = cs_ask("_Merge|_Skip|_Stop", "%s", msg);
    if (!a) break;
    if (a == 1 && !pim_contact_merge(ui.store, keep[i], drop[i])) k++;
  }
  if (!n) dp_status("No duplicates found.");
  else dp_status("%d contacts merged.", k);
  refresh(2);
}

/* ---------------------------------------------------------------- tasks */
static void edit_task(PimTaskForm *f)
{
  u32 id;
  if (!pw_task(f)) return;
  if (pim_task_save(ui.store, f, &id)) { dp_status("The task could not be saved."); return; }
  set(pimv[3], MUIA_Pim_Selected, id);
  dp_status("The task is saved.");
  refresh(3);
  DoMethod(mlist, MUIM_MList_Redraw);
}
static u32 sel_task(void)
{
  u32 id = ui.module == 3 ? sel(3) : 0;
  if (!id) dp_status("Select a task first.");
  return id;
}

/* ---------------------------------------------------------------- reminders */
static void open_reminder(const PimReminder *r)
{
  if (r->kind == PIM_REM_MAIL) { DnFolder *f = dn_folder_get(ui.store, r->folder); if (f) dlg_message_window(f, r->msg); return; }
  if (r->kind == PIM_REM_TASK) { PimTaskForm f; if (!pim_task_get(ui.store, r->id, &f)) { dp_show_module(3); edit_task(&f); } return; }
  {
    PimEventForm f;
    dp_show_module(1);
    if (!pim_event_get(ui.store, r->id, r->start, 0, &f)) { select_event(r->id, r->start); edit_event(&f); }
  }
}
static void see_all(void);
static void reminders_window(void)
{
  int r = pw_reminders();
  see_all();
  if (r == 2) open_reminder(pw_reminder_opened());
  refresh(1); refresh(3);
  DoMethod(mlist, MUIM_MList_Redraw);
}
/* the reminders already shown (an item and when its reminder goes off): the window opens by itself
   only for one not seen yet, so closing it without dismissing doesn't bring it back every minute */
static u32 seen[64]; static int nseen;
static u32 rem_key(const PimReminder *r) { return (r->kind == PIM_REM_MAIL ? (r->folder << 20 ^ r->msg) : r->id) * 2654435761u ^ (u32)r->when; }
static int is_seen(u32 k) { int i; for (i = 0; i < nseen; i++) if (seen[i] == k) return 1; return 0; }
static void see_all(void)
{
  PimReminder r[32];
  DnTime now = dp_now();
  int n = pim_reminders(ui.store, 0, now, r, 32), i;
  n += pim_mail_reminders(ui.store, now, r + n, 32 - n);
  nseen = 0;
  for (i = 0; i < n && nseen < 64; i++) seen[nseen++] = rem_key(&r[i]);
}
void pc_tick(void)
{
  PimReminder r[32];
  DnTime now = dp_now();
  int n, i, fresh = 0;
  if (busy_cmd) return;
  n = pim_reminders(ui.store, 0, now, r, 32);
  n += pim_mail_reminders(ui.store, now, r + n, 32 - n);
  for (i = 0; i < n; i++) if (!is_seen(rem_key(&r[i]))) fresh = 1;
  if (fresh) reminders_window();
  if (ui.module == 1) refresh(1);                 /* the time line moves */
}

/* ---------------------------------------------------------------- the timer: an input handler every half minute */
static struct MUI_InputHandlerNode ihn;
static int ihn_on;
void pc_init(void)
{
  if (ihn_on || !app || !pimv[1]) return;
  memset(&ihn, 0, sizeof ihn);
  ihn.ihn_Object = pimv[1];
  ihn.ihn_Flags = MUIIHNF_TIMER;
  ihn.ihn_Millis = 30000;
  ihn.ihn_Method = MUIM_Pim_Tick;
  DoMethod(app, MUIM_Application_AddInputHandler, (ULONG)&ihn);
  ihn_on = 1;
}
void pc_exit(void) { if (ihn_on && app) DoMethod(app, MUIM_Application_RemInputHandler, (ULONG)&ihn); ihn_on = 0; }

/* ---------------------------------------------------------------- the commands */
static const struct PimInvite *msg_invite(void) { const struct PimInvite *v = dp_invite(); return v && v->method == DN_ITIP_REQUEST ? v : NULL; }
static int event_meeting_other(void) { return ui.module == 1 && se.ok && !se.f.organizer; }
static void respond_message(int answer)
{
  char err[160], comment[300] = "";
  DnFolder *g = ui.rfolder ? dn_folder_get(ui.store, ui.rfolder) : NULL;
  const PimInvite *v = msg_invite();
  DnTime ns = 0, ne = 0;
  if (!v || !g) return;
  if (answer == 3) {
    ns = v->start;
    if (!dlg_date("Propose New Time", &ns)) return;
    ne = ns + (v->end > v->start ? v->end - v->start : 3600);
    ask_u8("Propose New Time", "A note to the organizer (or none):", comment, sizeof comment);
  }
  if (pim_invite_respond_ex(ui.store, g->account, ui.raw.p, ui.raw.n, answer, ns, ne, comment, err, sizeof err)) { dp_status("%s", tr(err)); return; }
  dp_status(answer == 2 ? "Declined: the organizer is told (the answer waits in the Outbox)." : answer == 3 ? "Your proposal is in the Outbox." :
            "In your calendar; the answer to the organizer waits in the Outbox.");
  sent(g->account);
  dp_show_message();
  refresh(1);
}

int pc_command(ULONG id, LONG value)
{
  int r = 1;
  busy_cmd++;
  switch (id) {
  /* ---- new items */
  case ID_NEWAPPT: new_event(0, 0, 0, NULL); break;
  case ID_NEWMEETING: new_event(0, 1, 0, NULL); break;
  case ID_CAL_NEWALLDAY: new_event(1, 0, 0, NULL); break;
  case ID_CAL_NEWRECUR: new_event(0, 0, 1, NULL); break;
  case ID_NEWCONTACT: { PimContactForm f; dp_show_module(2); pim_contact_form(&f, 0); edit_contact(&f); break; }
  case ID_PPL_NEWGROUP: { PimContactForm f; dp_show_module(2); pim_contact_form(&f, 1); edit_contact(&f); break; }
  case ID_NEWTASK: { PimTaskForm f; dp_show_module(3); pim_task_form(&f); edit_task(&f); break; }
  /* ---- the views report */
  case ID_PIMCHG: if (ui.module == 1) sel_event_read(); break;
  case ID_PIMOPEN:
    if (ui.module == 1) {
      if (sel(1)) pc_command(ID_APPT_OPEN, -1);
      else { LONG m = (LONG)cs_get(pimv[1], MUIA_Pim_SelMinute); new_event(m < 0, 0, 0, NULL); }
    } else if (ui.module == 2) pc_command(ID_PPL_EDIT, -1);
    else if (ui.module == 3) pc_command(ID_TASK_EDIT, -1);
    break;
  /* ---- the Appointment tab */
  case ID_APPT_OPEN: case ID_APPT_EDIT: {
    PimEventForm f;
    int series = id == ID_APPT_EDIT, a;
    if (!series && (a = which()) == 0 && se.ok && se.f.recurring && se.f.occ) break;
    if (!series && se.ok && se.f.recurring && se.f.occ) series = a == 2;
    if (selected(&f, series)) edit_event(&f);
    break;
  }
  case ID_APPT_MOVE: {
    PimEventForm f;
    DnTime t;
    if (!selected(&f, 0)) break;
    if (f.readonly || !f.organizer) { dp_status(f.readonly ? "This calendar is only read here: it can't be changed." : "Someone else organizes this meeting: Propose New Time asks them to move it."); break; }
    t = f.start;
    if (!dlg_date("Move Appointment", &t)) break;
    if (pim_event_move(ui.store, f.id, f.occ, t)) { dp_status("The appointment could not be moved."); break; }
    select_event(f.id, t);
    if (f.sent && f.attendees[0] && cs_ask("_Send Update|_Don't Send", "%s", tr("Send the people invited an update?")) == 1) invite(sel(1), PIM_MAIL_INVITE);
    else dp_status("The appointment is moved.");
    break;
  }
  case ID_APPT_DELETE: delete_selected(0); break;
  case ID_APPT_DELOCC: delete_selected(1); break;
  case ID_APPT_FORWARD: if (sel(1)) mail_about(sel(1), PIM_MAIL_FORWARD); break;
  case ID_APPT_SAVEICS: {
    PimEventForm f;
    DnBuf b;
    char name[120];
    if (!selected(&f, 1)) break;
    dn_buf_init(&b);
    safe_name(f.title, ".ics", name, sizeof name);
    if (!pim_event_ics(ui.store, f.id, &b)) save_as("Save as iCalendar", name, &b);
    dn_buf_free(&b);
    break;
  }
  case ID_APPT_COPY: {
    u32 to = pw_pick_calendar("Copy to My Calendar", 1), nid;
    if (!to || !sel(1)) break;
    if (pim_event_copy(ui.store, sel(1), to, &nid)) dp_status("The appointment could not be copied.");
    else { dp_status("The appointment is copied into your calendar."); refresh(1); }
    break;
  }
  case ID_APPT_FINDTIME: {
    PimEventForm f;
    if (!selected(&f, 0)) break;
    if (!f.organizer || f.readonly) { dp_status("Someone else organizes this meeting: Propose New Time asks them to move it."); break; }
    if (pw_find_time(&f)) {
      if (pim_event_save(ui.store, &f, NULL)) dp_status("The appointment could not be saved.");
      else {
        select_event(sel(1), f.start);
        if (f.sent && f.attendees[0] && cs_ask("_Send Update|_Don't Send", "%s", tr("Send the people invited an update?")) == 1) invite(sel(1), PIM_MAIL_INVITE);
      }
    }
    break;
  }
  case ID_APPT_TRACKING: if (sel(1)) pw_tracking(sel(1)); break;
  case ID_APPT_INVITE: {
    PimEventForm f;
    if (!selected(&f, 1)) break;
    if (!strchr(f.attendees, '@')) { edit_event(&f); break; }     /* (no one yet: the window, to add them) */
    invite(f.id, PIM_MAIL_INVITE);
    sel_event_read();
    break;
  }
  case ID_APPT_CANCELMEET:
    if (se.ok && se.f.organizer && se.f.attendees[0] && cs_ask("_Send Cancellation|_Cancel", "%s", tr("Cancel the meeting and tell everyone invited?")) == 1) {
      u32 sid = sel(1);
      if (!invite(sid, PIM_MAIL_CANCEL)) { pim_event_remove(ui.store, sid, 0); select_event(0, 0); }
    }
    break;
  case ID_APPT_CONTACT: if (sel(1)) mail_about(sel(1), PIM_MAIL_CONTACT); break;
  case ID_SHOWAS_FREE: case ID_SHOWAS_TENTATIVE: case ID_SHOWAS_BUSY: case ID_SHOWAS_OOF: case ID_SHOWAS_ELSEWHERE:
    change_sel(f_busy, (long)(id - ID_SHOWAS_FREE)); break;
  case ID_REM_NONE: case ID_REM_5: case ID_REM_15: case ID_REM_30: case ID_REM_60: case ID_REM_DAY: {
    static const long m[] = { -1, 5, 15, 30, 60, 1440 };
    change_sel(f_rem, m[id - ID_REM_NONE]);
    break;
  }
  case ID_APPT_PRIVATE: change_sel(f_priv, 0); break;
  case ID_APPT_HIGH: change_sel(f_imp, 0); break;
  case ID_APPT_CATEGORIZE: {
    PimEventForm f;
    if (!selected(&f, 0)) break;
    l1(f.categories, cats_buf, sizeof cats_buf);
    if (pw_categories(cats_buf, sizeof cats_buf)) change_sel(f_cats, 0);
    break;
  }
  case ID_APPT_RECUR: case ID_APPT_ZONES: {
    PimEventForm f;
    if (!selected(&f, 1)) break;
    if (!f.organizer || f.readonly) { dp_status("Only the appointment's organizer can change its times."); break; }
    if (id == ID_APPT_RECUR ? pw_recurrence(&f.recur, f.start) : pw_zone(f.zone, sizeof f.zone)) {
      if (pim_event_save(ui.store, &f, NULL)) dp_status("The appointment could not be saved.");
      else { dp_status("The appointment is saved."); select_event(0, 0); }
    }
    break;
  }
  /* ---- meetings: from the calendar, or the invitation in the message shown */
  case ID_MEET_ACCEPT: case ID_MEET_TENTATIVE: case ID_MEET_DECLINE: case ID_MEET_PROPOSE:
    if (event_meeting_other()) respond_event(sel(1), (int)(id - ID_MEET_ACCEPT));
    else respond_message((int)(id - ID_MEET_ACCEPT));
    break;
  case ID_MEET_EMAIL:
    if (event_meeting_other()) mail_about(sel(1), PIM_MAIL_ORGANIZER);
    else if (ui.rfolder && ui.rid) compose_open(CM_REPLY, dn_folder_get(ui.store, ui.rfolder), ui.rid, NULL);
    break;
  case ID_READINVITE: if (value >= 0 && value <= 3) pc_command(ID_MEET_ACCEPT + (ULONG)value, -1); break;
  case ID_REPLYMEETING: {
    DnMsg *m[1]; u32 fo[1];
    DnBuf raw;
    PimEventForm f;
    if (dp_selection(m, fo, 1) < 1) break;
    dn_buf_init(&raw);
    if (!dn_msg_read(ui.store, dn_folder_get(ui.store, fo[0]), m[0]->id, &raw) && !pim_meeting_from_message(ui.store, raw.p, raw.n, &f)) {
      long d; int mi;
      DnTime t = new_start(NULL);
      pim_zone_split("", t, &d, &mi);
      f.start = t; f.end = t + 3600;
      dp_show_module(1);
      edit_event(&f);
    }
    dn_buf_free(&raw);
    break;
  }
  /* ---- the Calendar tab */
  case ID_CAL_ADD: { char n[120] = ""; u32 cid; if (ask_u8("Add Calendar", "Name:", n, sizeof n) && !pim_calendar_add(ui.store, n, &cid)) { dp_status("The calendar is added."); refresh(1); } break; }
  case ID_CAL_REMOVE: {
    u32 cid = pw_pick_calendar("Delete Calendar", 0);
    if (!cid) break;
    if (cs_ask("_Delete|_Cancel", "%s", tr("Delete this calendar and everything in it?")) != 1) break;
    if (pim_calendar_remove(ui.store, cid) == DN_EINVAL) dp_status("This is your only calendar: it can't be deleted.");
    else { dp_status("The calendar is deleted."); select_event(0, 0); }
    break;
  }
  case ID_CAL_OPEN: dp_show_module(1); import_file(1); break;
  case ID_OPEN_SHARED_CAL: open_shared(); break;
  case ID_IMPORT_PIM: import_file(0); break;
  case ID_CAL_SUBSCRIBE: subscribe(); break;
  case ID_CAL_REFRESH: refresh_subscriptions(); break;
  case ID_CAL_SHOW: dp_show_module(1); pw_calendars(); select_event(0, 0); break;
  case ID_CAL_OVERLAY: dp_show_module(1); set(pimv[1], MUIA_Pim_Overlay, !cs_get(pimv[1], MUIA_Pim_Overlay)); break;
  case ID_CAL_EMAIL: {
    int a = cs_ask("_Next 7 Days|Next _30 Days|_Whole Calendar|_Cancel", "%s", tr("Which part of your calendar goes in the message?"));
    DnTime t0 = (DnTime)(dn_local_day(dp_now(), dp_tzoff()) * 86400L - dp_tzoff() * 60L);
    DnBuf b;
    DnCompose c;
    if (!a) break;
    dn_buf_init(&b);
    if (pim_calendar_export(ui.store, 0, a == 3 ? 0 : t0, a == 3 ? 0 : t0 + (a == 1 ? 7u : 30u) * 86400u, &b)) { dn_buf_free(&b); break; }
    dn_compose_init(&c);
    dn_compose_set(&c.subject, "");
    { char s[120]; to_u8(tr("Calendar"), s, sizeof s); dn_compose_set(&c.subject, s); }
    dn_compose_attach(&c, "Calendar.ics", "text/calendar", b.p ? b.p : "", b.n, NULL);
    compose_open_with(&c);
    dn_compose_free(&c);
    dn_buf_free(&b);
    break;
  }
  case ID_CAL_SEARCH: {
    static PimEvent found[60];
    char q[120] = "";
    int n, k;
    dp_show_module(1);
    if (!ask_u8("Search Calendar", "Find appointments with:", q, sizeof q)) break;
    if (!(n = pim_calendar_search(ui.store, q, found, 60))) { dp_status("No appointments found."); break; }
    if ((k = pw_pick_event("Search Calendar", found, n)) >= 0) select_event(found[k].id, found[k].start);
    break;
  }
  case ID_EXPORT_CAL: {
    DnBuf b;
    u32 cid = pw_pick_calendar("Save Calendar", 0);
    if (!cid) break;
    dn_buf_init(&b);
    if (!pim_calendar_export(ui.store, cid, 0, 0, &b)) save_as("Save Calendar", "Calendar.ics", &b);
    dn_buf_free(&b);
    break;
  }
  /* ---- People */
  case ID_PPL_EDIT: { PimContactForm f; if (sel_contact(&f)) edit_contact(&f); break; }
  case ID_PPL_DELETE: {
    PimContactForm f;
    char n[120];
    if (!sel_contact(&f)) break;
    l1(f.name, n, sizeof n);
    if (cs_ask("_Delete|_Cancel", "Delete the contact %s?", n) == 1 && !pim_contact_delete(ui.store, f.id)) { set(pimv[2], MUIA_Pim_Selected, 0); dp_status("The contact is deleted."); refresh(2); }
    break;
  }
  case ID_PPL_EMAIL: {
    char to[600], t1[600];
    u32 cid = ui.module == 2 ? sel(2) : 0;
    if (!cid) { compose_open(CM_NEW, NULL, 0, NULL); break; }
    contact_addresses(cid, to, sizeof to);
    l1(to, t1, sizeof t1);
    if (!t1[0]) { dp_status("This contact has no e-mail address."); break; }
    compose_open(CM_TO, NULL, 0, t1);
    break;
  }
  case ID_PPL_MEETING: {
    char to[600];
    u32 cid = sel(2);
    if (!cid) { dp_status("Select a contact first."); break; }
    contact_addresses(cid, to, sizeof to);
    new_event(0, 1, 0, to);
    break;
  }
  case ID_PPL_FAVORITE: { PimContactForm f; if (sel_contact(&f)) { pim_contact_favorite(ui.store, f.id, !f.favorite); refresh(2); } break; }
  case ID_PPL_FORWARD: {
    PimContactForm f;
    DnBuf b;
    DnCompose c;
    char name[120], nu[120];
    if (!sel_contact(&f)) break;
    dn_buf_init(&b);
    if (pim_contact_vcard(ui.store, f.id, &b)) { dn_buf_free(&b); break; }
    dn_compose_init(&c);
    dn_compose_set(&c.subject, f.name);
    safe_name(f.name, ".vcf", name, sizeof name);
    to_u8(name, nu, sizeof nu);
    dn_compose_attach(&c, nu, "text/vcard", b.p ? b.p : "", b.n, NULL);
    compose_open_with(&c);
    dn_compose_free(&c);
    dn_buf_free(&b);
    break;
  }
  case ID_PPL_MERGE: dp_show_module(2); merge(); break;
  case ID_PPL_CATEGORIZE: {
    PimContactForm f;
    char c[200];
    if (!sel_contact(&f)) break;
    l1(f.categories, c, sizeof c);
    if (pw_categories(c, sizeof c)) { to_u8(c, f.categories, sizeof f.categories); pim_contact_save(ui.store, &f, NULL); refresh(2); }
    break;
  }
  case ID_PPL_SEARCH: case ID_SEARCHPEOPLE: {
    char q[80] = "";
    dp_show_module(2);
    if (!cs_ask_string("Search People", "Name, address, company or phone:", q, sizeof q)) break;
    set(pimv[2], MUIA_Pim_Filter, (ULONG)q);
    break;
  }
  case ID_ADDRBOOK: {
    char to[1000] = "", cc[600] = "", bcc[600] = "";
    if (pw_address_book(to, cc, bcc, sizeof to) && (to[0] || cc[0] || bcc[0])) {
      DnCompose c;
      char u[1200];
      dn_compose_init(&c);
      to_u8(to, u, sizeof u); dn_addr_parse(u, strlen(u), &c.to);
      to_u8(cc, u, sizeof u); dn_addr_parse(u, strlen(u), &c.cc);
      if (bcc[0]) { to_u8(bcc, u, sizeof u); dn_addr_parse(u, strlen(u), &c.cc); }
      compose_open_with(&c);
      dn_compose_free(&c);
    }
    break;
  }
  case ID_ADDSENDER: {
    DnMsg *m[1]; u32 fo[1]; u32 cid;
    PimContactForm f;
    if (dp_selection(m, fo, 1) < 1) break;
    if (pim_contact_add(ui.store, m[0]->from_name, m[0]->from_addr, &cid)) { dp_status("The sender could not be added."); break; }
    if (!pim_contact_get(ui.store, cid, &f) && pw_contact(&f)) pim_contact_save(ui.store, &f, NULL);
    dp_status("The sender is in your contacts.");
    refresh(2);
    break;
  }
  case ID_EXPORT_CONTACTS: {
    DnBuf b;
    dn_buf_init(&b);
    if (!pim_contacts_export(ui.store, &b)) save_as("Export Contacts", "Contacts.vcf", &b);
    dn_buf_free(&b);
    break;
  }
  /* ---- Tasks */
  case ID_TASK_EDIT: { PimTaskForm f; u32 t = sel_task(); if (t && !pim_task_get(ui.store, t, &f)) edit_task(&f); break; }
  case ID_TASK_DELETE: case ID_TASK_REMOVE: {
    u32 t = sel_task(), fo, mi;
    if (!t) break;
    if (id == ID_TASK_DELETE && cs_ask("_Delete|_Cancel", "%s", tr("Delete this task?")) != 1) break;
    if (!pim_task_message(ui.store, t, &fo, &mi)) { DnFolder *g = dn_folder_get(ui.store, fo); if (g) mc_flags(ui.store, g, mi, 0, MF_FLAGGED | MF_REMINDER); }
    pim_task_delete(ui.store, t);
    set(pimv[3], MUIA_Pim_Selected, 0);
    refresh(3);
    DoMethod(mlist, MUIM_MList_Redraw);
    break;
  }
  case ID_TASK_COMPLETE: {
    PimTaskForm f;
    u32 t = sel_task();
    if (!t || pim_task_get(ui.store, t, &f)) break;
    pim_task_done(ui.store, t, f.status != PIM_TS_COMPLETED);
    refresh(3);
    DoMethod(mlist, MUIM_MList_Redraw);
    break;
  }
  case ID_TASK_REPORT: {
    DnCompose c;
    u32 t = sel_task();
    if (!t) break;
    dn_compose_init(&c);
    if (!pim_task_report(ui.store, t, &c)) compose_open_with(&c);
    dn_compose_free(&c);
    break;
  }
  case ID_TASK_TODAY: case ID_TASK_TOMORROW: case ID_TASK_THISWEEK: case ID_TASK_NEXTWEEK: case ID_TASK_NODATE: case ID_TASK_CUSTOM: {
    static const int w[] = { DN_FOLLOW_TODAY, DN_FOLLOW_TOMORROW, DN_FOLLOW_THIS_WEEK, DN_FOLLOW_NEXT_WEEK, DN_FOLLOW_NO_DATE, DN_FOLLOW_CUSTOM };
    u32 t = sel_task();
    long day = 0;
    if (!t) break;
    if (id == ID_TASK_CUSTOM) { DnTime x = dp_now(); if (!dlg_date("Custom Due Date", &x)) break; day = dn_local_day(x, dp_tzoff()); }
    pim_task_follow(ui.store, t, w[id - ID_TASK_TODAY], day);
    refresh(3);
    break;
  }
  case ID_TASK_HIGH: case ID_TASK_LOW: {
    PimTaskForm f;
    u32 t = sel_task();
    int want = id == ID_TASK_HIGH ? DN_IMP_HIGH : DN_IMP_LOW;
    if (!t || pim_task_get(ui.store, t, &f)) break;
    f.importance = f.importance == want ? DN_IMP_NORMAL : want;
    pim_task_save(ui.store, &f, NULL);
    refresh(3);
    break;
  }
  case ID_TASK_CATEGORIZE: {
    PimTaskForm f;
    char c[200];
    u32 t = sel_task();
    if (!t || pim_task_get(ui.store, t, &f)) break;
    l1(f.categories, c, sizeof c);
    if (pw_categories(c, sizeof c)) { to_u8(c, f.categories, sizeof f.categories); pim_task_save(ui.store, &f, NULL); refresh(3); }
    break;
  }
  case ID_TASK_RECUR: {
    PimTaskForm f;
    u32 t = sel_task();
    long d;
    if (!t || pim_task_get(ui.store, t, &f)) break;
    d = f.due != PIM_NODAY ? f.due : f.start != PIM_NODAY ? f.start : dn_local_day(dp_now(), dp_tzoff());
    if (pw_recurrence(&f.recur, (DnTime)(d * 86400L - dp_tzoff() * 60L + 43200L))) { if (f.due == PIM_NODAY && f.start == PIM_NODAY) f.due = d; pim_task_save(ui.store, &f, NULL); refresh(3); }
    break;
  }
  case ID_ADDTASK: {
    DnMsg *m[1]; u32 fo[1];
    if (dp_selection(m, fo, 1) < 1) break;
    if (pim_task_from_message(ui.store, dn_folder_get(ui.store, fo[0]), m[0]->id)) dp_status("The task could not be made.");
    else { dp_status("The message is flagged and in Tasks."); DoMethod(mlist, MUIM_MList_Redraw); refresh(3); }
    break;
  }
  /* ---- reminders */
  case ID_REMINDERS: reminders_window(); break;
  case ID_GO_NOTES: pw_notes(); break;
  case ID_TIMER: busy_cmd--; pc_tick(); busy_cmd++; break;
  default: r = 0;
  }
  busy_cmd--;
  return r;
}

/* ---------------------------------------------------------------- states */
int pc_state(ULONG id, int *en, int *ck)
{
  int cal = ui.module == 1, have = cal && se.ok && se.id == sel(1), mine = have && se.f.organizer && !se.f.readonly;
  int meet = have && se.f.attendees[0] != 0, other = have && !se.f.organizer;
  switch (id) {
  case ID_APPT_SELECTED: *ck = have; return 1;
  case ID_MEET_SELECTED: *ck = other; return 1;
  case ID_APPT_OPEN: case ID_APPT_EDIT: case ID_APPT_FORWARD: case ID_APPT_SAVEICS: case ID_APPT_CATEGORIZE: case ID_APPT_SHOWASLIST: case ID_APPT_REMLIST:
    if (!have || (id == ID_APPT_EDIT && !se.f.recurring) || ((id == ID_APPT_CATEGORIZE || id == ID_APPT_SHOWASLIST || id == ID_APPT_REMLIST) && se.f.readonly)) *en = 0;
    return 1;
  case ID_APPT_DELETE: if (!have || se.f.readonly) *en = 0; return 1;
  case ID_APPT_DELOCC: if (!have || se.f.readonly || !se.f.recurring) *en = 0; return 1;
  case ID_APPT_MOVE: case ID_APPT_FINDTIME: case ID_APPT_RECUR: case ID_APPT_ZONES: if (!mine) *en = 0; return 1;
  case ID_APPT_COPY: if (!have) *en = 0; return 1;
  case ID_APPT_TRACKING: case ID_APPT_CONTACT: if (!meet) *en = 0; return 1;
  case ID_APPT_INVITE: if (!mine) *en = 0; return 1;
  case ID_APPT_CANCELMEET: if (!mine || !meet) *en = 0; return 1;
  case ID_SHOWAS_FREE: case ID_SHOWAS_TENTATIVE: case ID_SHOWAS_BUSY: case ID_SHOWAS_OOF: case ID_SHOWAS_ELSEWHERE:
    if (!have || se.f.readonly) *en = 0; else *ck = se.f.busy == (int)(id - ID_SHOWAS_FREE);
    return 1;
  case ID_REM_NONE: case ID_REM_5: case ID_REM_15: case ID_REM_30: case ID_REM_60: case ID_REM_DAY: {
    static const int m[] = { -1, 5, 15, 30, 60, 1440 };
    if (!have || se.f.readonly) *en = 0; else *ck = se.f.reminder == m[id - ID_REM_NONE];
    return 1;
  }
  case ID_APPT_PRIVATE: if (!have || se.f.readonly) *en = 0; else *ck = se.f.isprivate; return 1;
  case ID_APPT_HIGH: if (!have || se.f.readonly) *en = 0; else *ck = se.f.importance == DN_IMP_HIGH; return 1;
  case ID_MEET_ACCEPT: case ID_MEET_TENTATIVE: case ID_MEET_DECLINE: case ID_MEET_PROPOSE: case ID_MEET_EMAIL:
    if (!(cal ? other : msg_invite() != NULL)) *en = 0;
    else if (cal) *ck = (id == ID_MEET_ACCEPT && se.f.response == DN_PS_ACCEPTED) || (id == ID_MEET_TENTATIVE && se.f.response == DN_PS_TENTATIVE);
    return 1;
  case ID_CAL_OVERLAY: *ck = pimv[1] && cs_get(pimv[1], MUIA_Pim_Overlay); return 1;
  case ID_CAL_SHOW: return 1;
  case ID_CAL_REFRESH: if (!has_subscription()) *en = 0; return 1;
  case ID_OPEN_SHARED_CAL: case ID_EXPORT_CAL: case ID_EXPORT_CONTACTS: case ID_IMPORT_PIM: return 1;
  case ID_PPL_DELETE: case ID_PPL_EDIT: case ID_PPL_FORWARD: case ID_PPL_CATEGORIZE: case ID_PPL_MEETING:
    if (ui.module != 2 || !sel(2)) *en = 0;
    return 1;
  case ID_PPL_FAVORITE: {
    PimContactForm f;
    if (ui.module != 2 || !sel(2) || pim_contact_get(ui.store, sel(2), &f)) *en = 0; else *ck = f.favorite;
    return 1;
  }
  case ID_TASK_DELETE: case ID_TASK_COMPLETE: case ID_TASK_REMOVE: case ID_TASK_EDIT: case ID_TASK_REPORT: case ID_TASK_TODAY:
  case ID_TASK_TOMORROW: case ID_TASK_THISWEEK: case ID_TASK_NEXTWEEK: case ID_TASK_NODATE: case ID_TASK_CUSTOM: case ID_TASK_CATEGORIZE:
  case ID_TASK_RECUR:
    if (ui.module != 3 || !sel(3)) *en = 0;
    return 1;
  case ID_TASK_HIGH: case ID_TASK_LOW: {
    PimTaskForm f;
    if (ui.module != 3 || !sel(3) || pim_task_get(ui.store, sel(3), &f)) *en = 0;
    else *ck = f.importance == (id == ID_TASK_HIGH ? DN_IMP_HIGH : DN_IMP_LOW);
    return 1;
  }
  case ID_REPLYMEETING: { DnMsg *m[1]; u32 fo[1]; if (ui.module != 0 || dp_selection(m, fo, 1) < 1) *en = 0; return 1; }
  }
  return 0;
}
