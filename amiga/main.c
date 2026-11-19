/*
 * main.c - Dispatch's main window and loop. The window is laid out as MailCraft's (and Outlook's):
 * the ribbon (one per module, each with its own Home tab; classic three rows or simplified one,
 * collapsing its groups from the right to fit), the rail (Mail, Calendar, People, Tasks), the
 * folder pane, the message list with its search box, the reading pane at the right, at the bottom
 * or off, and the status bar; the File tab shows the File page in place of all of it. Menus run
 * alongside the ribbon with the same commands (dcmd.c), right-click menus too. It opens the store
 * in PROGDIR:Mail (made at the first start with a local account), keeps its settings in
 * PROGDIR:Dispatch.prefs, and fits 640x480 as well as larger RTG screens.
 *
 * Start arguments (Shell or tool types): PUBSCREEN=, LANGUAGE=de, DEBUG=file, CMD=n (runs command n
 * once the window is up, for tests in an emulator), THEN=n (more commands after it), QUITAFTER=s (ends by
 * itself after s seconds: emulator tests), MAIL=drawer (another store), a mailto: address.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <libraries/mui.h>
#include <libraries/locale.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/locale.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include <dos/dostags.h>
#include <libraries/iffparse.h>
#include "dispatch.h"
#include "draw.h"
#include "lang.h"
#include "pim.h"
#include "proto_ui.h"
#include "pimcmd.h"
#include "../core/transfer.h"
#include "../core/tnef.h"
#include "../core/smime.h"
#include "../core/words.h"
#include "../core/pki.h"
#include "picdt.h"
static void mailto_pick(void);
#define DISPATCH_PORT "Dispatch.started"
static struct MsgPort *dport;          /* (round 4) a second start's message comes here */
#include "cs_app.h"
#include "cs_theme.h"
#include "cs_classes.h"
#include "cs_dialog.h"
#include "cs_menu.h"
#include "cs_ctx.h"
#include "cs_jobs.h"
#include "cs_util.h"
#include "../core/charset.h"
#include "../core/datetime.h"
#include "../core/summary.h"
#include "../core/thread.h"
#include "../core/header.h"
#include "../core/calendar.h"
#include "../core/smtp.h"
#include "../core/imap.h"
#include "../core/itip.h"

/* vbcc: the stack the program asks for (its default of 4 KB is far too little for MUI and the core).
   256 KB: vbcc gives every block's locals of a function their own room, so pc_command (pimcmd.c,
   entered for every command) alone takes about 67 KB; with 64 KB the stack ran over on every command
   and spoiled memory that isn't Dispatch's (found in FS-UAE: the next program started couldn't make
   its MUI objects) */
size_t __stack = 262144;

const char verstag[] = "$VER: Dispatch 0.1 (18.11.2026) mail, calendar, contacts and tasks (MUI)";

Ui ui;
Prefs prefs;
Object *app, *win, *ribbons[RB_N], *ribbonpage, *rail, *fpane, *mlist, *readp, *status, *searchbox, *pimv[4], *mainpages;
static Object *strip, *modpage, *fgroup, *bal1, *centre, *bal2, *readgrp, *mailgrp, *listgrp, *fscroll, *lscroll, *rscroll;
static int tzoff_, week_start_ = 1, placed = -1;
static ULONG status_click;

/* ---------------------------------------------------------------- time and Locale */
DnTime dp_now(void)
{
  struct DateStamp ds;
  DateStamp(&ds);
  /* the Amiga's clock runs on local time from 1978-01-01 */
  return (DnTime)(252460800UL + (ULONG)ds.ds_Days * 86400UL + (ULONG)ds.ds_Minute * 60UL + (ULONG)ds.ds_Tick / 50UL - (ULONG)(tzoff_ * 60L));
}
int dp_tzoff(void) { return tzoff_; }
int dp_week_start(void) { return week_start_; }
static void read_locale(void)
{
  struct Library *lb = OpenLibrary((STRPTR)"locale.library", 38);
  if (lb) {
    struct LocaleBase *save = LocaleBase;
    struct Locale *loc;
    LocaleBase = (struct LocaleBase *)lb;
    if ((loc = OpenLocale(NULL))) {
      tzoff_ = -(int)loc->loc_GMTOffset;               /* minutes west of GMT, there */
      week_start_ = loc->loc_CalendarType == CT_7SUN ? 0 : 1;
      CloseLocale(loc);
    }
    CloseLibrary(lb);
    LocaleBase = save;
  }
}

/* ---------------------------------------------------------------- the status bar */
void dp_status(const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(ui.status, sizeof ui.status, tr(fmt), ap);
  va_end(ap);
  if (status) DoMethod(status, MUIM_CsStatus_Set, 0, (ULONG)ui.status);
  CS_LOG("status: %s", ui.status);
}
static void status_counts(void)
{
  char b[80];
  int unread = 0, i;
  for (i = 0; i < ui.lv.nitem; i++) if (!(ui.lv.item[i]->flags & MF_READ)) unread++;
  if (!status) return;
  snprintf(b, sizeof b, tr("Items: %d  Unread: %d"), ui.lv.nitem, unread);
  DoMethod(status, MUIM_CsStatus_Set, 1, (ULONG)b);
  DoMethod(status, MUIM_CsStatus_Set, 2, (ULONG)(prefs.offline ? tr("Working Offline") : ui_sync_running() ? tr("Send/Receive") : ui_proto_available() ? tr("Connected") : tr("Offline")));
}
int dp_ask(const char *gadgets, const char *fmt, const char *arg) { return cs_ask(gadgets, fmt, arg); }

/* ---------------------------------------------------------------- settings */
static const char *const pkeys[] = { "dark", "large", "tips", "view", "preview", "readpane", "convs", "groups", "sort", "descending",
                                     "density", "zoom", "simplified", "minimised", "statusbar", "folderpane", "markread", "offline", "scope", NULL };
static int *pvals(int i)
{
  int *v[] = { &prefs.dark, &prefs.large, &prefs.tips, &prefs.view, &prefs.preview, &prefs.readpane, &prefs.convs, &prefs.groups, &prefs.sort,
               &prefs.descending, &prefs.density, &prefs.zoom, &prefs.simplified, &prefs.minimised, &prefs.statusbar, &prefs.folderpane,
               &prefs.markread, &prefs.offline, &prefs.scope };
  return v[i];
}
static void prefs_read(void)
{
  int i;
  memset(&prefs, 0, sizeof prefs);
  prefs.tips = 1; prefs.view = LV_COMPACT; prefs.preview = 1; prefs.groups = 1; prefs.descending = 1; prefs.zoom = 1;
  prefs.statusbar = 1; prefs.folderpane = 1; prefs.markread = 1; prefs.flowed = 1;
  cs_prefs_load(cs_prefs_path("Dispatch"));
  for (i = 0; pkeys[i]; i++) *pvals(i) = (int)cs_prefs_int(pkeys[i], *pvals(i));
  for (i = 0; i < 10; i++) {
    char k[16];
    const char *v;
    snprintf(k, sizeof k, "recent%d", i);
    v = cs_prefs_get(k, "");
    if (v[0]) cs_strlcpy(ui.recent[ui.nrecent++], v, sizeof ui.recent[0]);
  }
}
void prefs_write(void)
{
  int i;
  char k[16];
  for (i = 0; pkeys[i]; i++) cs_prefs_set_int(pkeys[i], *pvals(i));
  cs_prefs_set("language", lang_code(lang_current()));
  cs_prefs_set_int("folder", (long)ui.folder);
  for (i = 0; i < 10; i++) { snprintf(k, sizeof k, "recent%d", i); cs_prefs_set(k, i < ui.nrecent ? ui.recent[i] : ""); }
  cs_prefs_save(cs_prefs_path("Dispatch"));
}

/* ---------------------------------------------------------------- the folder shown and its list */
DnFolder *dp_folder(void) { return ui.folder ? dn_folder_get(ui.store, ui.folder) : NULL; }
DnAccount *dp_account(void) { DnFolder *f = dp_folder(); return f ? dn_account_get(ui.store, f->account) : ui.store->nacc ? ui.store->acc[0] : NULL; }
static char me_addrs[400];
static void make_me(void)
{
  int i;
  me_addrs[0] = 0;
  for (i = 0; i < ui.store->nacc; i++)
    if (ui.store->acc[i]->address && ui.store->acc[i]->address[0]) {
      if (me_addrs[0]) cs_strlcpy(me_addrs + strlen(me_addrs), ", ", sizeof me_addrs - strlen(me_addrs));
      cs_strlcpy(me_addrs + strlen(me_addrs), ui.store->acc[i]->address, sizeof me_addrs - strlen(me_addrs));
    }
}
/* (round 4) the word index's answer for the folder being searched (core/words.c): messages it says
   can't match aren't read; made (and the index brought up to date) once per query and folder */
