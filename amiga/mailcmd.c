/*
 * mailcmd.c - what the Home, Folder and File commands do to messages and folders: marks, flags
 * with their due days, snoozing, categories, moving and copying (Delete, Archive, Junk, Move to
 * Folder), deleting for good, the folders themselves, Mark All as Read, Run Rules Now, Empty Folder,
 * compacting, importing and exporting .mbox and .eml, saving and opening attachments, blocked and
 * safe senders, Undo and Redo. Every change to messages goes through undo.c so it can be taken
 * back (deleting for good asks first instead). Long ones run as jobs (cs_jobs.c: a window with a
 * gauge and Abort after half a second).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <libraries/asl.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "picdt.h"
#include "draw.h"
#include "cs_dialog.h"
#include "cs_jobs.h"
#include "cs_util.h"
#include "cs_lang.h"
#include "../core/datetime.h"
#include "../core/charset.h"
#include "../core/mbox.h"
#include "../core/rules.h"
#include "../core/summary.h"
#include "../core/imap.h"
#include "../core/junk.h"
#include "../core/mailtools.h"

/* ---------------------------------------------------------------- the IMAP journal: changes to a
   server's folder go through it, so the next sync tells the server (plain dn_msg_* calls would be
   undone by it) */
static int synced(DnFolder *f) { return f && dn_imap_folder_synced(ui.store, f); }
int mc_flags(DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear) { return synced(f) ? dn_imap_set_flags(s, f, id, set, clear) : dn_msg_set_flags(s, f, id, set, clear); }
int mc_move_op(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *nid) { return synced(from) || synced(to) ? dn_imap_move(s, from, id, to, nid) : dn_msg_move(s, from, id, to, nid); }
int mc_copy_op(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *nid) { return synced(from) || synced(to) ? dn_imap_copy(s, from, id, to, nid) : dn_msg_copy(s, from, id, to, nid); }
int mc_del(DnStore *s, DnFolder *f, u32 id) { return synced(f) ? dn_imap_delete(s, f, id) : dn_msg_delete(s, f, id); }

extern DnTime dp_now(void);
extern int dp_tzoff(void), dp_week_start(void);
void dp_clear_message(void);

#define MAXSEL 4000
typedef struct { u32 folder, id; } Ref;
static DnMsg *selm[MAXSEL];
static u32 self[MAXSEL];
static Ref refs[MAXSEL];

