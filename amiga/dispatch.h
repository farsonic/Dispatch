/*
 * dispatch.h - what the parts of Dispatch's Amiga front end share: the program's state (the store,
 * the module and folder shown, the list, the message open, the settings), its own MUI classes (the
 * rail, the folder pane, the message list, the reading pane, the Calendar/People/Tasks view, the
 * composer's text), the windows and dialogs, and main.c's helpers. The classes draw in
 * Cornerstone's theme (cs_theme.h) and report to main.c through MUIM_Application_ReturnID with the
 * ID_ numbers of dcmd.h, as the ribbon and the menus do.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_H
#define DISPATCH_H

#include "cs_amiga.h"
#include "dcmd.h"
#include "mlist.h"
#include "fpane.h"
#include "rlayout.h"
#include "undo.h"
#include "etext.h"
#include "../core/store.h"
#include "../core/mime.h"
#include "../core/html.h"
#include "../core/search.h"
#include "../core/compose.h"

#define DISPATCH_VERSION "0.1"
#define DISPATCH_DATE "18.11.2026"

/* the tags of Dispatch's own classes: a block of its own (TAG_USER | 'DP' << 16) */
#define DP_TAG(n) (TAG_USER | 0x44500000UL | (ULONG)(n))

/* ---- the rail (railmui.c): Mail, Calendar, People, Tasks down the window's left edge */
struct MUI_CustomClass *rail_class(void);
#define MUIA_Rail_Active    DP_TAG(0x100)   /* (set, get, notify) the module shown, 0-3 */
#define MUIA_Rail_Unread    DP_TAG(0x101)   /* (set) the Inboxes' unread count on Mail's button */

/* ---- the folder pane (fpanemui.c) */
struct MUI_CustomClass *fpane_class(void);
#define MUIA_FPane_View     DP_TAG(0x200)   /* (init) FpView * */
#define MUIA_FPane_Scroll   DP_TAG(0x201)   /* (init) its scroll bar */
#define MUIA_FPane_Folder   DP_TAG(0x202)   /* (set, get, notify) the folder selected (an id) */
#define MUIA_FPane_Top      DP_TAG(0x203)   /* (set) the first row shown (the scroll bar) */
#define MUIM_FPane_Refresh  DP_TAG(0x210)   /* the rows were made again: drawn */

/* ---- the message list (mlistmui.c) */
struct MUI_CustomClass *mlist_class(void);
#define MUIA_MList_View     DP_TAG(0x300)   /* (init) MlView * */
#define MUIA_MList_Scroll   DP_TAG(0x301)   /* (init) its scroll bar */
#define MUIA_MList_Top      DP_TAG(0x302)   /* (set) pixels scrolled (the scroll bar) */
#define MUIA_MList_Changed  DP_TAG(0x303)   /* (notify) the selection or focus changed by the user */
#define MUIA_MList_Open     DP_TAG(0x304)   /* (notify) a double click or Return on a message */
#define MUIA_MList_Mode     DP_TAG(0x305)   /* (set) LV_COMPACT, LV_SINGLE, LV_PREVIEW */
#define MUIA_MList_Header   DP_TAG(0x306)   /* (notify) a click on the header: a column (MLC_) + 1, or 100 + filter tab */
#define MUIA_MList_Empty    DP_TAG(0x307)   /* (set) the words shown when there are no rows (English) */
#define MUIM_MList_Refresh  DP_TAG(0x310)   /* the rows were made again (heights from the mode): drawn, focus shown */
#define MUIM_MList_Redraw   DP_TAG(0x311)   /* marks changed: drawn again */
enum { LV_COMPACT, LV_SINGLE, LV_PREVIEW };