static struct { const DnQuery *q; u32 folder; u8 *mask; u32 upto; int none; } wix;
static int wix_skip(const DnMsg *m, u32 folder)
{
  DnFolder *f;
  if (wix.q != ui.q || wix.folder != folder) {
    dn_free(wix.mask);
    memset(&wix, 0, sizeof wix);
    wix.q = ui.q; wix.folder = folder;
    if ((f = dn_folder_get(ui.store, folder)) && !dn_wix_update(ui.store, f, NULL)) {
      if (dn_wix_filter(ui.store, f, ui.q, &wix.mask, &wix.upto)) wix.none = 1;
    } else wix.none = 1;
  }
  return !wix.none && wix.mask && m->id <= wix.upto && !wix.mask[m->id];
}
/* the search box's predicate: the query on the summary, or on the body when it asks for one */
static int keep_query(void *ctx, const DnMsg *m, u32 folder)
{
  DnMatchEnv env;
  DnBuf text, names;
  DnFolder *f;
  int r;
  memset(&env, 0, sizeof env);
  env.store = ui.store; env.now = dp_now(); env.tzoff = tzoff_; env.week_start = week_start_;
  if (!ui.q) return 1;
  if (!dn_query_wants_body(ui.q)) return dn_query_match(ui.q, m, &env);
  if (wix_skip(m, folder)) return 0;
  dn_buf_init(&text); dn_buf_init(&names);
  if ((f = dn_folder_get(ui.store, folder)) && !dn_msg_text(ui.store, f, m->id, &text, &names)) { env.body = dn_buf_str(&text); env.attnames = dn_buf_str(&names); }
  r = dn_query_match(ui.q, m, &env);
  dn_buf_free(&text); dn_buf_free(&names);
  return r;
}
static int is_under(u32 f, u32 top)
{
  int depth = 0;
  while (f && depth++ < 32) { DnFolder *x = dn_folder_get(ui.store, f); if (!x) return 0; if (x->id == top) return 1; f = x->parent; }
  return 0;
}
/* the sources: the folder, or the search's scope */
static void sources(void)
{
  DnFolder *f = dp_folder();
  int i;
  ml_clear_sources(&ui.lv);
  if (ui.searching && prefs.scope > 0) {
    cs_job_begin("Search");
    for (i = 0; i < ui.store->nfold; i++) {
      DnFolder *g = ui.store->fold[i];
      int take = prefs.scope == 3 || (prefs.scope == 2 && f && g->account == f->account) || (prefs.scope == 1 && f && is_under(g->id, f->id));
      if (!take || g->kind == FK_DELETED || g->kind == FK_JUNK) { if (!(prefs.scope == 1 && take)) continue; }
      if (cs_progress(i, ui.store->nfold)) break;
      if (!dn_folder_load(ui.store, g)) { ml_add_source(&ui.lv, g->msg, g->nmsg, g->id); pim_learn_folder(ui.store, g); }
    }
    cs_job_end();
  } else if (f && !dn_folder_load(ui.store, f)) { ml_add_source(&ui.lv, f->msg, f->nmsg, f->id); pim_learn_folder(ui.store, f); }
}
void dp_refresh_list(int rebuild)
{
  MlView *v = &ui.lv;
  v->sort = prefs.sort; v->descending = prefs.descending; v->grouped = prefs.groups; v->convs = prefs.convs;
  v->now = dp_now(); v->tzoff = tzoff_; v->week_start = week_start_; v->me = me_addrs;
  v->keep = ui.searching && ui.q ? keep_query : NULL;
  if (rebuild) {
    sources();
    if (ui.searching && ui.q && dn_query_wants_body(ui.q)) cs_job_begin("Search");
    if (ml_build(v)) dp_status("Not enough memory for the list.");
    if (ui.searching && ui.q && dn_query_wants_body(ui.q)) cs_job_end();
  } else ml_rows(v);
  if (mlist) {
    set(mlist, MUIA_MList_Empty, (ULONG)(ui.searching ? "We didn't find anything." : ui.lv.filter ? "Nothing matches the filter." : "We didn't find anything to show here."));
    DoMethod(mlist, MUIM_MList_Refresh);
  }
  status_counts();
  dp_refresh_states();
}
void dp_refresh_folders(void)
{
  u32 unread = 0;
  int i;
  fp_build(&ui.fv, ui.store);
  if (fpane) DoMethod(fpane, MUIM_FPane_Refresh);
  for (i = 0; i < ui.store->nfold; i++) if (ui.store->fold[i]->kind == FK_INBOX) unread += ui.store->fold[i]->unread;
  if (rail) set(rail, MUIA_Rail_Unread, unread);
}
static PimInvite invite;
static int have_invite;
const struct PimInvite *dp_invite(void) { return have_invite ? &invite : NULL; }
void dp_clear_message(void)
{
  have_invite = 0;
  if (readp) set(readp, MUIA_Read_Msg, 0);
  if (ui.doc) { dn_doc_free(ui.doc); ui.doc = NULL; }
  if (ui.mime_ok) { dn_mime_free(&ui.mime); ui.mime_ok = 0; }
  dn_buf_free(&ui.raw);
  ui.rfolder = ui.rid = 0;
}
void dp_select_folder(u32 id)
{
  DnFolder *f = dn_folder_get(ui.store, id);
  if (!f) return;
  if (ui.searching) { ui.searching = 0; if (ui.q) { dn_query_free(ui.q); ui.q = NULL; } wix.q = NULL; if (searchbox) set(searchbox, MUIA_String_Contents, (ULONG)""); }
  ui.folder = id;
  dp_clear_message();
  ml_select_none(&ui.lv);
  ui.lv.focus = -1;
  ui.lv.filter = ML_FILT_ALL;
  if (fpane && cs_get(fpane, MUIA_FPane_Folder) != id) set(fpane, MUIA_FPane_Folder, id);
  dp_refresh_list(1);
  /* the newest message selected and shown, as Outlook opens a folder */
  {
    int r;
    for (r = 0; r < ui.lv.nrow && ui.lv.row[r].kind == ML_GROUP; r++) ;
    if (r < ui.lv.nrow) { ml_select(&ui.lv, r, ML_SEL_ONLY); if (mlist) DoMethod(mlist, MUIM_MList_Refresh); dp_show_message(); }
  }
  dp_window_title();
}
/* the window's title: the folder shown, or the module (Calendar, People, Tasks) */
void dp_window_title(void)
{
  static char title[140];
  static const char *const mods[] = { "Calendar", "People", "Tasks" };
  char t[100];
  DnFolder *f = dn_folder_get(ui.store, ui.folder);
  if (!win) return;
  if (ui.module >= 1 && ui.module <= 3) cs_strlcpy(t, tr(mods[ui.module - 1]), sizeof t);
  else if (f) fp_folder_title(f, t, sizeof t);
  else cs_strlcpy(t, tr("Mail"), sizeof t);
  snprintf(title, sizeof title, "%s - Dispatch", t);
  set(win, MUIA_Window_Title, (ULONG)title);
}
int dp_selection(DnMsg **out, u32 *folders, int max)
{
  MlView *v = &ui.lv;
  int n = 0, i, k;
  for (i = 0; i < v->nitem && n < max; i++) {
    if (!v->sel[i]) continue;
    if (v->conv && v->cmember[v->cfirst[v->conv[i]]] == i && !ml_is_open_conv(v, v->conv[i])) {
      /* a closed conversation's head: the whole conversation */
      int c = v->conv[i];
      for (k = 0; k < v->cn[c] && n < max; k++) { out[n] = v->item[v->cmember[v->cfirst[c] + k]]; folders[n] = ml_folder_of(v, out[n]); n++; }
    } else { out[n] = v->item[i]; folders[n] = ml_folder_of(v, out[n]); n++; }
  }
  if (!n && v->focus >= 0 && ml_row_msg(v, v->focus)) { out[0] = ml_row_msg(v, v->focus); folders[0] = ml_folder_of(v, out[0]); n = 1; }
  return n;
}

/* ---------------------------------------------------------------- the reading pane */
static void addr_line(const char *src, char *out, int cap) { dp_l1(src ? src : "", out, cap); }
/* (round 4) an attachment's bytes: a part of the message, or a file inside its winmail.dat */
int dp_att_bytes(int code, DnBuf *out)
{
  dn_buf_clear(out);
  if (!ui.mime_ok) return DN_ENOTFOUND;
  if (DP_ATT_IS_TNEF(code)) {
    DnBuf t;
    DnTnefFile *tf;
    int nt, r = DN_ENOTFOUND;
    dn_buf_init(&t);
    if (!dn_part_bytes(&ui.mime, DP_ATT_PART(code), &t) && !dn_tnef_files(t.p ? t.p : "", t.n, &tf, &nt)) {
      if (DP_ATT_FILE(code) < nt) { r = dn_buf_add(out, t.p + tf[DP_ATT_FILE(code)].off, tf[DP_ATT_FILE(code)].n); }
      dn_tnef_free(tf, nt);
    }
    dn_buf_free(&t);
    return r;
  }
  return dn_part_bytes(&ui.mime, code, out);
}
/* (round 4) a picture of the message shown: a cid: part of its own or a data: address (base64);
   pictures on the web are never fetched */
static int read_img(int image, DnBuf *out)
{
  const DnImage *im;
  if (!ui.doc || image < 0 || image >= ui.doc->nimages || !ui.mime_ok) return 0;
  im = &ui.doc->images[image];
  if (!im->src) return 0;
  if (im->kind == DN_IMG_CID) {
    int p = dn_mime_by_cid(&ui.mime, im->src + (dn_casestarts(im->src, "cid:") ? 4 : 0));
    return p >= 0 && !dn_part_bytes(&ui.mime, p, out) && out->n > 0;
  }
  if (im->kind == DN_IMG_DATA) {
    const char *c = strchr(im->src, ',');
    if (!c || !dn_casestarts(im->src, "data:image/") || !dn_memcasemem(im->src, (size_t)(c - im->src), ";base64", 7)) return 0;
    return !dn_base64_decode(c + 1, strlen(c + 1), out) && out->n > 0;
  }
  return 0;
}
void dp_show_message(void)
{
  DnMsg *m = ml_row_msg(&ui.lv, ui.lv.focus);
  u32 fid = m ? ml_folder_of(&ui.lv, m) : 0;
  DnFolder *f = fid ? dn_folder_get(ui.store, fid) : NULL;
  ReadMsg *rm = &ui.rm;
  int i, n;
  if (m && f && m->id == ui.rid && fid == ui.rfolder) return;
  dp_clear_message();
  if (!m || !f || prefs.readpane == RP_OFF || ui.module) return;
  if (dn_msg_read(ui.store, f, m->id, &ui.raw)) { dp_status("The message could not be read."); return; }
  memset(rm, 0, sizeof *rm);
  if (dn_mime_parse(ui.raw.p, ui.raw.n, &ui.mime) == DN_OK) {
    DnBuf t;
    ui.mime_ok = 1;
    dn_buf_init(&t);
    if (ui.mime.html >= 0 && !dn_part_text(&ui.mime, ui.mime.html, &t)) dn_html_parse(t.p ? t.p : "", t.n, &ui.doc);
    else if (ui.mime.text >= 0 && !dn_part_text(&ui.mime, ui.mime.text, &t)) dn_text_doc(t.p ? t.p : "", t.n, &ui.doc);
    else dn_text_doc("", 0, &ui.doc);
    dn_buf_free(&t);
    n = dn_mime_attachments(&ui.mime, ui.att, NULL, 16);
    ui.natt = 0;
    for (i = 0; i < n; i++) {
      char *fn = dn_part_filename(&ui.mime, ui.att[i]);
      DnBuf b;
      dn_buf_init(&b);
      dn_part_bytes(&ui.mime, ui.att[i], &b);
      if (dn_tnef_sniff(b.p ? b.p : "", b.n)) {
        /* (round 4) Outlook's winmail.dat: the files inside it instead (DP_ATT_TNEF codes) */
        DnTnefFile *tf;
        int nt, k, part = ui.att[i];
        if (!dn_tnef_files(b.p, b.n, &tf, &nt) && nt) {
          for (k = 0; k < nt && ui.natt < 16; k++) {
            char *safe = dn_part_filename_of(tf[k].name);
            dp_l1(safe ? safe : "attachment", rm->att[ui.natt].name, sizeof rm->att[0].name);
            ml_format_size((u32)tf[k].n, rm->att[ui.natt].size);
            rm->att[ui.natt].part = DP_ATT_TNEF(part, k);
            ui.att[ui.natt++] = DP_ATT_TNEF(part, k);
            dn_free(safe);
          }
          dn_tnef_free(tf, nt);
          dn_buf_free(&b);
          dn_free(fn);
          continue;
        }
      }
      dp_l1(fn ? fn : "attachment", rm->att[ui.natt].name, sizeof rm->att[0].name);
      ml_format_size((u32)b.n, rm->att[ui.natt].size);
      rm->att[ui.natt].part = ui.att[i];
      ui.att[ui.natt++] = ui.att[i];
      dn_buf_free(&b);
      dn_free(fn);
    }
    rm->natt = ui.natt;
  }
  dp_l1(m->subject, rm->subject, sizeof rm->subject);
  {
    char nm[120], ad[120];
    dp_l1(m->from_name, nm, sizeof nm); dp_l1(m->from_addr, ad, sizeof ad);
    if (nm[0]) snprintf(rm->from, sizeof rm->from, "%s <%s>", nm, ad); else cs_strlcpy(rm->from, ad, sizeof rm->from);
  }
  if (ui.mime_ok) {
    char *to = dn_field_text(&ui.mime.top, "To"), *cc = dn_field_text(&ui.mime.top, "Cc");
    if (to) addr_line(to, rm->to, sizeof rm->to);
    if (cc) addr_line(cc, rm->cc, sizeof rm->cc);
    dn_free(to); dn_free(cc);
  } else addr_line(m->rcpt, rm->to, sizeof rm->to);
  ml_format_full_date(m->date ? m->date : m->received, tzoff_, rm->date);
  have_invite = pim_invite(ui.store, ui.raw.p, ui.raw.n, &invite) == DN_OK;
  rm->importance = DN_MSG_IMP(m);
  rm->invite = have_invite && invite.method == 2;
  rm->flagged = (m->flags & MF_FLAGGED) && !(m->flags & MF_COMPLETE);
  {
    static char info[220];
    info[0] = 0;
    if (have_invite) {
      char t[120], w[48];
      dp_l1(invite.title, t, sizeof t);
      ml_format_full_date(invite.start, tzoff_, w);
      snprintf(info, sizeof info, tr(invite.method == 2 ? "Meeting request: %s, %s." : invite.method == DN_ITIP_CANCEL ? "Meeting canceled: %s, %s." : "Meeting: %s, %s."), t, w);
      if (invite.method == 2 && invite.incal && invite.partstat != DN_PS_NEEDS_ACTION)
        cs_strlcpy(info + strlen(info), tr(invite.partstat == DN_PS_ACCEPTED ? " You accepted." : invite.partstat == DN_PS_TENTATIVE ? " You answered tentatively." : " You declined."), sizeof info - strlen(info));
      if (invite.method == DN_ITIP_REPLY || invite.method == DN_ITIP_COUNTER) {
        /* a reply to a meeting I organize: noted in the calendar */
        int what;
        char a[100];
        pim_invite_apply(ui.store, ui.raw.p, ui.raw.n, &what);
        dp_l1(invite.attendee, a, sizeof a);
        snprintf(info, sizeof info, tr(invite.method == DN_ITIP_COUNTER ? "%s proposes a new time for %s." : invite.partstat == DN_PS_ACCEPTED ? "%s accepted: %s." :
                                       invite.partstat == DN_PS_DECLINED ? "%s declined: %s." : "%s answered tentatively: %s."), a, t);
      }
      if (invite.method == DN_ITIP_CANCEL) { int what; pim_invite_apply(ui.store, ui.raw.p, ui.raw.n, &what); }
    } else if (rm->flagged && m->due) { char dd[48]; ml_format_full_date(m->due, tzoff_, dd); snprintf(info, sizeof info, tr("Follow up. Due by %s."), dd); }
    else if (rm->flagged) cs_strlcpy(info, tr("Follow up."), sizeof info);
    else if (m->flags & MF_ANSWERED) cs_strlcpy(info, tr("You replied to this message."), sizeof info);
    else if (m->flags & MF_FORWARDED) cs_strlcpy(info, tr("You forwarded this message."), sizeof info);
    else if (DN_MSG_IMP(m) == DN_IMP_HIGH) cs_strlcpy(info, tr("This message was sent with High importance."), sizeof info);
    else if (m->flags & MF_PARTIAL) cs_strlcpy(info, tr("Only the header of this message is here; the rest is on the server."), sizeof info);
    if (ui.mime_ok && (m->flags & MF_SIGNED) && !rm->invite) {
      /* (round 4) a signed message: whether the signature checks (core/smime.c) */
      DnSigInfo si;
      char who[100], when[16];
      DnTm tm;
      dn_time_split(dp_now(), 0, &tm);
      snprintf(when, sizeof when, "%04d%02d%02d%02d%02d%02d", tm.year, tm.month, tm.day, tm.hour, tm.min, tm.sec);
      if (!dn_smime_check(&ui.mime, when, &si) && si.kind != DN_SIG_NONE) {
        dp_l1(si.signer, who, sizeof who);
        if (si.kind == DN_SIG_PGP) cs_strlcpy(info, tr("Signed with OpenPGP (Dispatch doesn't check those)."), sizeof info);
        else if (si.ok == 0) snprintf(info, sizeof info, tr("Signed by %s, but it was changed after it was signed!"), who);
        else if (si.ok < 0) cs_strlcpy(info, tr("Signed, but the signature couldn't be checked."), sizeof info);
        else if (si.chain == CHAIN_TRUSTED && si.time_ok != 0) snprintf(info, sizeof info, tr("Signed by %s: the signature is good."), who);
        else snprintf(info, sizeof info, tr("Signed by %s: the signature is good; the certificate isn't one Dispatch can vouch for."), who);
      }
    }
    rm->info = info[0] ? info : NULL;
  }
  rm->doc = ui.doc;
  rm->img = read_img;
  rm->remote = ui.doc ? ui.doc->remote : 0;
  ui.rfolder = fid; ui.rid = m->id;
  set(readp, MUIA_Read_Msg, (ULONG)rm);
  if (prefs.markread && !(m->flags & MF_READ)) {
    mc_flags(ui.store, f, m->id, MF_READ, 0);
    DoMethod(mlist, MUIM_MList_Redraw);
    dp_refresh_folders();
    status_counts();
  }
}