/* the selection as folder and id pairs (the DnMsg pointers move when folders change) */
static int sel_refs(void)
{
  int n = dp_selection(selm, self, MAXSEL), i;
  for (i = 0; i < n; i++) { refs[i].folder = self[i]; refs[i].id = selm[i]->id; }
  return n;
}
static void after(int rebuild)
{
  if (rebuild) { ml_select_none(&ui.lv); dp_clear_message(); dp_refresh_list(1); }
  else DoMethod(mlist, MUIM_MList_Redraw);
  dp_refresh_folders();
  dn_store_save(ui.store);
  dp_refresh_states();
}
void mc_mark(u32 set, u32 clear, const char *what)
{
  int n = sel_refs(), i;
  if (!n) return;
  un_begin(&ui.undo, what);
  for (i = 0; i < n; i++) { DnFolder *f = dn_folder_get(ui.store, refs[i].folder); if (f) un_set_flags(&ui.undo, ui.store, f, refs[i].id, set, clear); }
  un_end(&ui.undo);
  after(ui.lv.filter != ML_FILT_ALL || prefs.sort == DN_SORT_READ || (set | clear) & MF_PINNED);
}
void mc_toggle_read(void)
{
  int n = dp_selection(selm, self, MAXSEL), i, all = n > 0;
  for (i = 0; i < n; i++) if (!(selm[i]->flags & MF_READ)) all = 0;
  if (all) mc_mark(0, MF_READ, "Mark as Unread"); else mc_mark(MF_READ, 0, "Mark as Read");
}
/* a local day and time to a DnTime */
static DnTime at(long day, int h, int m)
{
  int y, mo, d;
  dn_civil_from_days(day, &y, &mo, &d);
  return dn_time_make(y, mo, d, h, m, 0, dp_tzoff());
}
static long today(void) { return dn_local_day(dp_now(), dp_tzoff()); }
static int weekday(long day) { return (int)((day + 4) % 7); }           /* 0 Sunday (1970-01-01 was a Thursday) */
void mc_flag(int how)
{
  int n = sel_refs(), i, allflagged = n > 0;
  long t = today();
  DnTime due = 0;
  u32 set = MF_FLAGGED, clear = MF_COMPLETE;
  const char *what = "Follow Up";
  for (i = 0; i < n; i++) if (!(selm[i]->flags & MF_FLAGGED) || (selm[i]->flags & MF_COMPLETE)) allflagged = 0;
  switch (how) {
  case ID_FLAG_TODAY: due = at(t, 17, 0); break;
  case ID_FLAG_TOMORROW: due = at(t + 1, 17, 0); break;
  case ID_FLAG_THISWEEK: due = at(t + (5 - weekday(t) + 7) % 7, 17, 0); break;                 /* Friday */
  case ID_FLAG_NEXTWEEK: due = at(t + (5 - weekday(t) + 7) % 7 + 7, 17, 0); break;
  case ID_FLAG_NODATE: due = 0; break;
  case ID_FLAG_CUSTOM: due = at(t, 17, 0); if (!dlg_date("Custom", &due)) return; break;
  case ID_REMINDER: due = at(t, 17, 0); if (!dlg_date("Add Reminder", &due)) return; set |= MF_REMINDER; what = "Add Reminder"; break;
  case ID_FLAG:
    if (allflagged) { set = 0; clear = MF_FLAGGED | MF_COMPLETE | MF_REMINDER; what = "Clear Flag"; }
    else due = at(t, 17, 0);
    break;
  case ID_COMPLETE: set = MF_COMPLETE; clear = MF_REMINDER; what = "Mark Complete"; break;
  case ID_CLEARFLAG: set = 0; clear = MF_FLAGGED | MF_COMPLETE | MF_REMINDER; what = "Clear Flag"; break;
  }
  if (!n) return;
  un_begin(&ui.undo, what);
  for (i = 0; i < n; i++) {
    DnFolder *f = dn_folder_get(ui.store, refs[i].folder);
    if (!f) continue;
    un_set_flags(&ui.undo, ui.store, f, refs[i].id, set, clear);
    if (how != ID_COMPLETE) un_set_due(&ui.undo, ui.store, f, refs[i].id, set ? due : 0);
  }
  un_end(&ui.undo);
  after(ui.lv.filter == ML_FILT_FLAGGED || prefs.sort == DN_SORT_FLAG);
  if (dp_selection(selm, self, 1)) { u32 rid = ui.rid; dp_clear_message(); if (rid) dp_show_message(); }
}
void mc_snooze(int how)
{
  int n = sel_refs(), i;
  long t = today();
  DnTime until;
  switch (how) {
  case ID_SNOOZE_LATER: until = dp_now() + 3 * 3600; break;
  case ID_SNOOZE_WEEKEND: until = at(t + ((6 - weekday(t) + 7) % 7 ? (6 - weekday(t) + 7) % 7 : 7), 8, 0); break;
  case ID_SNOOZE_NEXTWEEK: until = at(t + ((1 - weekday(t) + 7) % 7 ? (1 - weekday(t) + 7) % 7 : 7), 8, 0); break;
  default: until = at(t + 1, 8, 0);
  }
  for (i = 0; i < n; i++) { DnFolder *f = dn_folder_get(ui.store, refs[i].folder); if (f) dn_msg_set_snooze(ui.store, f, refs[i].id, until); }
  if (n) dp_status("%d snoozed: they come back later.", n);
  after(1);
}
void mc_categorize(int cat)
{
  int n = sel_refs(), i, all = n > 0;
  if (!n) return;
  if (cat >= 0) for (i = 0; i < n; i++) if (!(selm[i]->cats & (1u << cat))) all = 0;
  un_begin(&ui.undo, cat < 0 ? "Clear All Categories" : "Categorize");
  for (i = 0; i < n; i++) {
    DnFolder *f = dn_folder_get(ui.store, refs[i].folder);
    DnMsg *m = f ? dn_msg_get(f, refs[i].id) : NULL;
    if (!m) continue;
    un_set_cats(&ui.undo, ui.store, f, refs[i].id, cat < 0 ? 0 : all ? m->cats & ~(1u << cat) : m->cats | (1u << cat));
  }
  un_end(&ui.undo);
  after(prefs.sort == DN_SORT_CATEGORY || ui.lv.filter == ML_FILT_CATEGORIZED);
}
static void move_refs(int n, u32 to_id, int copy, int kind, const char *what)
{
  int i, moved = 0, err = 0;
  if (!n) return;
  un_begin(&ui.undo, what);
  for (i = 0; i < n; i++) {
    DnFolder *from = dn_folder_get(ui.store, refs[i].folder), *to;
    u32 nid;
    if (!from) continue;
    to = kind >= 0 ? dn_folder_of_kind(ui.store, from->account, kind) : dn_folder_get(ui.store, to_id);
    if (!to || to == from) continue;
    if (dn_folder_load(ui.store, to)) { err++; continue; }
    if (copy) { if (mc_copy_op(ui.store, from, refs[i].id, to, &nid)) err++; else moved++; }
    else if (un_move(&ui.undo, ui.store, from, refs[i].id, to, &nid)) err++;
    else {
      moved++;
      if (kind == FK_JUNK) mc_flags(ui.store, to, nid, MF_JUNK, 0);
      else if (kind == FK_INBOX) mc_flags(ui.store, to, nid, 0, MF_JUNK);
    }
  }
  un_end(&ui.undo);
  if (err) dp_status("%d could not be moved.", err);
  else if (copy) dp_status("%d copied.", moved);
  else dp_status("%d moved.", moved);
  after(1);
}
void mc_move_to(u32 folder, int copy) { move_refs(sel_refs(), folder, copy, -1, copy ? "Copy to Folder" : "Move"); }
void mc_move_kind(int kind, const char *what) { move_refs(sel_refs(), 0, 0, kind, what); }
void mc_delete_perm(void)
{
  int n = sel_refs(), i;
  char b[16];
  if (!n) return;
  snprintf(b, sizeof b, "%d", n);
  if (cs_ask("_Delete|_Cancel", "Delete %s messages for good? This can't be undone.", b) != 1) return;
  for (i = 0; i < n; i++) {
    DnFolder *f = dn_folder_get(ui.store, refs[i].folder);
    if (!f) continue;
    mc_del(ui.store, f, refs[i].id);
    un_forget_folder(&ui.undo, f->id);
  }
  dp_status("%d deleted.", n);
  after(1);
}