/* ---- the reading pane (readmui.c) */
typedef struct ReadAtt { char name[64]; char size[16]; int part; } ReadAtt;
/* (round 4) an attachment that is a file inside a winmail.dat (core/tnef.c): its part and its index */
#define DP_ATT_TNEF(part, k)  (0x40000000 | ((part) << 8) | (k))
#define DP_ATT_IS_TNEF(c)     (((c) & 0x40000000) != 0)
#define DP_ATT_PART(c)        (((c) & 0x3FFFFFFF) >> 8)
#define DP_ATT_FILE(c)        ((c) & 0xFF)
int dp_att_bytes(int code, DnBuf *out);        /* main.c: an attachment's bytes, either kind */
typedef struct ReadMsg {
  char subject[200], from[200], to[400], cc[400], date[48];
  const char *info;                         /* a line under the header (flag due, replied ...), NULL none */
  int remote;                               /* pictures on the web not downloaded */
  int importance, flagged;
  ReadAtt att[16]; int natt, moreatt;
  int invite;                               /* a meeting request: the info line has Accept, Tentative, Decline, Propose (ID_READINVITE: 0-3) */
  DnDoc *doc;                               /* owned by main.c */
  /* (round 4) picture i's bytes (a cid: part or a data: address of the message; never the web's): 1 */
  int (*img)(int image, DnBuf *out);
} ReadMsg;
struct MUI_CustomClass *read_class(void);
#define MUIA_Read_Msg       DP_TAG(0x400)   /* (set) ReadMsg * or NULL (nothing selected) */
#define MUIA_Read_Scroll    DP_TAG(0x401)   /* (init) its scroll bar */
#define MUIA_Read_Top       DP_TAG(0x402)   /* (set) pixels scrolled */
#define MUIA_Read_Link      DP_TAG(0x403)   /* (notify) a link clicked: its DnDoc.links index */
#define MUIA_Read_Hover     DP_TAG(0x404)   /* (notify) the link under the pointer, -1 none */
#define MUIA_Read_Att       DP_TAG(0x405)   /* (notify) an attachment's action: index * 4 + action (0 open, 1 save, 2 save all) */
#define MUIA_Read_Zoom      DP_TAG(0x406)   /* (set) 0 smaller, 1 normal, 2 larger */
#define MUIA_Read_Empty     DP_TAG(0x407)   /* (set) the words shown without a message (English) */
#define MUIM_Read_Copy      DP_TAG(0x410)   /* the text (or the selection) to the clipboard */
#define MUIA_Read_Invite    DP_TAG(0x408)   /* (notify, get) a button of the invitation bar: 0 accept, 1 tentative, 2 decline, 3 propose */

/* ---- Calendar, People, Tasks (pimmui.c): one class, a mode each */
struct MUI_CustomClass *pim_class(void);
#define MUIA_Pim_Mode       DP_TAG(0x500)   /* (init) 1 calendar, 2 people, 3 tasks */
#define MUIA_Pim_Store      DP_TAG(0x501)   /* (init) DnStore * */
#define MUIA_Pim_View       DP_TAG(0x502)   /* (set, get) calendar: 0 day, 1 work week, 2 week, 3 month; tasks: the filter */
#define MUIA_Pim_Day        DP_TAG(0x503)   /* (set, get) the day shown (days since 1970) */
#define MUIM_Pim_Refresh    DP_TAG(0x510)
/* (round 3) what is selected in the view, and how it is shown; selection changes report ID_PIMCHG,
   a double click (or Return) ID_PIMOPEN, through MUIM_Application_ReturnID */
#define MUIA_Pim_Selected   DP_TAG(0x504)   /* (set, get) the event, contact or task selected (pim.h's id), 0 none */
#define MUIA_Pim_SelStart   DP_TAG(0x505)   /* (set, get) calendar: the selected occurrence's start */
#define MUIA_Pim_SelMinute  DP_TAG(0x506)   /* (get) calendar: the time of day clicked (minutes; -1: a day, no time) */
#define MUIA_Pim_Overlay    DP_TAG(0x507)   /* (set, get) calendar: the visible calendars over one another (1) or side by side */
#define MUIA_Pim_Filter     DP_TAG(0x508)   /* (set) people: only those holding these words (Latin-1; "" all) */
#define MUIA_Pim_SelCal     DP_TAG(0x509)   /* (get) calendar: the selected event's calendar */
#define MUIM_Pim_Tick       DP_TAG(0x511)   /* (the timer's input handler) ID_TIMER to the application */