/* ---------------------------------------------------------------- the reading pane's place */
static void place_reading(int pos)
{
  if (!mailgrp || pos == placed) return;
  DoMethod(mailgrp, MUIM_Group_InitChange);
  DoMethod(centre, MUIM_Group_InitChange);
  if (placed == RP_RIGHT) { DoMethod(mailgrp, OM_REMMEMBER, (ULONG)bal2); DoMethod(mailgrp, OM_REMMEMBER, (ULONG)readgrp); }
  else if (placed == RP_BOTTOM) { DoMethod(centre, OM_REMMEMBER, (ULONG)bal2); DoMethod(centre, OM_REMMEMBER, (ULONG)readgrp); }
  if (pos == RP_RIGHT) { DoMethod(mailgrp, OM_ADDMEMBER, (ULONG)bal2); DoMethod(mailgrp, OM_ADDMEMBER, (ULONG)readgrp); }
  else if (pos == RP_BOTTOM) { DoMethod(centre, OM_ADDMEMBER, (ULONG)bal2); DoMethod(centre, OM_ADDMEMBER, (ULONG)readgrp); }
  DoMethod(centre, MUIM_Group_ExitChange);
  DoMethod(mailgrp, MUIM_Group_ExitChange);
  placed = pos;
}
static void apply_layout(void)
{
  int i;
  cs_rb_simple = prefs.simplified;
  for (i = 0; i < RB_N; i++) if (ribbons[i]) { set(ribbons[i], MUIA_CsRibbon_Minimised, prefs.minimised); DoMethod(ribbons[i], MUIM_CsRibbon_Relayout); }
  set(fgroup, MUIA_ShowMe, prefs.folderpane);
  set(bal1, MUIA_ShowMe, prefs.folderpane);
  set(status, MUIA_ShowMe, prefs.statusbar);
  set(mlist, MUIA_MList_Mode, prefs.view);
  set(readp, MUIA_Read_Zoom, prefs.zoom);
  place_reading(prefs.readpane);
}

/* ---------------------------------------------------------------- the commands' states */
static int nsel(void) { DnMsg *m[2]; u32 f[2]; return dp_selection(m, f, 2); }
static int sel_flags_all(u32 flag)
{
  DnMsg *m[64]; u32 f[64];
  int n = dp_selection(m, f, 64), i;
  if (!n) return 0;
  for (i = 0; i < n; i++) if (!(m[i]->flags & flag)) return 0;
  return 1;
}
static int state(unsigned long id)
{
  int en = CSS_ENABLED, ck = 0;
  DnFolder *f = dp_folder();
  int mail = ui.module == 0, have = mail && nsel() > 0;
  if (pc_state(id, &en, &ck)) return en | (ck ? CSS_CHECKED : 0);
  switch (id) {
  /* need a message */
  case ID_DELETE: case ID_DELPERM: case ID_ARCHIVE: case ID_JUNKLIST: case ID_JUNK: case ID_NOTJUNK: case ID_BLOCK: case ID_NEVERBLOCK:
  case ID_NEVERBLOCKDOM: case ID_REPLY: case ID_REPLYALL: case ID_FORWARD: case ID_FWDATTACH: case ID_REPLYDEL: case ID_MOVELIST: case ID_MOVE:
  case ID_COPYTO: case ID_RULE_CREATE: case ID_RULE_ALWAYS: case ID_TOGGLEREAD: case ID_MARKREAD: case ID_MARKUNREAD: case ID_CATLIST:
  case ID_CLEARCATS: case ID_FOLLOWLIST: case ID_FLAG_TODAY: case ID_FLAG_TOMORROW: case ID_FLAG_THISWEEK: case ID_FLAG_NEXTWEEK: case ID_FLAG_NODATE:
  case ID_FLAG_CUSTOM: case ID_FLAG: case ID_COMPLETE: case ID_CLEARFLAG: case ID_REMINDER: case ID_SNOOZELIST: case ID_SNOOZE_LATER:
  case ID_SNOOZE_TOMORROW: case ID_SNOOZE_WEEKEND: case ID_SNOOZE_NEXTWEEK: case ID_FINDRELATED: case ID_FROMSENDER: case ID_ADDSENDER:
  case ID_VIEWSOURCE: case ID_RESEND: case ID_OPENMSG: case ID_SAVE_MSG: case ID_ADDTASK: case ID_REPLYMEETING:
    if (!have) en = 0;
    if (id == ID_NOTJUNK && have && f && f->kind != FK_JUNK) en = 0;
    if (id == ID_JUNK && have && f && f->kind == FK_JUNK) en = 0;
    break;
  case ID_PIN: if (!have) en = 0; else ck = sel_flags_all(MF_PINNED); break;
  case ID_SAVE_ATTACH: case ID_REMOVE_ATTACH: if (!ui.natt || !ui.rid) en = 0; break;
  case ID_SERVERSEARCH: if (!ui.searching || !f || !dn_imap_folder_synced(ui.store, f) || ui_sync_running() || prefs.offline) en = 0; break;
  case ID_SENDRECV: if (prefs.offline || ui_sync_running() || !ui_proto_available()) en = 0; break;
  case ID_CANCELALL: if (!ui_sync_running()) en = 0; break;
  case ID_OFFLINE: ck = prefs.offline; break;
  /* folders */
  case ID_FOLDER_RENAME: case ID_FOLDER_DELETE: case ID_FOLDER_MOVE: if (!f || f->kind != FK_CUSTOM) en = 0; break;
  case ID_FOLDER_NEW: case ID_MARKALLREAD: case ID_RUNRULES: case ID_EMPTY: case ID_FOLDER_PROPS: case ID_COMPACT: case ID_EXPORT_FOLDER:
    if (!f) en = 0; break;
  case ID_FAVORITE: if (!f) en = 0; else ck = (f->fflags & DN_FF_FAVORITE) != 0; break;
  case ID_UNDO: if (!un_can_undo(&ui.undo)) en = 0; break;
  case ID_REDO: if (!un_can_redo(&ui.undo)) en = 0; break;
  case ID_CUT: case ID_PASTE: en = 0; break;           /* (the main window has nothing to cut or paste into) */
  case ID_COPY: if (!ui.rid) en = 0; break;
  /* views */
  case ID_VIEW_COMPACT: ck = prefs.view == LV_COMPACT; break;
  case ID_VIEW_SINGLE: ck = prefs.view == LV_SINGLE; break;
  case ID_VIEW_PREVIEW: ck = prefs.view == LV_PREVIEW; break;
  case ID_CONVERSATIONS: ck = prefs.convs; break;
  case ID_GROUPS: ck = prefs.groups; break;
  case ID_PREVIEW_OFF: ck = prefs.view != LV_PREVIEW; break;
  case ID_PREVIEW_1: case ID_PREVIEW_2: case ID_PREVIEW_3: ck = prefs.view == LV_PREVIEW && prefs.preview == (int)(id - ID_PREVIEW_OFF); break;
  case ID_SORT_DATE: case ID_SORT_FROM: case ID_SORT_TO: case ID_SORT_SUBJECT: case ID_SORT_SIZE: case ID_SORT_IMPORTANCE: case ID_SORT_FLAG:
  case ID_SORT_CATEGORY: case ID_SORT_ATTACH: case ID_SORT_READ: {
    static const int keys[] = { DN_SORT_DATE, DN_SORT_FROM, DN_SORT_TO, DN_SORT_SUBJECT, DN_SORT_SIZE, DN_SORT_IMPORTANCE, DN_SORT_FLAG, DN_SORT_CATEGORY, DN_SORT_ATTACH, DN_SORT_READ };
    ck = prefs.sort == keys[id - ID_SORT_DATE];
    break;
  }
  case ID_FOLDERPANE: ck = prefs.folderpane; break;
  case ID_READ_RIGHT: case ID_READ_BOTTOM: case ID_READ_OFF: ck = prefs.readpane == (int)(id - ID_READ_RIGHT); break;
  case ID_DENSITY: ck = prefs.density; break;
  case ID_ZOOM_SMALL: case ID_ZOOM_NORMAL: case ID_ZOOM_LARGE: ck = prefs.zoom == (int)(id - ID_ZOOM_SMALL); break;
  case ID_SIMPLIFIED: ck = prefs.simplified; break;
  case ID_MINIMISE: ck = prefs.minimised; break;
  case ID_STATUSBAR: ck = prefs.statusbar; break;
  case ID_DARK: ck = prefs.dark; break;
  case ID_FILTER_ALL: case ID_FILTER_UNREAD: case ID_FILTER_FLAGGED: case ID_FILTER_ATTACH: case ID_FILTER_IMPORTANT: case ID_FILTER_TOME:
  case ID_FILTER_CATEGORIZED: ck = ui.lv.filter == (int)(id - ID_FILTER_ALL); break;
  case ID_GO_MAIL: case ID_GO_CAL: case ID_GO_PEOPLE: case ID_GO_TASKS: ck = ui.module == (int)(id - ID_GO_MAIL); break;
  case ID_SEARCHING: ck = ui.searching; break;
  case ID_SCOPE_FOLDER: case ID_SCOPE_SUB: case ID_SCOPE_MAILBOX: case ID_SCOPE_ALL: ck = prefs.scope == (int)(id - ID_SCOPE_FOLDER); break;
  case ID_CLOSESEARCH: if (!ui.searching) en = 0; break;
  case ID_RECENTLIST: if (!ui.nrecent) en = 0; break;
  case ID_CAL_DAY: case ID_CAL_WORKWEEK: case ID_CAL_WEEK: case ID_CAL_MONTH: ck = pimv[1] && (int)cs_get(pimv[1], MUIA_Pim_View) == (int)(id - ID_CAL_DAY); break;
  case ID_TASK_F_ACTIVE: case ID_TASK_F_ALL: case ID_TASK_F_COMPLETED: case ID_TASK_F_TODAY: case ID_TASK_F_OVERDUE:
    ck = pimv[3] && (int)cs_get(pimv[3], MUIA_Pim_View) == (int)(id - ID_TASK_F_ACTIVE); break;
  case ID_ACC_REMOVE: if (ui.store->nacc < 2) en = 0; break;
  }
  if (id >= ID_C_SEND && id <= ID_C_HILITELIST) return compose_state(id);
  return en | (ck ? CSS_CHECKED : 0);
}
void dp_refresh_states(void)
{
  int i;
  for (i = 0; i < RB_N; i++) if (ribbons[i]) DoMethod(ribbons[i], MUIM_CsRibbon_Refresh);
  if (strip) cs_menu_update(strip);
}