/* ---------------------------------------------------------------- folders */
static int ask_name(const char *title, char *buf, int cap)
{
  char l1[100];
  cs_strlcpy(l1, buf, sizeof l1);
  if (!cs_ask_string(title, "Name:", l1, sizeof l1) || !l1[0]) return 0;
  {
    DnBuf b;
    dn_buf_init(&b);
    dn_latin1_to_utf8(l1, strlen(l1), &b);
    cs_strlcpy(buf, dn_buf_str(&b), (size_t)cap);
    dn_buf_free(&b);
  }
  return 1;
}
void mc_folder_new(void)
{
  DnFolder *f = dp_folder(), *n;
  char name[200] = "";
  if (!f || !ask_name("New Folder", name, sizeof name)) return;
  if (dn_folder_find(ui.store, f->account, f->id, name)) { dp_status("A folder of that name is there already."); return; }
  if (!(n = dn_folder_add(ui.store, f->account, f->id, name, FK_CUSTOM))) { dp_status("The folder could not be made."); return; }
  f->fflags |= DN_FF_EXPANDED;
  dn_store_save(ui.store);
  dp_refresh_folders();
  dp_select_folder(n->id);
}
void mc_folder_rename(void)
{
  DnFolder *f = dp_folder();
  char name[200];
  if (!f || f->kind != FK_CUSTOM) return;
  dp_l1(f->name, name, sizeof name);
  if (!ask_name("Rename Folder", name, sizeof name)) return;
  if (synced(f)) dn_imap_folder_rename(ui.store, f, name); else dn_folder_rename(ui.store, f, name);
  dn_store_save(ui.store);
  dp_refresh_folders();
}
void mc_folder_move(void)
{
  DnFolder *f = dp_folder(), *to;
  u32 t;
  if (!f || f->kind != FK_CUSTOM) return;
  if (!(t = dlg_pick_folder("Move Folder", f->parent)) || !(to = dn_folder_get(ui.store, t))) return;
  if (to->account != f->account) { dp_status("A folder can only move within its account."); return; }
  if (dn_folder_move(ui.store, f, to->id)) { dp_status("A folder can't go inside itself."); return; }
  to->fflags |= DN_FF_EXPANDED;
  dn_store_save(ui.store);
  dp_refresh_folders();
}
void mc_folder_delete(void)
{
  DnFolder *f = dp_folder(), *in;
  char t[100];
  u32 acc;
  if (!f || f->kind != FK_CUSTOM) return;
  fp_folder_title(f, t, sizeof t);
  if (cs_ask("_Delete|_Cancel", "Delete the folder %s and everything in it?", t) != 1) return;
  acc = f->account;
  dp_clear_message();
  ml_clear_sources(&ui.lv); ml_build(&ui.lv);
  un_forget_folder(&ui.undo, f->id);
  if (synced(f)) dn_imap_folder_delete(ui.store, f); else dn_folder_delete(ui.store, f);
  dn_store_save(ui.store);
  ui.folder = 0;
  dp_refresh_folders();
  if ((in = dn_folder_of_kind(ui.store, acc, FK_INBOX))) dp_select_folder(in->id);
}
void mc_mark_all_read(void)
{
  DnFolder *f = dp_folder();
  int i;
  if (!f || dn_folder_load(ui.store, f)) return;
  un_begin(&ui.undo, "Mark All as Read");
  for (i = 0; i < f->nmsg; i++) if (!(f->msg[i].flags & (MF_READ | MF_GONE))) un_set_flags(&ui.undo, ui.store, f, f->msg[i].id, MF_READ, 0);
  un_end(&ui.undo);
  after(ui.lv.filter != ML_FILT_ALL);
}
void mc_empty_folder(void)
{
  DnFolder *f = dp_folder();
  char t[100];
  u32 *ids;
  int i, n = 0;
  if (!f || dn_folder_load(ui.store, f)) return;
  fp_folder_title(f, t, sizeof t);
  if (cs_ask("_Empty|_Cancel", "Delete everything in %s for good? This can't be undone.", t) != 1) return;
  if (!(ids = (u32 *)dn_alloc((size_t)(f->nmsg + 1) * sizeof *ids))) return;
  for (i = 0; i < f->nmsg; i++) if (!(f->msg[i].flags & MF_GONE)) ids[n++] = f->msg[i].id;
  dp_clear_message();
  ml_clear_sources(&ui.lv); ml_build(&ui.lv);
  un_forget_folder(&ui.undo, f->id);
  cs_job_begin("Empty Folder");
  for (i = 0; i < n; i++) { if (cs_progress(i, n)) break; mc_del(ui.store, f, ids[i]); }
  dn_folder_compact(ui.store, f);
  cs_job_end();
  dn_free(ids);
  dp_status("%d deleted.", i);
  after(1);
}
void mc_compact(void)
{
  DnFolder *f = dp_folder();
  u32 before;
  char b[16];
  if (!f || dn_folder_load(ui.store, f)) return;
  before = f->garbage;
  dp_clear_message();
  ml_clear_sources(&ui.lv); ml_build(&ui.lv);
  cs_job_begin("Compact Folder");
  dn_folder_compact(ui.store, f);
  cs_job_end();
  ml_format_size(before, b);
  dp_status("The folder is compact: %s given back.", b);
  after(1);
}
/* the text of a message for rules that look in bodies */
static char *body_text(DnFolder *f, u32 id)
{
  DnBuf raw, t;
  DnMime mm;
  char *r = NULL;
  dn_buf_init(&raw); dn_buf_init(&t);
  if (!dn_msg_read(ui.store, f, id, &raw) && !dn_mime_parse(raw.p, raw.n, &mm)) {
    if (mm.text >= 0) dn_part_text(&mm, mm.text, &t);
    else if (mm.html >= 0) { DnBuf h; dn_buf_init(&h); dn_part_text(&mm, mm.html, &h); r = dn_html_to_text(h.p ? h.p : "", h.n); dn_buf_free(&h); }
    dn_mime_free(&mm);
  }
  if (!r) r = dn_buf_take(&t);
  dn_buf_free(&raw); dn_buf_free(&t);
  return r;
}
void mc_run_rules(void)
{
  DnFolder *f = dp_folder();
  DnRules rs;
  u32 *ids;
  int i, n = 0, matched = 0, body;
  if (!f || dn_folder_load(ui.store, f)) return;
  if (dn_rules_load(ui.store, &rs)) return;
  if (!rs.n) { dn_rules_free(&rs); dp_status("There are no rules yet: Rules and Alerts makes them."); return; }
  body = dn_rules_want_body(&rs);
  if (!(ids = (u32 *)dn_alloc((size_t)(f->nmsg + 1) * sizeof *ids))) { dn_rules_free(&rs); return; }
  for (i = 0; i < f->nmsg; i++) if (!(f->msg[i].flags & MF_GONE)) ids[n++] = f->msg[i].id;
  dp_clear_message();
  ml_clear_sources(&ui.lv); ml_build(&ui.lv);
  un_forget_folder(&ui.undo, f->id);
  cs_job_begin("Run Rules Now");
  for (i = 0; i < n; i++) {
    DnRuleResult res;
    char *b = NULL;
    if (cs_progress(i, n)) break;
    if (body) b = body_text(f, ids[i]);
    if (!dn_rules_apply(ui.store, &rs, f, ids[i], b, &res) && res.matched) matched++;
    dn_free(b);
  }
  cs_job_end();
  dn_free(ids);
  dn_rules_free(&rs);
  dp_status("The rules ran on %d messages: %d matched.", i, matched);
  after(1);
}