/* ---- the composer's text (editmui.c, Cornerstone's text view) */
struct MUI_CustomClass *edit_class(void);
void edit_class_free(void);
#define MUIA_View_Text      DP_TAG(0x600)   /* (init) EText * */
#define MUIA_View_VScroll   DP_TAG(0x601)
#define MUIA_View_HScroll   DP_TAG(0x602)
#define MUIA_View_Top       DP_TAG(0x603)
#define MUIA_View_Left      DP_TAG(0x604)
#define MUIA_View_Changed   DP_TAG(0x605)   /* (notify) */
#define MUIA_View_Wrap      DP_TAG(0x606)
#define MUIA_View_FontSize  DP_TAG(0x607)
#define MUIA_View_Pick      DP_TAG(0x608)   /* (set, get, notify) an entry chosen in a list it owned */
#define MUIA_View_Pics      DP_TAG(0x609)   /* (init) const RichPic *: the composer's pictures, drawn as their names */
#define MUIA_View_NPics     DP_TAG(0x60A)   /* (init) int *: how many there are */
#define MUIA_View_Rich      DP_TAG(0x60B)   /* (set, get) the text drawn with its formatting (HTML messages) */
#define MUIA_View_Selected  DP_TAG(0x60C)   /* (notify) a selection made with the mouse (Format Painter) */
#define MUIM_View_Refresh   DP_TAG(0x610)

void dispatch_classes_free(void);
void mlist_class_free(void), fpane_class_free(void), rail_class_free(void), read_class_free(void), pim_class_free(void);

/* ---- clip.c: the clipboard (iffparse, FTXT, Latin-1) */
int  clip_write(const char *s, long len);
char *clip_read(long *len);                 /* malloc'd; NULL if empty */

/* ---- the settings (Dispatch.prefs) */
typedef struct Prefs {
  int lang, dark, large, tips;
  int view, preview, readpane, convs, groups, sort, descending, density, zoom;
  int simplified, minimised, statusbar, folderpane;
  int markread, offline, flowed;
  int scope;                                /* the search's: 0 folder, 1 subfolders, 2 mailbox, 3 all */
} Prefs;
enum { RP_RIGHT, RP_BOTTOM, RP_OFF };

/* ---- the program's state */
typedef struct Ui {
  DnStore *store;
  int module;                               /* 0 mail, 1 calendar, 2 people, 3 tasks */
  u32 folder;                               /* the folder shown */
  MlView lv; FpView fv;
  UnStack undo;
  int searching; char query[256]; DnQuery *q; char recent[10][128]; int nrecent;
  /* the message shown in the reading pane */
  u32 rfolder, rid; DnBuf raw; DnMime mime; int mime_ok; DnDoc *doc; ReadMsg rm; int att[16], natt;
  char status[200];
} Ui;
extern Ui ui;
extern Prefs prefs;
extern Object *app, *win, *ribbons[RB_N], *ribbonpage, *rail, *fpane, *mlist, *readp, *status, *searchbox, *pimv[4];

/* ---- main.c */
void dp_command(ULONG id, LONG value);
void dp_status(const char *fmt, ...);       /* English format, translated; shown in the status bar */
void dp_refresh_list(int rebuild);          /* the list made again (rebuild 1: from the folder) and drawn */
void dp_refresh_folders(void);
void dp_refresh_states(void);               /* ribbons and menus' enabled and ticked states */
void dp_show_message(void);                 /* the list's focus in the reading pane */
void dp_clear_message(void);               /* the reading pane emptied (before folders change) */
void dp_select_folder(u32 id);
void dp_window_title(void);                  /* the folder (or module) shown, in the title */
void dp_show_module(int m);                 /* Mail 0, Calendar 1, People 2, Tasks 3 */
struct PimInvite;
const struct PimInvite *dp_invite(void);    /* the meeting the message shown carries, NULL none */
DnFolder *dp_folder(void);                  /* the folder shown (NULL while searching every folder) */
DnAccount *dp_account(void);                /* its account */
int  dp_selection(DnMsg **out, u32 *folders, int max);   /* the messages selected (conversations whole) */
void prefs_write(void);
int  dp_ask(const char *gadgets, const char *fmt, const char *arg);   /* cs_ask with the main window */
extern const char *const dp_month_names[12];