/* ---------------------------------------------------------------- modules */
static void show_module(int m)
{
  if (m < 0 || m > 3) return;
  ui.module = m;
  set(modpage, MUIA_Group_ActivePage, m);
  set(ribbonpage, MUIA_Group_ActivePage, m);
  if (cs_get(rail, MUIA_Rail_Active) != (ULONG)m) set(rail, MUIA_Rail_Active, m);
  if (m && pimv[m]) DoMethod(pimv[m], MUIM_Pim_Refresh);
  dp_window_title();
  dp_refresh_states();
}

void dp_show_module(int m) { show_module(m); }

/* ---------------------------------------------------------------- the search */
static void search_run(const char *q)
{
  char u[512];
  DnBuf b;
  int i;
  if (!q || !q[0]) { dp_command(ID_CLOSESEARCH, -1); return; }
  dn_buf_init(&b);
  dn_latin1_to_utf8(q, strlen(q), &b);
  cs_strlcpy(u, dn_buf_str(&b), sizeof u);
  dn_buf_free(&b);
  if (ui.q) { dn_query_free(ui.q); ui.q = NULL; } wix.q = NULL;
  if (dn_query_parse(u, &ui.q)) { dp_status("Not enough memory for the search."); return; }
  ui.searching = 1;
  cs_strlcpy(ui.query, q, sizeof ui.query);
  /* the recent searches, the newest first, each once */
  for (i = 0; i < ui.nrecent && strcmp(ui.recent[i], q); i++) ;
  if (i == ui.nrecent && ui.nrecent < 10) ui.nrecent++;
  if (i >= 10) i = 9;
  memmove(ui.recent[1], ui.recent[0], (size_t)i * sizeof ui.recent[0]);
  cs_strlcpy(ui.recent[0], q, sizeof ui.recent[0]);
  {
    const char *labs[10];
    unsigned long ids[10];
    for (i = 0; i < ui.nrecent; i++) { labs[i] = ui.recent[i]; ids[i] = ID_RECENT_FIRST + i; }
    dc_set_list(ID_RECENTLIST, labs, ids, ui.nrecent);
  }
  dp_clear_message();
  ml_select_none(&ui.lv); ui.lv.focus = -1;
  dp_refresh_list(1);
  set(ribbons[RB_MAIL], MUIA_CsRibbon_Tab, 5);
  dp_status("%d found.", ui.lv.nitem);
}
/* a Refine button: its term added to the box's query */
static void refine(const char *term)
{
  char q[300];
  const char *cur = (const char *)cs_get(searchbox, MUIA_String_Contents);
  snprintf(q, sizeof q, "%s%s%s", cur && cur[0] ? cur : "", cur && cur[0] ? " " : "", term);
  set(searchbox, MUIA_String_Contents, (ULONG)q);
  if (term[strlen(term) - 1] == ':') { set(win, MUIA_Window_ActiveObject, (ULONG)searchbox); return; }
  search_run(q);
}

/* ---------------------------------------------------------------- the lists that change */
static void fill_lists(void)
{
  static char labs[24][48];
  const char *lp[24];
  unsigned long ids[24];
  int i, n = 0;
  /* Move: the folders lately moved to (the account's standard ones here), then Other Folder... */
  {
    DnFolder *f = dp_folder();
    static const int kinds[] = { FK_INBOX, FK_ARCHIVE, FK_DELETED, FK_JUNK };
    for (i = 0; i < 4 && f; i++) {
      DnFolder *g = dn_folder_of_kind(ui.store, f->account, kinds[i]);
      if (!g || g->id == f->id) continue;
      fp_folder_title(g, labs[n], sizeof labs[n]);
      lp[n] = labs[n]; ids[n] = 0x10000000UL | g->id; n++;
    }
    cs_strlcpy(labs[n], tr("Other Folder..."), sizeof labs[n]); lp[n] = labs[n]; ids[n++] = ID_MOVE;
    cs_strlcpy(labs[n], tr("Copy to Folder..."), sizeof labs[n]); lp[n] = labs[n]; ids[n++] = ID_COPYTO;
    dc_set_list(ID_MOVELIST, lp, ids, n);
  }
  /* Categorize: the categories, then Clear All and All Categories */
  n = 0;
  for (i = 0; i < DN_MAX_CATS && n < 20; i++)
    if (ui.store->cat[i].name) { dp_l1(ui.store->cat[i].name, labs[n], sizeof labs[n]); lp[n] = labs[n]; ids[n++] = ID_CAT_FIRST + i; }
  cs_strlcpy(labs[n], tr("Clear All Categories"), sizeof labs[n]); lp[n] = labs[n]; ids[n++] = ID_CLEARCATS;
  cs_strlcpy(labs[n], tr("All Categories..."), sizeof labs[n]); lp[n] = labs[n]; ids[n++] = ID_CATS_ALL;
  dc_set_list(ID_CATLIST, lp, ids, n);
}

/* ---------------------------------------------------------------- Send/Receive, stepped from the loop */
static DnTime next_check;
static int ask_password(void *ctx, const DnAccount *a, const char *what, char *out, int cap) { return dlg_password(a, what, out, cap); }
static void sync_start(u32 account)
{
  int r = ui_sync_start(ui.store, account, 0);
  if (r == DN_OK) dp_status("Send/Receive...");
  else if (r == DN_ENONET) dp_status("No TCP/IP stack is running.");
  else if (r == DN_ENOTFOUND) dp_status("No account has a server to send or receive with: File > Account Settings.");
  status_counts();
  dp_refresh_states();
}
/* one step of a Send/Receive that runs; at the end the folders and list again and what came of it */
static void sync_step(void)
{
  UiSyncResult res;
  if (!ui_sync_running()) return;
  if (ui_sync_step(ui.store, &res) == DN_EAGAIN) { progress_refresh(0); return; }
  progress_refresh(1);
  dn_store_save(ui.store);
  dp_refresh_folders();
  if (!ui.searching) { u32 keep = ui.rid; dp_refresh_list(1); if (!keep) dp_show_message(); }
  if (res.dav) pc_refresh_all();
  if (res.searched) {
    /* More Results on the Server: the search shown again, with what came down */
    if (ui.searching) search_run(ui.query);
    if (res.errors) dp_status("Send/Receive: %s", res.message);
    else dp_status("The server has %d matching messages; %d more are here now.", res.found, res.brought);
  } else if (res.errors) dp_status("Send/Receive: %s", res.message);
  else if (res.dav && (res.davdown || res.davup)) dp_status("Send/Receive is done: %d new, %d sent; calendars and contacts: %d in, %d out.", res.received, res.sent, res.davdown, res.davup);
  else if (res.junked || res.autoreplied) dp_status("Send/Receive is done: %d new (%d to Junk Email), %d sent, %d automatic replies.", res.received, res.junked, res.sent, res.autoreplied);
  else dp_status("Send/Receive is done: %d new, %d sent.", res.received, res.sent);
  status_counts();
  dp_refresh_states();
}
/* the accounts checked by themselves every sync.minutes (File > Options) */
static void sync_timer(void)
{
  DnTime now = dp_now();
  long mins = ui.store->nacc ? dn_kv_int(&ui.store->acc[ui.store->nacc - 1]->kv, "sync.minutes", 10) : 0;
  static DnTime released;
  if (prefs.offline || ui_sync_running()) return;
  /* Delay Delivery: a message held in an Outbox whose time has come goes at once */
  if (!released) released = now;
  if (now >= released + 30) {                          /* (looked at every half minute) */
    int due = dn_outbox_released(ui.store, 0, released, now);
    released = now;
    if (due && ui_proto_available() && ui_sync_start(ui.store, 0, 1) == DN_OK) { dp_status("Sending..."); dp_refresh_states(); return; }
  }
  if (mins <= 0) return;
  if (!next_check) { next_check = now + (DnTime)mins * 60; return; }
  if (now < next_check) return;
  next_check = now + (DnTime)mins * 60;
  if (ui_proto_available()) sync_start(0);
}