/* ---------------------------------------------------------------- import and export */
static int pick_drawer(const char *title, char *path, int cap)
{
  struct FileRequester *fr;
  int ok = 0;
  if (!(fr = (struct FileRequester *)MUI_AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, (ULONG)tr(title), ASLFR_DrawersOnly, TRUE,
        ASLFR_InitialDrawer, (ULONG)path, TAG_DONE))) return 0;
  if (MUI_AslRequestTags(fr, ASLFR_Window, cs_get(win, MUIA_Window_Window), TAG_DONE)) { cs_strlcpy(path, (const char *)fr->fr_Drawer, (size_t)cap); ok = 1; }
  MUI_FreeAslRequest(fr);
  cs_redraw_window();
  return ok;
}
static int sniff_file(const char *path)
{
  char b[8];
  BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
  LONG n = 0;
  if (fh) { n = Read(fh, b, 5); Close(fh); }
  return n == 5 && dn_mbox_sniff(b, 5);
}
static int import_one(DnFolder *f, const char *path)
{
  int count = 0;
  u32 id;
  if (sniff_file(path)) { if (dn_mbox_import(ui.store, f, path, &count)) return -1; return count; }
  return dn_eml_import(ui.store, f, path, &id) ? -1 : 1;
}
/* a folder named after a file or drawer (Latin-1 name, an extension or ".sbd" cut off), found or made under parent */
static DnFolder *folder_for(DnFolder *parent, const char *l1name, int drawer)
{
  char name[108], *dot;
  DnFolder *g;
  DnBuf u;
  cs_strlcpy(name, l1name, sizeof name);
  if ((dot = strrchr(name, '.')) && dot != name && (!drawer || !dn_casecmp(dot, ".sbd"))) *dot = 0;
  dn_buf_init(&u);
  dn_latin1_to_utf8(name, strlen(name), &u);
  g = dn_folder_find(ui.store, parent->account, parent->id, dn_buf_str(&u));
  if (!g) g = dn_folder_add(ui.store, parent->account, parent->id, dn_buf_str(&u), FK_CUSTOM);
  dn_buf_free(&u);
  return g;
}
/* the mailboxes of drawer dir into folders under parent; 1 if the user stopped it */
static int import_drawer(DnFolder *parent, const char *dir, int depth, int *files, int *msgs)
{
  BPTR lock;
  struct FileInfoBlock *fib;
  int stop = 0;
  if (depth > 8 || !(fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL))) return 0;
  if (!(lock = Lock((STRPTR)dir, ACCESS_READ))) { FreeDosObject(DOS_FIB, fib); return 0; }
  if (Examine(lock, fib))
    while (!stop && ExNext(lock, fib)) {
      char full[300];
      DnFolder *g;
      int n;
      if (strstr(fib->fib_FileName, ".info")) continue;
      cs_strlcpy(full, dir, sizeof full);
      AddPart((STRPTR)full, (STRPTR)fib->fib_FileName, sizeof full);
      if (fib->fib_DirEntryType > 0) {
        /* a drawer: a folder, and what it holds inside it */
        if (!(g = folder_for(parent, fib->fib_FileName, 1))) continue;
        g->fflags |= DN_FF_EXPANDED;
        stop = import_drawer(g, full, depth + 1, files, msgs);
        continue;
      }
      if (!sniff_file(full) || !(g = folder_for(parent, fib->fib_FileName, 0))) continue;
      n = import_one(g, full);
      if (n > 0) { *msgs += n; (*files)++; }
      if (cs_progress(*files, *files + 1)) stop = 1;
    }
  UnLock(lock);
  FreeDosObject(DOS_FIB, fib);
  return stop;
}
void mc_import(int tree)
{
  static char path[256] = "RAM:";
  DnFolder *f = dp_folder();
  if (!f) return;
  if (!tree) {
    int n;
    if (!cs_file_request(0, "Import", path, sizeof path, NULL)) return;
    cs_job_begin("Import");
    n = import_one(f, path);
    cs_job_end();
    if (n < 0) dp_status("The file could not be imported.");
    else dp_status("%d messages imported.", n);
  } else {
    /* every mailbox of a drawer, each into a folder named after it, and (round 4) its drawers as
       folders with theirs inside (Thunderbird's "Name.sbd" drawers too), 8 levels at most */
    int files = 0, msgs = 0;
    if (!pick_drawer("Import a Folder of Mailboxes", path, sizeof path)) return;
    cs_job_begin("Import");
    import_drawer(f, path, 0, &files, &msgs);
    cs_job_end();
    f->fflags |= DN_FF_EXPANDED;
    dp_status("%d mailboxes imported: %d messages.", files, msgs);
  }
  dn_store_save(ui.store);
  dp_refresh_folders();
  dp_refresh_list(1);
}
/* a name for a file made from text (a subject): no characters file systems refuse */
static void file_name(const char *utf8, const char *ext, char *out, int cap)
{
  char l1[80];
  int i, k = 0;
  dp_l1(utf8 && utf8[0] ? utf8 : "message", l1, sizeof l1);
  for (i = 0; l1[i] && k < 40; i++) out[k++] = strchr(":/\"*?#|<>;\\", l1[i]) ? '_' : l1[i];
  out[k] = 0;
  cs_strlcpy(out + k, ext, (size_t)(cap - k));
}
/* Attachments > Remove Attachment: the shown message's attachment which taken out of it, for good */
void mc_remove_attachment(int which)
{
  DnFolder *f = dn_folder_get(ui.store, ui.rfolder);
  DnMsg *m = f ? dn_msg_get(f, ui.rid) : NULL;
  DnBuf out;
  u32 nid = 0, flags;
  DnTime received;
  int r;
  if (!ui.mime_ok || !m || which < 0 || which >= ui.natt || DP_ATT_IS_TNEF(ui.att[which])) return;
  if (m->flags & MF_PARTIAL) { dp_status("The message is still on the server: open it whole first."); return; }
  if (cs_ask("_Remove|_Cancel", tr("Remove %s from the message? It can't be brought back."), ui.rm.att[which].name) != 1) return;
  dn_buf_init(&out);
  if ((r = dn_mime_remove_part(ui.raw.p, ui.raw.n, ui.att[which], &out))) { dn_buf_free(&out); dp_status("The attachment could not be removed."); return; }
  flags = m->flags; received = m->received;
  if (dn_imap_folder_synced(ui.store, f)) {
    /* on a server: the new message goes up at the next sync and the old one is deleted there */
    if (!(r = dn_msg_add(ui.store, f, out.p, out.n, flags, received, &nid))) { dn_imap_append_later(ui.store, f, nid); mc_del(ui.store, f, ui.rid); }
  } else r = dn_msg_replace(ui.store, f, ui.rid, out.p, out.n, &nid);
  dn_buf_free(&out);
  if (r) { dp_status("The attachment could not be removed."); return; }
  dn_store_save(ui.store);
  dp_status("The attachment was removed.");
  dp_clear_message();
  dp_refresh_list(1);
  dp_show_message();
}
/* File > Save Mailbox As: every folder as an .mbox file in a drawer chosen */
void mc_save_mailbox_as(void)
{
  char dir[256] = "RAM:";
  int folders = 0, msgs = 0, r;
  if (!pick_drawer("Save Mailbox As", dir, sizeof dir)) return;
  cs_job_begin("Save Mailbox As");
  r = dn_mbox_export_all(ui.store, dir, &folders, &msgs);
  cs_job_end();
  if (r) dp_status("The mailbox could not be saved: %s", tr(dn_strerror(r)));
  else dp_status("%d folders saved (%d messages).", folders, msgs);
}
void mc_export_folder(void)
{
  DnFolder *f = dp_folder();
  char path[256];
  int count = 0;
  if (!f) return;
  file_name(f->name, ".mbox", path, sizeof path);
  {
    char p2[256];
    snprintf(p2, sizeof p2, "RAM:%s", path);
    cs_strlcpy(path, p2, sizeof path);
  }
  if (!cs_file_request(1, "Export Folder", path, sizeof path, NULL)) return;
  cs_job_begin("Export Folder");
  if (dn_mbox_export(ui.store, f, path, &count)) dp_status("The folder could not be written.");
  else dp_status("%d messages written.", count);
  cs_job_end();
}
void mc_save_message(void)
{
  char path[256], nm[64];
  if (!dp_selection(selm, self, 1)) return;
  file_name(selm[0]->subject, ".eml", nm, sizeof nm);
  snprintf(path, sizeof path, "RAM:%s", nm);
  if (!cs_file_request(1, "Save Message As", path, sizeof path, NULL)) return;
  if (dn_eml_export(ui.store, dn_folder_get(ui.store, self[0]), selm[0]->id, path)) dp_status("The message could not be written.");
  else dp_status("Saved.");
}
static int write_part(int part, const char *path)
{
  DnBuf b;
  BPTR fh;
  LONG w = -1;
  dn_buf_init(&b);
  if (dp_att_bytes(part, &b) || b.oom) { dn_buf_free(&b); return 0; }
  if ((fh = Open((STRPTR)path, MODE_NEWFILE))) { w = Write(fh, b.p ? b.p : "", (LONG)b.n); Close(fh); }
  dn_buf_free(&b);
  return w >= 0;
}
/* would opening it run something? Programs (a hunk file), scripts and the like are only saved */
static int runnable(int part, const char *name)
{
  DnBuf b;
  int r = 0;
  const char *dot = strrchr(name, '.');
  static const char *const bad[] = { ".exe", ".com", ".bat", ".cmd", ".scr", ".rexx", ".rx", ".sh", ".js", ".vbs", ".lnk", ".adf", ".dms", NULL };
  int i;
  for (i = 0; dot && bad[i]; i++) if (!Stricmp((STRPTR)dot, (STRPTR)bad[i])) return 1;
  dn_buf_init(&b);
  if (!dp_att_bytes(part, &b) && b.n >= 4 && dn_get32((const u8 *)b.p) == 0x3F3) r = 1;
  dn_buf_free(&b);
  return r;
}
void mc_save_attachments(int which, int open)
{
  static char dir[256] = "RAM:";
  char path[300];
  int i, ok = 0;
  if (!ui.mime_ok || !ui.natt) return;
  if (which >= ui.natt) return;
  if (open && which >= 0) {
    const char *nm = ui.rm.att[which].name;
    if (runnable(ui.att[which], nm)) {
      if (cs_ask("_Save As...|_Cancel", "%s could run a program, so Dispatch doesn't open it. Save it instead?", nm) == 1) mc_save_attachments(which, 0);
      return;
    }
    pic_temp_name(nm, path, sizeof path);
    if (!write_part(ui.att[which], path)) { dp_status("The attachment could not be written."); return; }
    {
      char cmd[400];
      BPTR in = Open((STRPTR)"NIL:", MODE_OLDFILE);
      snprintf(cmd, sizeof cmd, "Run >NIL: SYS:Utilities/MultiView \"%s\"", path);
      if (in && SystemTags((STRPTR)cmd, SYS_Input, in, SYS_Output, 0, TAG_DONE) == -1) Close(in);
    }
    dp_status("%s opens in MultiView (the datatypes show it).", nm);
    return;
  }
  if (which >= 0) {
    snprintf(path, sizeof path, "%s", dir);
    AddPart((STRPTR)path, (STRPTR)ui.rm.att[which].name, sizeof path);
    if (!cs_file_request(1, "Save Attachment", path, sizeof path, NULL)) return;
    if (write_part(ui.att[which], path)) { dp_status("Saved."); cs_strlcpy(dir, path, sizeof dir); *PathPart((STRPTR)dir) = 0; }
    else dp_status("The attachment could not be written.");
    return;
  }
  if (!pick_drawer("Save All Attachments", dir, sizeof dir)) return;
  for (i = 0; i < ui.natt; i++) {
    cs_strlcpy(path, dir, sizeof path);
    AddPart((STRPTR)path, (STRPTR)ui.rm.att[i].name, sizeof path);
    if (write_part(ui.att[i], path)) ok++;
  }
  dp_status("%d attachments saved.", ok);
}