/* ---- composewin.c */
enum { CM_NEW, CM_REPLY, CM_REPLYALL, CM_FORWARD, CM_FWDATTACH, CM_DRAFT, CM_RESEND, CM_TO };
void compose_open(int mode, DnFolder *f, u32 id, const char *to);   /* a composer window */
void compose_open_with(DnCompose *c);       /* a new one with c's people, subject, text and attachments (taken from c) */
int  compose_event(ULONG id, LONG value);   /* 1 if a composer's command */
void progress_open(void);                    /* Show Progress (progresswin.c) */
void progress_refresh(int force);            /* after each Send/Receive step: at most once a second unless forced */
int  progress_event(ULONG id);               /* 1 if the progress window's */
void compose_close_all(void);               /* at the end: every open one offered to Drafts */
int  compose_count(void);
void dlg_whats_new(void);                  /* (round 4) Help > What's New: the README's newest round in a window */
void compose_autosave(DnTime now);         /* (round 4) timed saving of messages being written (compose.autosave minutes) */
int  compose_state(unsigned long id);       /* a composer command's CSS_ state (for the composer that is in front) */

/* ---- dialogs.c */
void dlg_options(void);
int  dlg_account(DnAccount *a, int adding); /* 1 if changed */
void dlg_rules(void);
void dlg_rule_from_message(const DnMsg *m, int always_move);
void dlg_categories(void);
u32  dlg_pick_folder(const char *title, u32 current);   /* 0 if cancelled */
void dlg_folder_props(DnFolder *f);
void dlg_source(const char *raw, size_t n);
void dlg_signatures(void);
void dlg_junk_options(void);
void dlg_auto_replies(void);                 /* File > Automatic Replies (kept on this computer) */
void dlg_about(void);
void dlg_message_window(DnFolder *f, u32 id);   /* a message in a window of its own */
int  dlg_date(const char *title, DnTime *t); /* a day (and time) typed: 1 if given */
int  dlg_password(const DnAccount *a, const char *what, char *out, int cap);

/* ---- backstage.c: the File page */
Object *backstage_make(void);
void backstage_show(ULONG page);            /* the page group to page 1 and that command's page */
void backstage_pick(ULONG id);              /* a command clicked in its column */
void backstage_refresh(void);
LONG backstage_value(void);                 /* the command its column reported last */
extern Object *mainpages;                   /* page 0 the window's contents, page 1 the File page */

/* ---- mailcmd.c: what is done to messages and folders */
void mc_mark(u32 set, u32 clear, const char *what);
void mc_toggle_read(void);
void mc_flag(int how);                      /* ID_FLAG_TODAY ... */
void mc_snooze(int how);
void mc_categorize(int cat);                /* -1: clear all */
void mc_move_to(u32 folder, int copy);
void mc_move_kind(int kind, const char *what);   /* to the account's Deleted Items, Archive, Junk ... */
void mc_delete_perm(void);
void mc_folder_new(void);
void mc_folder_rename(void);
void mc_folder_move(void);
void mc_folder_delete(void);
void mc_mark_all_read(void);
void mc_empty_folder(void);
void mc_run_rules(void);
void mc_compact(void);
void mc_import(int tree);
void mc_export_folder(void);
void mc_save_mailbox_as(void);               /* every folder as .mbox files (core/mailtools.c) */
void mc_remove_attachment(int i);            /* the reading pane's attachment i taken off the message */
void mc_save_message(void);
void mc_save_attachments(int which, int open);   /* which -1: all */
void mc_block_sender(int how);              /* 0 block, 1 never block, 2 never block the domain */
void mc_undo(int redo);
void mc_view_source(void);
/* changes to messages that a server follows (the IMAP journal for IMAP folders, else the store) */
int  mc_flags(DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear);
int  mc_move_op(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *nid);
int  mc_copy_op(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *nid);
int  mc_del(DnStore *s, DnFolder *f, u32 id);

#endif