/* ---------------------------------------------------------------- commands */
static void toggle(int *p) { *p = !*p; }
/* openurl.library's URL_OpenA (its first call, -30): the web browser the user set up opens an address */
ULONG url_open(__reg("a6") struct Library *base, __reg("a0") STRPTR url, __reg("a1") struct TagItem *tags) = "\tjsr\t-30(a6)";
void dp_command(ULONG id, LONG value)
{
  DnFolder *f = dp_folder();
  CS_LOG("command %lu (%ld)", id, value);
  if (id == ID_MOVELIST || id == ID_CATLIST || id == ID_RECENTLIST) fill_lists();
  /* a list's entry stands for its own command */
  {
    unsigned long t = dc_list_target(id, value);
    if (t & 0x10000000UL) { mc_move_to(t & 0x0FFFFFFFUL, 0); return; }
    if (t != id) { dp_command(t, -1); return; }
  }
  if (compose_event(id, value)) return;
  if (progress_event(id)) return;
  if (pc_command(id, value)) { dp_refresh_states(); return; }   /* calendar, people, tasks (pimcmd.c) */
  if (id >= ID_CAT_FIRST && id < ID_CAT_FIRST + 32) { mc_categorize((int)(id - ID_CAT_FIRST)); return; }
  if (id >= ID_RECENT_FIRST && id < ID_RECENT_FIRST + 10) {
    int i = (int)(id - ID_RECENT_FIRST);
    if (i < ui.nrecent) { char q[128]; cs_strlcpy(q, ui.recent[i], sizeof q); set(searchbox, MUIA_String_Contents, (ULONG)q); search_run(q); }
    return;
  }
  switch (id) {
  case ID_QUIT: break;
  case ID_FILEPAGE: case ID_INFO: case ID_ACCOUNT_PAGE: backstage_show(id == ID_FILEPAGE ? ID_INFO : id); break;
  case ID_BACKSTAGE: backstage_pick((ULONG)value); break;
  case ID_ABOUT: dlg_about(); break;
  case ID_OPTIONS: dlg_options(); apply_layout(); dp_refresh_list(0); break;
  case ID_ACC_ADD: if (dlg_account(NULL, 1)) { make_me(); dp_refresh_folders(); backstage_refresh(); } break;
  case ID_ACC_EDIT: if (dlg_account(dp_account(), 0)) { make_me(); dp_refresh_folders(); backstage_refresh(); } break;
  case ID_ACC_REMOVE: {
    DnAccount *a = dp_account();
    char nm[100];
    if (!a || ui.store->nacc < 2) break;
    dp_l1(a->name, nm, sizeof nm);
    if (cs_ask("_Remove|_Cancel", "Remove the account %s and all its mail from this computer?", nm) == 1) {
      u32 keep = 0;
      int i;
      dp_clear_message();
      ml_clear_sources(&ui.lv); ml_build(&ui.lv);
      for (i = 0; i < ui.store->nfold; i++) if (ui.store->fold[i]->account == a->id) un_forget_folder(&ui.undo, ui.store->fold[i]->id);
      dn_account_remove(ui.store, a->id);
      dn_store_save(ui.store);
      for (i = 0; i < ui.store->nfold && !keep; i++) if (ui.store->fold[i]->kind == FK_INBOX) keep = ui.store->fold[i]->id;
      ui.folder = 0;
      dp_refresh_folders();
      if (keep) dp_select_folder(keep);
      backstage_refresh();
    }
    break;
  }
  case ID_STORE_SAVE: dn_store_save_force(ui.store); dp_status("The mailbox is saved."); break;
  case ID_STORE_OPEN: {
    char path[256];
    cs_strlcpy(path, ui.store->dir, sizeof path);
    if (cs_file_request(0, "Open Mailbox", path, sizeof path, NULL)) {
      DnStore *s = NULL;
      char *p = (char *)PathPart((STRPTR)path);
      *p = 0;
      if (dn_store_open(path, &s) == DN_OK) {
        dp_clear_message();
        ml_clear_sources(&ui.lv); ml_build(&ui.lv);
        un_free(&ui.undo); un_init(&ui.undo);
        pim_close();
        dn_store_close(ui.store);
        ui.store = s;
        if (!s->nacc) dn_account_add(s, DN_ACC_LOCAL, "On This Computer", "");
        make_me(); ui.folder = 0; dp_refresh_folders();
        { int i; for (i = 0; i < s->nfold; i++) if (s->fold[i]->kind == FK_INBOX) { dp_select_folder(s->fold[i]->id); break; } }
      } else dp_status("That drawer holds no mailbox Dispatch can open.");
    }
    break;
  }
  case ID_IMPORT: mc_import(0); break;
  case ID_IMPORT_TREE: mc_import(1); break;
  case ID_EXPORT_FOLDER: mc_export_folder(); break;
  case ID_STORE_SAVEAS: mc_save_mailbox_as(); break;
  case ID_AUTOREPLY: dlg_auto_replies(); break;
  case ID_SAVE_MSG: mc_save_message(); break;
  case ID_SAVE_ATTACH: mc_save_attachments(-1, 0); break;
  case ID_SIGNATURES: dlg_signatures(); break;
  case ID_RULES: case ID_RULE_DELETE: case ID_RULE_ENABLE: dlg_rules(); break;
  /* edit */
  case ID_UNDO: mc_undo(0); break;
  case ID_REDO: mc_undo(1); break;
  case ID_COPY: DoMethod(readp, MUIM_Read_Copy); dp_status("The message's text is on the clipboard."); break;
  case ID_SELECTALL: ml_select_all(&ui.lv); DoMethod(mlist, MUIM_MList_Redraw); dp_refresh_states(); break;
  case ID_TELLME: cs_tellme_open(ribbons[ui.module]); break;
  case ID_KEYTIPS: DoMethod(ribbons[ui.module], MUIM_CsRibbon_KeyTips); break;
  /* new */
  case ID_NEWMAIL: case ID_NEWMAIL_WINDOW: compose_open(CM_NEW, NULL, 0, NULL); break;
  /* (New Appointment ... Tasks, meetings, reminders: pimcmd.c) */
  case ID_TASK_F_ACTIVE: case ID_TASK_F_ALL: case ID_TASK_F_COMPLETED: case ID_TASK_F_TODAY: case ID_TASK_F_OVERDUE:
    show_module(3); set(pimv[3], MUIA_Pim_View, (ULONG)(id - ID_TASK_F_ACTIVE)); break;
  /* the calendar's views and days */
  case ID_CAL_DAY: case ID_CAL_WORKWEEK: case ID_CAL_WEEK: case ID_CAL_MONTH: show_module(1); set(pimv[1], MUIA_Pim_View, (ULONG)(id - ID_CAL_DAY)); break;
  case ID_CAL_TODAY: show_module(1); set(pimv[1], MUIA_Pim_Day, (ULONG)dn_local_day(dp_now(), tzoff_)); break;
  case ID_CAL_NEXT7: show_module(1); SetAttrs(pimv[1], MUIA_Pim_View, 2, MUIA_Pim_Day, (ULONG)dn_local_day(dp_now(), tzoff_), TAG_DONE); break;
  case ID_CAL_BACK: case ID_CAL_FWD:
    show_module(1);
    set(pimv[1], MUIA_Pim_Day, (ULONG)dn_view_step((int)cs_get(pimv[1], MUIA_Pim_View), (long)cs_get(pimv[1], MUIA_Pim_Day), id == ID_CAL_FWD ? 1 : -1));
    break;
  case ID_CAL_GOTO: {
    DnTime t = dp_now();
    show_module(1);
    if (dlg_date("Go to Date", &t)) set(pimv[1], MUIA_Pim_Day, (ULONG)dn_local_day(t, tzoff_));
    break;
  }
  /* messages */
  case ID_DELETE: if (f && f->kind == FK_DELETED) mc_delete_perm(); else mc_move_kind(FK_DELETED, "Delete"); break;
  case ID_DELPERM: mc_delete_perm(); break;
  case ID_ARCHIVE: mc_move_kind(FK_ARCHIVE, "Archive"); break;
  case ID_JUNK: mc_move_kind(FK_JUNK, "Move to Junk"); break;
  case ID_NOTJUNK: mc_move_kind(FK_INBOX, "Not Junk"); break;
  case ID_BLOCK: mc_block_sender(0); break;
  case ID_NEVERBLOCK: mc_block_sender(1); break;
  case ID_NEVERBLOCKDOM: mc_block_sender(2); break;
  case ID_JUNKOPTS: dlg_junk_options(); break;
  case ID_REPLY: case ID_REPLYALL: case ID_FORWARD: case ID_FWDATTACH: case ID_RESEND: case ID_REPLYDEL: case ID_OPENMSG: {
    DnMsg *m[1]; u32 fo[1];
    if (dp_selection(m, fo, 1) < 1) break;
    if (id == ID_OPENMSG) {
      DnFolder *g = dn_folder_get(ui.store, fo[0]);
      if (g && (g->kind == FK_DRAFTS || (m[0]->flags & MF_DRAFT))) compose_open(CM_DRAFT, g, m[0]->id, NULL);
      else dlg_message_window(g, m[0]->id);
      break;
    }
    compose_open(id == ID_REPLY || id == ID_REPLYDEL ? CM_REPLY : id == ID_REPLYALL ? CM_REPLYALL : id == ID_FORWARD ? CM_FORWARD :
                 id == ID_FWDATTACH ? CM_FWDATTACH : CM_RESEND, dn_folder_get(ui.store, fo[0]), m[0]->id, NULL);
    if (id == ID_REPLYDEL) mc_move_kind(FK_DELETED, "Reply and Delete");
    break;
  }
  case ID_MOVE: { u32 to = dlg_pick_folder("Move Items", ui.folder); if (to) mc_move_to(to, 0); break; }
  case ID_COPYTO: { u32 to = dlg_pick_folder("Copy Items", ui.folder); if (to) mc_move_to(to, 1); break; }
  case ID_RULE_CREATE: case ID_RULE_ALWAYS: { DnMsg *m[1]; u32 fo[1]; if (dp_selection(m, fo, 1)) dlg_rule_from_message(m[0], id == ID_RULE_ALWAYS); break; }
  case ID_TOGGLEREAD: mc_toggle_read(); break;
  case ID_MARKREAD: mc_mark(MF_READ, 0, "Mark as Read"); break;
  case ID_MARKUNREAD: mc_mark(0, MF_READ, "Mark as Unread"); break;
  case ID_CLEARCATS: mc_categorize(-1); break;
  case ID_CATS_ALL: case ID_CAT_NEW: case ID_CAT_RENAME: case ID_CAT_DELETE: dlg_categories(); DoMethod(mlist, MUIM_MList_Redraw); break;
  case ID_FLAG_TODAY: case ID_FLAG_TOMORROW: case ID_FLAG_THISWEEK: case ID_FLAG_NEXTWEEK: case ID_FLAG_NODATE: case ID_FLAG_CUSTOM:
  case ID_FLAG: case ID_COMPLETE: case ID_CLEARFLAG: case ID_REMINDER: mc_flag((int)id); break;
  case ID_SNOOZE_LATER: case ID_SNOOZE_TOMORROW: case ID_SNOOZE_WEEKEND: case ID_SNOOZE_NEXTWEEK: mc_snooze((int)id); break;
  case ID_PIN: mc_mark(sel_flags_all(MF_PINNED) ? 0 : MF_PINNED, sel_flags_all(MF_PINNED) ? MF_PINNED : 0, "Pin"); dp_refresh_list(1); break;
  case ID_FINDRELATED: case ID_FROMSENDER: {
    DnMsg *m[1]; u32 fo[1];
    char q[200], a[120];
    if (dp_selection(m, fo, 1) < 1) break;
    if (id == ID_FROMSENDER) snprintf(q, sizeof q, "from:%s", dp_l1(m[0]->from_addr, a, sizeof a));
    else snprintf(q, sizeof q, "subject:\"%s\"", dp_l1(dn_subject_base(m[0]->subject), a, sizeof a));
    prefs.scope = 2;
    set(searchbox, MUIA_String_Contents, (ULONG)q);
    search_run(q);
    break;
  }
  case ID_VIEWSOURCE: mc_view_source(); break;
  /* Send / Receive */
  case ID_SENDRECV: sync_start(0); break;
  case ID_PROGRESS: progress_open(); break;
  case ID_CANCELALL: ui_sync_cancel(); break;
  case ID_OFFLINE: toggle(&prefs.offline); if (prefs.offline) ui_sync_cancel(); status_counts(); break;
  /* folders */
  case ID_FOLDER_NEW: mc_folder_new(); break;
  case ID_FOLDER_RENAME: mc_folder_rename(); break;
  case ID_FOLDER_MOVE: mc_folder_move(); break;
  case ID_FOLDER_DELETE: mc_folder_delete(); break;
  case ID_FOLDER_GOTO: { u32 to = dlg_pick_folder("Go to Folder", ui.folder); if (to) { show_module(0); dp_select_folder(to); } break; }
  case ID_MARKALLREAD: mc_mark_all_read(); break;
  case ID_RUNRULES: mc_run_rules(); break;
  case ID_EMPTY: mc_empty_folder(); break;
  case ID_COMPACT: mc_compact(); break;
  case ID_FAVORITE: if (f) { f->fflags ^= DN_FF_FAVORITE; dn_store_touch(ui.store); dn_store_save(ui.store); dp_refresh_folders(); } break;
  case ID_FOLDER_PROPS: if (f) dlg_folder_props(f); break;
  /* view */
  case ID_VIEW_COMPACT: case ID_VIEW_SINGLE: case ID_VIEW_PREVIEW: prefs.view = (int)(id - ID_VIEW_COMPACT); set(mlist, MUIA_MList_Mode, prefs.view); break;
  case ID_RESETVIEW:
    prefs.view = LV_COMPACT; prefs.sort = DN_SORT_DATE; prefs.descending = 1; prefs.groups = 1; prefs.convs = 0; prefs.preview = 1; prefs.density = 0;
    ui.lv.filter = ML_FILT_ALL;
    set(mlist, MUIA_MList_Mode, prefs.view);
    dp_refresh_list(1);
    break;
  case ID_CONVERSATIONS: toggle(&prefs.convs); dp_refresh_list(1); break;
  case ID_GROUPS: toggle(&prefs.groups); dp_refresh_list(1); break;
  case ID_PREVIEW_OFF: prefs.view = LV_COMPACT; set(mlist, MUIA_MList_Mode, prefs.view); break;
  case ID_PREVIEW_1: case ID_PREVIEW_2: case ID_PREVIEW_3:
    prefs.preview = (int)(id - ID_PREVIEW_OFF);
    if (prefs.view == LV_PREVIEW) DoMethod(mlist, MUIM_MList_Refresh); else { prefs.view = LV_PREVIEW; set(mlist, MUIA_MList_Mode, prefs.view); }
    break;
  case ID_SORT_DATE: case ID_SORT_FROM: case ID_SORT_TO: case ID_SORT_SUBJECT: case ID_SORT_SIZE: case ID_SORT_IMPORTANCE: case ID_SORT_FLAG:
  case ID_SORT_CATEGORY: case ID_SORT_ATTACH: case ID_SORT_READ: {
    static const int keys[] = { DN_SORT_DATE, DN_SORT_FROM, DN_SORT_TO, DN_SORT_SUBJECT, DN_SORT_SIZE, DN_SORT_IMPORTANCE, DN_SORT_FLAG, DN_SORT_CATEGORY, DN_SORT_ATTACH, DN_SORT_READ };
    int k = keys[id - ID_SORT_DATE];
    if (prefs.sort == k) prefs.descending = !prefs.descending;
    else { prefs.sort = k; prefs.descending = k == DN_SORT_DATE || k == DN_SORT_SIZE || k == DN_SORT_IMPORTANCE; }
    dp_refresh_list(1);
    break;
  }
  case ID_REVERSE: prefs.descending = !prefs.descending; dp_refresh_list(1); break;
  case ID_COLLAPSE_GROUP: case ID_EXPAND_GROUP: {
    int r = ui.lv.focus;
    while (r > 0 && ui.lv.row[r].kind != ML_GROUP) r--;
    if (r >= 0 && r < ui.lv.nrow && ui.lv.row[r].kind == ML_GROUP && (id == ID_EXPAND_GROUP) == !(ui.lv.row[r].flags & ML_F_EXPANDED)) ml_toggle(&ui.lv, r);
    DoMethod(mlist, MUIM_MList_Redraw);
    break;
  }
  case ID_COLLAPSE_ALL: case ID_EXPAND_ALL: ml_expand_all(&ui.lv, id == ID_EXPAND_ALL); DoMethod(mlist, MUIM_MList_Refresh); break;
  case ID_FOLDERPANE: toggle(&prefs.folderpane); apply_layout(); break;
  case ID_READ_RIGHT: case ID_READ_BOTTOM: case ID_READ_OFF: prefs.readpane = (int)(id - ID_READ_RIGHT); apply_layout(); if (prefs.readpane != RP_OFF) dp_show_message(); else dp_clear_message(); break;
  case ID_DENSITY: toggle(&prefs.density); DoMethod(mlist, MUIM_MList_Refresh); DoMethod(fpane, MUIM_FPane_Refresh); break;
  case ID_ZOOM_SMALL: case ID_ZOOM_NORMAL: case ID_ZOOM_LARGE: prefs.zoom = (int)(id - ID_ZOOM_SMALL); set(readp, MUIA_Read_Zoom, prefs.zoom); break;
  case ID_SIMPLIFIED: toggle(&prefs.simplified); apply_layout(); break;
  case ID_MINIMISE: toggle(&prefs.minimised); apply_layout(); break;
  case ID_STATUSBAR: toggle(&prefs.statusbar); apply_layout(); break;
  case ID_DARK: toggle(&prefs.dark); cs_theme_set_dark(prefs.dark); cs_redraw_window(); break;
  case ID_FILTER_ALL: case ID_FILTER_UNREAD: case ID_FILTER_FLAGGED: case ID_FILTER_ATTACH: case ID_FILTER_IMPORTANT: case ID_FILTER_TOME:
  case ID_FILTER_CATEGORIZED:
    ui.lv.filter = (int)(id - ID_FILTER_ALL) == ui.lv.filter && id != ID_FILTER_ALL ? ML_FILT_ALL : (int)(id - ID_FILTER_ALL);
    dp_refresh_list(1);
    break;
  /* modules */
  case ID_GO_MAIL: case ID_GO_CAL: case ID_GO_PEOPLE: case ID_GO_TASKS: show_module((int)(id - ID_GO_MAIL)); break;
  case ID_RAILCHG: show_module((int)cs_get(rail, MUIA_Rail_Active)); break;
  /* search */
  case ID_SEARCH: show_module(0); set(win, MUIA_Window_ActiveObject, (ULONG)searchbox); break;
  case ID_SEARCHGO: search_run((const char *)cs_get(searchbox, MUIA_String_Contents)); break;
  case ID_SERVERSEARCH: {
    /* the words of the search (a field's value when it has one: "from:ada" looks for "ada") */
    char w[200] = "", t[200];
    const char *p = ui.query;
    DnBuf u;
    int r;
    while (p && *p) {
      size_t n;
      while (*p == ' ') p++;
      n = strcspn(p, " ");
      if (n && n < sizeof t) {
        const char *c;
        memcpy(t, p, n); t[n] = 0;
        c = strchr(t, ':') ? strchr(t, ':') + 1 : t;
        if (*c == '"') c++;
        if (*c && strlen(w) + strlen(c) + 2 < sizeof w) { if (w[0]) strcat(w, " "); strcat(w, c); }
        if (w[0] && w[strlen(w) - 1] == '"') w[strlen(w) - 1] = 0;
      }
      p += n;
    }
    if (!w[0] || !f) break;
    dn_buf_init(&u);
    dn_latin1_to_utf8(w, strlen(w), &u);
    r = ui_server_search(ui.store, f->id, dn_buf_str(&u));
    dn_buf_free(&u);
    if (r == DN_OK) dp_status("Searching the server for \"%s\"...", w);
    else if (r == DN_ENONET) dp_status("No TCP/IP stack is running.");
    else dp_status("Only a folder on an IMAP server can be searched there.");
    dp_refresh_states();
    break;
  }
  case ID_CLOSESEARCH:
    if (ui.searching) { u32 fo = ui.folder; ui.searching = 0; set(searchbox, MUIA_String_Contents, (ULONG)""); ui.folder = 0; dp_select_folder(fo); set(ribbons[RB_MAIL], MUIA_CsRibbon_Tab, 0); }
    break;
  case ID_SCOPE_FOLDER: case ID_SCOPE_SUB: case ID_SCOPE_MAILBOX: case ID_SCOPE_ALL:
    prefs.scope = (int)(id - ID_SCOPE_FOLDER);
    if (ui.searching) search_run(ui.query);
    break;
  case ID_REF_FROM: refine("from:"); break;
  case ID_REF_SUBJECT: refine("subject:"); break;
  case ID_REF_ATTACH: refine("has:attachment"); break;
  case ID_REF_CATEGORIZED: refine("category:*"); break;
  case ID_REF_UNREAD: refine("is:unread"); break;
  case ID_REF_FLAGGED: refine("is:flagged"); break;
  case ID_REF_IMPORTANT: refine("is:important"); break;
  /* help */
  case ID_WHATSNEW: dlg_whats_new(); break;
  case ID_HELP: {
    BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    if (in) {
      if (SystemTags((STRPTR)"Run >NIL: SYS:Utilities/MultiView PROGDIR:README.md", SYS_Input, in, SYS_Output, 0, TAG_DONE) == -1) Close(in);
    }
    break;
  }
  /* the classes' reports */
  case ID_FOLDERCHG: {
    /* a click in the folder pane; the folder set by the program itself (queued) changes nothing */
    u32 f = (u32)cs_get(fpane, MUIA_FPane_Folder);
    if (f && (f != ui.folder || ui.searching)) { show_module(0); dp_select_folder(f); }
    break;
  }
  case ID_LISTCHG: dp_show_message(); dp_refresh_states(); break;
  case ID_LISTOPEN: dp_command(ID_OPENMSG, -1); break;
  case ID_HEADERCLICK: {
    LONG v = value;
    if (v >= 100 && v < 100 + ML_FILT_COUNT) { ui.lv.filter = (int)(v - 100); dp_refresh_list(1); }
    else if (v == 200) dp_command(ID_REVERSE, -1);
    else if (v == 201) DoMethod(ribbons[RB_MAIL], MUIM_CsRibbon_Open, ID_ARRANGELIST);
    else if (v >= 1 && v <= MLC_N) {
      int k = ml_column_sort((int)v - 1);
      if (k == prefs.sort) prefs.descending = !prefs.descending; else { prefs.sort = k; prefs.descending = k == DN_SORT_DATE || k == DN_SORT_SIZE; }
      dp_refresh_list(1);
    }
    break;
  }
  case ID_READLINK: {
    LONG k = value;
    if (ui.doc && k >= 0 && k < ui.doc->nlinks) {
      char u[300];
      dp_l1(ui.doc->links[k], u, sizeof u);
      if (!strncmp(u, "mailto:", 7)) { compose_open(CM_TO, NULL, 0, u + 7); break; }
      if (cs_ask("_Open|_Cancel", "Open this address in your web browser?\n%s", u) == 1) {
        struct Library *ou = OpenLibrary((STRPTR)"openurl.library", 1);
        if (ou) {
          url_open(ou, (STRPTR)u, NULL);
          CloseLibrary(ou);
        } else dp_status("openurl.library is not installed: the address is %s", u);
      }
    }
    break;
  }
  case ID_ATTCLICK:
    if (value >= 0 && value % 4 == 3) mc_remove_attachment((int)(value / 4));
    else if (value >= 0) mc_save_attachments(value % 4 == 2 ? -1 : (int)(value / 4), value % 4 == 0);
    break;
  case ID_REMOVE_ATTACH: {
    /* the attachment chosen last in the reading pane, else the only one, else asked */
    int which = ui.natt == 1 ? 0 : -1;
    LONG v = readp ? (LONG)cs_get(readp, MUIA_Read_Att) : -1;
    if (v >= 0 && v / 4 < ui.natt) which = (int)(v / 4);
    if (which < 0 && ui.natt > 1) { dp_status("Click the attachment to remove, then Remove Attachment in its menu."); break; }
    mc_remove_attachment(which);
    break;
  }
  case ID_STATUSCLICK: if (value == 2) dp_command(ID_OFFLINE, -1); break;
  case ID_READHOVER:
    /* where a link goes, in the status bar while the pointer is on it */
    if (ui.doc && value >= 0 && value < ui.doc->nlinks) { char u[200]; dp_l1(ui.doc->links[value], u, sizeof u); DoMethod(status, MUIM_CsStatus_Set, 0, (ULONG)u); }
    else DoMethod(status, MUIM_CsStatus_Set, 0, (ULONG)ui.status);
    return;
  case ID_DOUBLESTART:
    /* Dispatch started again (a mailto: link, or the icon): this one comes to the front */
    if (dport) { struct Message *m; while ((m = GetMsg(dport))) ReplyMsg(m); }
    DoMethod(win, MUIM_Window_ToFront);
    set(win, MUIA_Window_Activate, TRUE);
    mailto_pick();
    break;
  case ID_ESCAPE:
    if (cs_get(mainpages, MUIA_Group_ActivePage) == 1) set(mainpages, MUIA_Group_ActivePage, 0);
    else if (ui.searching) dp_command(ID_CLOSESEARCH, -1);
    break;
  }
  dp_refresh_states();
}