/* ---------------------------------------------------------------- junk: blocked and safe senders */
void mc_block_sender(int how)
{
  int n = dp_selection(selm, self, MAXSEL), i, own = 0;
  for (i = 0; i < n; i++) {
    const char *a = selm[i]->from_addr;
    if (!a || !a[0]) continue;
    if (how == 2) { const char *d = dn_addr_domain(a); if (d[0]) dn_junk_add(ui.store, DN_JUNK_SAFE, d); }
    else if (dn_junk_add(ui.store, how ? DN_JUNK_SAFE : DN_JUNK_BLOCKED, a) == DN_EINVAL) own++;
  }
  dn_store_save(ui.store);
  if (own) { dp_status("That is one of your own addresses: your own mail isn't blocked."); return; }
  if (how == 0) { mc_move_kind(FK_JUNK, "Block Sender"); dp_status("Mail from them goes to Junk Email."); }
  else dp_status("Mail from them is never treated as junk.");
}

/* ---------------------------------------------------------------- undo, source */
void mc_undo(int redo)
{
  char w[64];
  int r;
  cs_strlcpy(w, redo ? (ui.undo.done < ui.undo.n ? ui.undo.s[ui.undo.done].what : "") : un_undo_what(&ui.undo), sizeof w);
  r = redo ? un_redo(&ui.undo, ui.store) : un_undo(&ui.undo, ui.store);
  if (r == DN_EINVAL) return;
  dp_status(redo ? "Redone: %s" : "Undone: %s", tr(w));
  after(1);
}
void mc_view_source(void)
{
  DnBuf raw;
  if (!dp_selection(selm, self, 1)) return;
  dn_buf_init(&raw);
  if (!dn_msg_read(ui.store, dn_folder_get(ui.store, self[0]), selm[0]->id, &raw)) dlg_source(raw.p ? raw.p : "", raw.n);
  dn_buf_free(&raw);
}