/* ---------------------------------------------------------------- the window */
/* a bar to drag between panes; where the MUI has no Balance class (some Zune builds), a thin gap */
static Object *balance(void)
{
  Object *b = BalanceObject, End;
  if (!b) { CS_LOG("window: no Balance class: the panes keep their sizes"); b = RectangleObject, MUIA_Weight, 0, End; }
  return b;
}
static Object *make_window(void)
{
  int i;
  for (i = 0; i < RB_N; i++)
    ribbons[i] = i == RB_COMPOSE ? NULL : (Object *)NewObject(cs_ribbon_class()->mcc_Class, NULL, MUIA_CsRibbon_Def, (ULONG)&dispatch_ribbons[i],
                                                             MUIA_CsRibbon_Minimised, prefs.minimised, TAG_DONE);
  fscroll = cs_scrollbar(0); lscroll = cs_scrollbar(0); rscroll = cs_scrollbar(0);
  rail = (Object *)NewObject(rail_class()->mcc_Class, NULL, MUIA_ShortHelp, TRUE, TAG_DONE);
  fpane = (Object *)NewObject(fpane_class()->mcc_Class, NULL, MUIA_FPane_View, (ULONG)&ui.fv, MUIA_FPane_Scroll, (ULONG)fscroll, TAG_DONE);
  mlist = (Object *)NewObject(mlist_class()->mcc_Class, NULL, MUIA_MList_View, (ULONG)&ui.lv, MUIA_MList_Scroll, (ULONG)lscroll, MUIA_MList_Mode, prefs.view,
                              MUIA_CycleChain, 1, TAG_DONE);
  readp = (Object *)NewObject(read_class()->mcc_Class, NULL, MUIA_Read_Scroll, (ULONG)rscroll, TAG_DONE);
  for (i = 1; i < 4; i++) pimv[i] = (Object *)NewObject(pim_class()->mcc_Class, NULL, MUIA_Pim_Mode, i, MUIA_Pim_Store, (ULONG)ui.store, MUIA_CycleChain, 1, TAG_DONE);
  status = (Object *)NewObject(cs_status_class()->mcc_Class, NULL, MUIA_CsStatus_Fields, (ULONG)"L0 R150 R100", TAG_DONE);
  CS_LOG("window: rail %p fpane %p list %p read %p status %p ribbon %p pim %p %p %p scroll %p", rail, fpane, mlist, readp, status, ribbons[0], pimv[1], pimv[2], pimv[3], lscroll);
  if (!rail || !fpane || !mlist || !readp || !status || !ribbons[0] || !pimv[1] || !pimv[2] || !pimv[3]) return NULL;
  fgroup = HGroup, MUIA_Group_Spacing, 0, MUIA_HorizWeight, 22, Child, fpane, Child, fscroll, End;
  bal1 = balance();
  listgrp = HGroup, MUIA_Group_Spacing, 0, MUIA_VertWeight, 45, Child, mlist, Child, lscroll, End;
  centre = VGroup, MUIA_Group_Spacing, 0, MUIA_HorizWeight, 40,
    Child, HGroup, MUIA_Group_Spacing, 2, InnerSpacing(2, 2),
      Child, searchbox = StringObject, StringFrame, MUIA_String_MaxLen, 250, MUIA_CycleChain, 1,
        MUIA_ShortHelp, (ULONG)tr("Search: words, or from:, to:, subject:, has:attachment, is:unread, after:2026-10-01 ..."), End,
    End,
    Child, listgrp,
  End;
  bal2 = balance();
  readgrp = HGroup, MUIA_Group_Spacing, 0, MUIA_HorizWeight, 50, MUIA_VertWeight, 55, Child, readp, Child, rscroll, End;
  mailgrp = HGroup, MUIA_Group_Spacing, 0, Child, fgroup, Child, bal1, Child, centre, End;
  CS_LOG("window: groups %p %p %p %p %p %p", fgroup, centre, readgrp, mailgrp, bal1, bal2);
  if (!fgroup || !centre || !readgrp || !mailgrp || !bal1 || !bal2) return NULL;
  ribbonpage = PageGroup, Child, ribbons[RB_MAIL], Child, ribbons[RB_CALENDAR], Child, ribbons[RB_PEOPLE], Child, ribbons[RB_TASKS], End;
  modpage = PageGroup, Child, mailgrp, Child, pimv[1], Child, pimv[2], Child, pimv[3], End;
  mainpages = PageGroup,
    Child, VGroup, MUIA_Group_Spacing, 0,
      Child, ribbonpage,
      Child, HGroup, MUIA_Group_Spacing, 0, Child, rail, Child, modpage, End,
      Child, status,
    End,
    Child, backstage_make(),
  End;
  CS_LOG("window: pages %p %p %p", ribbonpage, modpage, mainpages);
  if (!mainpages) return NULL;
  return CsWindowObject,
    MUIA_Window_Title, (ULONG)"Dispatch",
    MUIA_Window_ID, MAKE_ID('D', 'S', 'P', 'M'),
    MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered,
    MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
    MUIA_Window_Width, MUIV_Window_Width_Visible(98),
    MUIA_Window_Height, MUIV_Window_Height_Visible(94),
    MUIA_Window_DefaultObject, (ULONG)mlist,
    WindowContents, (ULONG)(VGroup, MUIA_Group_Spacing, 0, InnerSpacing(0, 0), Child, mainpages, End),
  End;
}
/* (round 4) a mailto: address left in T: (by this start or a second one) opens a new message */
static void mailto_pick(void)
{
  char u[2048], mf[40];
  BPTR fh;
  LONG n;
  pic_temp_name("Dispatch.mailto", mf, sizeof mf);
  if (!(fh = pic_open_quiet(mf, MODE_OLDFILE))) return;
  n = Read(fh, u, sizeof u - 1);
  Close(fh);
  DeleteFile((STRPTR)mf);
  if (n <= 0) return;
  u[n] = 0;
  {
    DnCompose c;
    char *t = NULL;
    dn_compose_init(&c);
    /* what the Shell gave is Latin-1 where it isn't escaped */
    {
      DnBuf b;
      dn_buf_init(&b);
      if (!dn_utf8_valid(u, (size_t)n)) { dn_latin1_to_utf8(u, (size_t)n, &b); t = dn_buf_take(&b); }
      dn_buf_free(&b);
    }
    if (!dn_mailto_parse(t ? t : u, &c)) compose_open_with(&c);
    dn_free(t);
    dn_compose_free(&c);
  }
}
static void notifies(void)
{
  int i;
  for (i = 0; i < RB_N; i++) if (ribbons[i]) DoMethod(ribbons[i], MUIM_Notify, MUIA_CsRibbon_Command, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, MUIV_TriggerValue);
  DoMethod(rail, MUIM_Notify, MUIA_Rail_Active, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_RAILCHG);
  DoMethod(fpane, MUIM_Notify, MUIA_FPane_Folder, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_FOLDERCHG);
  DoMethod(mlist, MUIM_Notify, MUIA_MList_Changed, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_LISTCHG);
  DoMethod(mlist, MUIM_Notify, MUIA_MList_Open, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_LISTOPEN);
  DoMethod(mlist, MUIM_Notify, MUIA_MList_Header, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_HEADERCLICK);
  DoMethod(readp, MUIM_Notify, MUIA_Read_Link, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_READLINK);
  DoMethod(readp, MUIM_Notify, MUIA_Read_Att, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_ATTCLICK);
  DoMethod(readp, MUIM_Notify, MUIA_Read_Hover, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_READHOVER);
  DoMethod(readp, MUIM_Notify, MUIA_Read_Invite, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_READINVITE);
  DoMethod(searchbox, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_SEARCHGO);
  DoMethod(status, MUIM_Notify, MUIA_CsStatus_Click, MUIV_EveryTime, MUIV_Notify_Self, 3, MUIM_WriteLong, MUIV_TriggerValue, (ULONG)&status_click);
  DoMethod(status, MUIM_Notify, MUIA_CsStatus_Click, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_STATUSCLICK);
  DoMethod(lscroll, MUIM_Notify, MUIA_Prop_First, MUIV_EveryTime, (ULONG)mlist, 3, MUIM_Set, MUIA_MList_Top, MUIV_TriggerValue);
  DoMethod(fscroll, MUIM_Notify, MUIA_Prop_First, MUIV_EveryTime, (ULONG)fpane, 3, MUIM_Set, MUIA_FPane_Top, MUIV_TriggerValue);
  DoMethod(rscroll, MUIM_Notify, MUIA_Prop_First, MUIV_EveryTime, (ULONG)readp, 3, MUIM_Set, MUIA_Read_Top, MUIV_TriggerValue);
  DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
  /* the keys Outlook has without a menu: F9 Send/Receive, Esc back from the File page or out of a search */
  DoMethod(win, MUIM_Notify, MUIA_Window_InputEvent, (ULONG)"f9", (ULONG)app, 2, MUIM_Application_ReturnID, ID_SENDRECV);
  DoMethod(win, MUIM_Notify, MUIA_Window_InputEvent, (ULONG)"esc", (ULONG)app, 2, MUIM_Application_ReturnID, ID_ESCAPE);
}
/* the values the reading pane and list send with their notifications */
static LONG trigger_value(ULONG id)
{
  switch (id) {
  case ID_HEADERCLICK: return (LONG)cs_get(mlist, MUIA_MList_Header);
  case ID_READLINK: return (LONG)cs_get(readp, MUIA_Read_Link);
  case ID_READHOVER: return (LONG)cs_get(readp, MUIA_Read_Hover);
  case ID_ATTCLICK: return (LONG)cs_get(readp, MUIA_Read_Att);
  case ID_READINVITE: return (LONG)cs_get(readp, MUIA_Read_Invite);
  case ID_STATUSCLICK: return (LONG)status_click;
  case ID_BACKSTAGE: return backstage_value();
  }
  {
    int i;
    for (i = 0; i < RB_N; i++) if (ribbons[i] && (LONG)cs_get(ribbons[i], MUIA_CsRibbon_Value) >= 0) {
      LONG v = (LONG)cs_get(ribbons[i], MUIA_CsRibbon_Value);
      set(ribbons[i], MUIA_CsRibbon_Value, -1);
      return v;
    }
  }
  return -1;
}

/* the store: PROGDIR:Mail (made with a local account at the first start), or MAIL=drawer */
static int open_store(const char *dir)
{
  int err, i;
  BPTR lock = Lock((STRPTR)dir, ACCESS_READ);
  if (!lock) lock = CreateDir((STRPTR)dir);
  if (lock) UnLock(lock);
  err = dn_store_open(dir, &ui.store);
  if (!err && ui.store->nacc == 0 && !dn_account_add(ui.store, DN_ACC_LOCAL, "On This Computer", "")) err = DN_ENOMEM;
  if (!err) err = dn_store_save(ui.store);
  if (err) return err;
  for (i = 0; i < ui.store->nfold; i++) if (ui.store->fold[i]->kind == FK_INBOX) {
    DnAccount *a = dn_account_get(ui.store, ui.store->fold[i]->account);
    if (!ui.folder) ui.folder = ui.store->fold[i]->id;
    if (a && a->address && a->address[0]) { ui.folder = ui.store->fold[i]->id; break; }
  }
  {
    u32 last = (u32)cs_prefs_int("folder", 0);
    if (last && dn_folder_get(ui.store, last)) ui.folder = last;
  }
  return DN_OK;
}

static DnTime quit_at;

static int quit_expired(void) { return quit_at && dp_now() >= quit_at; }
int main(int argc, char **argv)
{
  CsArgs args;
  ULONG sigs = 0, id;
  int running = 1, rc = 20, err;
  char mail[256];
  if (!cs_libs_open("Dispatch")) return 20;
  cs_args(argc, argv, &args);
  {
    /* (round 4) a mailto: address given (OpenURL's mailer: Dispatch "%u"): left in T: for the
       Dispatch already running, which hears of it through its port (below) */
    int i, already;
    for (i = 0; i < args.nfiles; i++) {
      const char *u = !dn_ncasecmp(args.files[i], "mailto:", 7) ? args.files[i] : !strncmp(args.files[i], "MAILTO=", 7) ? args.files[i] + 7 : NULL;
      if (u) { char mf[40]; BPTR fh; pic_temp_name("Dispatch.mailto", mf, sizeof mf); if ((fh = pic_open_quiet(mf, MODE_NEWFILE))) { Write(fh, (APTR)u, (LONG)strlen(u)); Close(fh); } }
    }
    /* a Dispatch already running has its port: a message there makes it look in T: (or RAM:) and
       come to the front, and this one ends. (Not MUI's SingleTask: Zune fell over on the second
       start after a first had ended.) */
    Forbid();
    {
      struct MsgPort *other = FindPort((STRPTR)DISPATCH_PORT);
      already = other != NULL;
      if (other) {
        struct MsgPort *rp = CreateMsgPort();
        static struct Message msg;
        if (rp) {
          memset(&msg, 0, sizeof msg);
          msg.mn_ReplyPort = rp;
          msg.mn_Length = sizeof msg;
          PutMsg(other, &msg);
        }
        Permit();
        if (rp) { WaitPort(rp); GetMsg(rp); DeleteMsgPort(rp); }
      } else {
        if ((dport = CreateMsgPort())) { dport->mp_Node.ln_Name = (char *)DISPATCH_PORT; dport->mp_Node.ln_Pri = 0; AddPort(dport); }
        Permit();
      }
    }
    if (already) {
      cs_libs_close();
      return 0;
    }
    if (dport) { cs_extra_sigs = 1UL << dport->mp_SigBit; cs_extra_id = ID_DOUBLESTART; }
  }
  prefs_read();
  lang_init();
  cs_lang_choose(args.language);
  read_locale();
  pim_set_zone(tzoff_);
  dc_init();
  dn_random_seed((u32)dp_now());
  cs_res_init();
  cs_fonts_assign();
  cs_theme_set_dark(prefs.dark);
  cs_theme_set_large(prefs.large);
  cs_tips = prefs.tips;
  cs_rb_simple = prefs.simplified;
  cs_cmd_set_state(state);
  ui_proto_init(ask_password, NULL, dp_now);
  ui_proto_set_pim(pim_dav_sets);
  ui_proto_set_tz(dp_tzoff);
  un_set_ops(mc_flags, mc_move_op);
  ml_init(&ui.lv); fp_init(&ui.fv); un_init(&ui.undo);
  prefs.convs = prefs.convs != 0;
  cs_strlcpy(mail, "PROGDIR:Mail", sizeof mail);
  if (args.nfiles && !strncmp(args.files[0], "MAIL=", 5)) cs_strlcpy(mail, args.files[0] + 5, sizeof mail);
  if ((err = open_store(mail))) {
    cs_ask("_OK", "The mail store could not be opened: %s", tr(dn_strerror(err)));
    goto done;
  }
  make_me();
  fp_build(&ui.fv, ui.store);
  CS_LOG("store open: %s, %d folders (%d arguments)", mail, ui.store->nfold, args.nfiles);
  if (!cs_classes_make() || !rail_class() || !fpane_class() || !mlist_class() || !read_class() || !pim_class() || !edit_class()) {
    CS_LOG("classes: kit %d rail %p fpane %p list %p read %p pim %p edit %p", cs_classes_make(), rail_class(), fpane_class(), mlist_class(), read_class(), pim_class(), edit_class());
    cs_ask("_OK", "%s", tr("Dispatch could not open its window."));
    goto done;
  }
  strip = cs_menu_strip(dispatch_menus);
  app = ApplicationObject,
    MUIA_Application_Title, (ULONG)"Dispatch",
    MUIA_Application_Version, (ULONG)verstag,
    MUIA_Application_Copyright, (ULONG)"GPL-2.0-only",
    MUIA_Application_Description, (ULONG)tr("Mail, calendar, contacts and tasks"),
    MUIA_Application_Base, (ULONG)"DISPATCH",
    MUIA_Application_Menustrip, (ULONG)strip,
    SubWindow, (ULONG)(win = make_window()),
  End;
  CS_LOG("app %p win %p strip %p", app, win, strip);
  if (!app || !win) { cs_ask("_OK", "%s", tr("Dispatch could not open its window.")); goto done; }
  cs_app_set(app, win);
  notifies();
  CS_LOG("start: notifies");
  set(rail, MUIA_Rail_Active, 0);
  if (ui.folder) set(fpane, MUIA_FPane_Folder, ui.folder);
  CS_LOG("start: list");
  dp_refresh_list(1);
  CS_LOG("start: folders");
  dp_refresh_folders();
  CS_LOG("start: opening");
  set(win, MUIA_Window_Open, TRUE);
  CS_LOG("start: open");
  if (!cs_get(win, MUIA_Window_Open)) { cs_ask("_OK", "%s", tr("Dispatch could not open its window.")); goto done; }
  apply_layout();
  pc_init();
  CS_LOG("start: layout");
  dp_select_folder(ui.folder);
  CS_LOG("start: folder %lu shown, %d rows", (unsigned long)ui.folder, ui.lv.nrow);
  if (!cs_fonts_ok()) dp_status("%s", cs_fonts_why());
  else dp_status("Ready.");
  mailto_pick();
  if (args.cmd) dp_command(args.cmd, -1);
  {
    /* (testing in an emulator) THEN=n: more commands after CMD's, in order */
    int i;
    for (i = 0; i < args.nfiles; i++) if (!strncmp(args.files[i], "THEN=", 5)) dp_command(strtoul(args.files[i] + 5, NULL, 10), -1);
  }
  {
    /* (testing in an emulator) QUITAFTER=n: Dispatch ends by itself n seconds after it started */
    int i;
    for (i = 0; i < args.nfiles; i++) if (!strncmp(args.files[i], "QUITAFTER=", 10)) quit_at = dp_now() + (DnTime)strtoul(args.files[i] + 10, NULL, 10);
    if (quit_at) cs_modal_expired = quit_expired;
  }
  while (running) {
    if (quit_at && dp_now() >= quit_at) { if (compose_count()) compose_close_all(); break; }
    if (ui_sync_running()) {
      /* while Send/Receive runs: no Wait, the step itself waits a few ms on its socket */
      id = DoMethod(app, MUIM_Application_NewInput, (ULONG)&sigs);
      if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) id = MUIV_Application_ReturnID_Quit;
      sync_step();
    } else {
      id = cs_input(&sigs);
      sync_timer();
      compose_autosave(dp_now());
    }
    if (id == MUIV_Application_ReturnID_Quit || id == ID_QUIT) {
      if (compose_count()) compose_close_all();
      running = 0;
      break;
    }
    if (id) dp_command(id, trigger_value(id));
  }
  prefs_write();
  pc_exit();
  rc = 0;
done:
  if (app) MUI_DisposeObject(app);
  else if (win) MUI_DisposeObject(win);
  if (strip && !app) MUI_DisposeObject(strip);
  dp_clear_message();
  ml_free(&ui.lv); fp_free(&ui.fv); un_free(&ui.undo);
  if (ui.q) dn_query_free(ui.q);
  ui_proto_exit();
  pic_exit();
  if (dport) { struct Message *m; Forbid(); RemPort(dport); while ((m = GetMsg(dport))) ReplyMsg(m); Permit(); DeleteMsgPort(dport); dport = NULL; }
  pim_close();
  if (ui.store) dn_store_close(ui.store);
  cs_tellme_free();
  cs_ctx_free();
  cs_menu_free();
  cs_classes_free();
  dispatch_classes_free();
  cs_dialog_classes_free();
  cs_jobs_free();
  cs_theme_free();
  cs_fonts_unassign();
  cs_libs_close();
  return rc;
}
void dispatch_classes_free(void)
{
  mlist_class_free(); fpane_class_free(); rail_class_free(); read_class_free(); pim_class_free(); edit_class_free();
}
