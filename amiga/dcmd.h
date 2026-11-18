/*
 * dcmd.h - Dispatch's commands: their numbers (in blocks by ribbon tab, so adding one never moves
 * another: CMD=n and saved settings refer to them), the command table, Dispatch's own icons, the
 * menu layout, the ribbons (Mail, Calendar, People and Tasks, each with its own Home tab, and the
 * composer's), the drop-down lists and the right-click menus. Plain data on Cornerstone's portable
 * kit (cs_cmd.h, cs_ribbon.h), so tests/uitest.c checks it natively: every command known, the menus
 * within Intuition's limits (31 menus, 63 items, 31 in a submenu), no shortcut twice, every tab
 * fitting a 640-pixel window in every language, every string translated.
 *
 * MailCraft's command ids (crates/engine/src/catalog.rs) are given in the comments, as the gap
 * document lists them.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_DCMD_H
#define DISPATCH_DCMD_H

#include "cs_cmd.h"
#include "cs_ribbon.h"
#include "cs_icon.h"

enum {
  /* File (the File page, Backstage) */
  ID_FILEPAGE = 100, ID_INFO, ID_ACC_ADD, ID_ACC_EDIT, ID_ACC_REMOVE, ID_STORE_OPEN, ID_STORE_SAVE, ID_STORE_SAVEAS,
  ID_IMPORT, ID_IMPORT_TREE, ID_EXPORT_FOLDER, ID_SAVE_MSG, ID_SAVE_ATTACH, ID_OPTIONS, ID_SIGNATURES, ID_AUTOREPLY,
  ID_RULES, ID_ABOUT, ID_QUIT, ID_OPEN_SHARED_CAL, ID_ACCOUNT_PAGE, ID_EXPORT_CAL, ID_EXPORT_CONTACTS,
  ID_REMOVE_ATTACH,                              /* (round 3) Attachments > Remove Attachment, on a received message */
  /* Quick Access, Edit */
  ID_UNDO = 200, ID_REDO, ID_CUT, ID_COPY, ID_PASTE, ID_SELECTALL, ID_TELLME, ID_KEYTIPS,
  /* Home (Mail) */
  ID_NEWMAIL = 300, ID_NEWMAIL_WINDOW, ID_NEWITEMS, ID_NEWAPPT, ID_NEWMEETING, ID_NEWCONTACT, ID_NEWTASK,
  ID_DELETE, ID_DELPERM, ID_ARCHIVE, ID_JUNKLIST, ID_JUNK, ID_NOTJUNK, ID_BLOCK, ID_NEVERBLOCK, ID_NEVERBLOCKDOM, ID_JUNKOPTS,
  ID_REPLY, ID_REPLYALL, ID_FORWARD, ID_FWDATTACH, ID_REPLYMEETING, ID_REPLYDEL,
  ID_MOVELIST, ID_MOVE, ID_COPYTO, ID_RULESLIST, ID_RULE_CREATE, ID_RULE_ALWAYS, ID_RULE_DELETE, ID_RULE_ENABLE,
  ID_TOGGLEREAD, ID_MARKREAD, ID_MARKUNREAD, ID_CATLIST, ID_CLEARCATS, ID_CATS_ALL, ID_CAT_NEW, ID_CAT_RENAME, ID_CAT_DELETE,
  ID_FOLLOWLIST, ID_FLAG_TODAY, ID_FLAG_TOMORROW, ID_FLAG_THISWEEK, ID_FLAG_NEXTWEEK, ID_FLAG_NODATE, ID_FLAG_CUSTOM,
  ID_FLAG, ID_COMPLETE, ID_CLEARFLAG, ID_REMINDER, ID_SNOOZELIST, ID_SNOOZE_LATER, ID_SNOOZE_TOMORROW, ID_SNOOZE_WEEKEND,
  ID_SNOOZE_NEXTWEEK, ID_PIN, ID_ADDTASK, ID_SEARCHPEOPLE, ID_ADDRBOOK, ID_FILTERLIST, ID_FILTER_ALL, ID_FILTER_UNREAD,
  ID_FILTER_FLAGGED, ID_FILTER_ATTACH, ID_FILTER_IMPORTANT, ID_FILTER_TOME, ID_FILTER_CATEGORIZED,
  ID_FINDRELATED, ID_FROMSENDER, ID_ADDSENDER, ID_VIEWSOURCE, ID_RESEND, ID_OPENMSG,
  ID_CAT_FIRST = 380,                            /* ID_CAT_FIRST + i: category i on or off (32 of them) */
  /* Send / Receive */
  ID_SENDRECV = 420, ID_PROGRESS, ID_CANCELALL, ID_OFFLINE,
  /* Folder */
  ID_FOLDER_NEW = 500, ID_FOLDER_RENAME, ID_FOLDER_MOVE, ID_FOLDER_DELETE, ID_FOLDER_GOTO, ID_MARKALLREAD, ID_RUNRULES,
  ID_EMPTY, ID_FAVORITE, ID_FOLDER_PROPS, ID_COMPACT,
  /* View */
  ID_VIEWLIST = 600, ID_VIEW_COMPACT, ID_VIEW_SINGLE, ID_VIEW_PREVIEW, ID_RESETVIEW, ID_CONVERSATIONS, ID_PREVIEWLIST,
  ID_PREVIEW_OFF, ID_PREVIEW_1, ID_PREVIEW_2, ID_PREVIEW_3, ID_ARRANGELIST, ID_SORT_DATE, ID_SORT_FROM, ID_SORT_TO,
  ID_SORT_SUBJECT, ID_SORT_SIZE, ID_SORT_IMPORTANCE, ID_SORT_FLAG, ID_SORT_CATEGORY, ID_SORT_ATTACH, ID_SORT_READ,
  ID_REVERSE, ID_GROUPS, ID_GROUPSLIST, ID_COLLAPSE_GROUP, ID_EXPAND_GROUP, ID_COLLAPSE_ALL, ID_EXPAND_ALL,
  ID_FOLDERPANE, ID_READLIST, ID_READ_RIGHT, ID_READ_BOTTOM, ID_READ_OFF, ID_DENSITY, ID_REMINDERS, ID_ZOOMLIST,
  ID_ZOOM_SMALL, ID_ZOOM_NORMAL, ID_ZOOM_LARGE, ID_SIMPLIFIED, ID_MINIMISE, ID_STATUSBAR, ID_DARK,
  /* Navigation */
  ID_GO_MAIL = 700, ID_GO_CAL, ID_GO_PEOPLE, ID_GO_TASKS, ID_GO_NOTES,
  /* Search */
  ID_SEARCH = 800, ID_SCOPELIST, ID_SCOPE_FOLDER, ID_SCOPE_SUB, ID_SCOPE_MAILBOX, ID_SCOPE_ALL, ID_CLOSESEARCH,
  ID_REF_FROM, ID_REF_SUBJECT, ID_REF_ATTACH, ID_REF_CATEGORIZED, ID_REF_UNREAD, ID_REF_FLAGGED, ID_REF_IMPORTANT,
  ID_RECENTLIST, ID_SERVERSEARCH, ID_SEARCHING,
  ID_RECENT_FIRST = 830,                         /* ID_RECENT_FIRST + i: recent search i (10) */
  /* Help */
  ID_HELP = 900, ID_WHATSNEW,
  /* the composer: Message, Insert, Options, Format Text, Review */
  ID_C_SEND = 1000, ID_C_SAVEDRAFT, ID_C_DISCARD, ID_C_CLOSE, ID_C_CHECKNAMES, ID_C_ADDRBOOK, ID_C_ATTACH, ID_C_REMOVEATT,
  ID_C_ATTACHITEM, ID_C_SIGLIST, ID_C_SIG_NONE, ID_C_SIG_FIRST, ID_C_LINK, ID_C_FOLLOWUP, ID_C_HIGH, ID_C_LOW, ID_C_BCC,
  ID_C_FROM, ID_C_RECEIPT, ID_C_DELAY, ID_C_REPLYTO, ID_C_PLAIN, ID_C_HTML, ID_C_FIND, ID_C_REPLACE, ID_C_WORDCOUNT,
  ID_C_DATETIME, ID_C_SYMBOLLIST, ID_C_BOLD, ID_C_ITALIC, ID_C_UNDERLINE, ID_C_BULLETS, ID_C_NUMBERING, ID_C_CLEARFMT,
  ID_C_INDENT, ID_C_BUSINESSCARD, ID_C_CALENDAR, ID_C_PICTURE, ID_C_POPOUT, ID_C_UNDO, ID_C_REDO, ID_C_SELECTALL,
  /* (round 3) rich text: Format Painter, and the Font, Font Size, Font Color and Highlight lists */
  ID_C_PAINTER, ID_C_FONTLIST, ID_C_SIZELIST, ID_C_COLORLIST, ID_C_HILITELIST,
  /* Calendar */
  ID_CAL_NEWALLDAY = 1100, ID_CAL_NEWRECUR, ID_CAL_TODAY, ID_CAL_NEXT7, ID_CAL_BACK, ID_CAL_FWD, ID_CAL_GOTO, ID_CAL_DAY,
  ID_CAL_WORKWEEK, ID_CAL_WEEK, ID_CAL_MONTH, ID_CAL_ADD, ID_CAL_REMOVE, ID_CAL_OPEN, ID_CAL_SUBSCRIBE, ID_CAL_SHOW,
  ID_CAL_OVERLAY, ID_CAL_EMAIL, ID_CAL_SEARCH, ID_APPT_OPEN, ID_APPT_DELETE,
  /* (round 3) the Appointment tab, Refresh of an Internet calendar */
  ID_APPT_EDIT, ID_APPT_MOVE, ID_APPT_DELOCC, ID_APPT_FORWARD, ID_APPT_SAVEICS, ID_APPT_COPY, ID_APPT_FINDTIME, ID_APPT_TRACKING,
  ID_APPT_INVITE, ID_APPT_CANCELMEET, ID_APPT_CONTACT, ID_APPT_SHOWASLIST, ID_SHOWAS_FREE, ID_SHOWAS_TENTATIVE, ID_SHOWAS_BUSY,
  ID_SHOWAS_OOF, ID_SHOWAS_ELSEWHERE, ID_APPT_REMLIST, ID_REM_NONE, ID_REM_5, ID_REM_15, ID_REM_30, ID_REM_60, ID_REM_DAY,
  ID_APPT_RECUR, ID_APPT_ZONES, ID_APPT_CATEGORIZE, ID_APPT_PRIVATE, ID_APPT_HIGH, ID_CAL_REFRESH, ID_IMPORT_PIM,
  /* People */
  ID_PPL_DELETE = 1200, ID_PPL_EMAIL, ID_PPL_MEETING, ID_PPL_EDIT, ID_PPL_FAVORITE, ID_PPL_FORWARD, ID_PPL_MERGE,
  ID_PPL_CATEGORIZE, ID_PPL_SEARCH, ID_PPL_NEWGROUP,
  /* Meeting (an invitation in the reading pane) */
  ID_MEET_ACCEPT = 1250, ID_MEET_TENTATIVE, ID_MEET_DECLINE, ID_MEET_PROPOSE, ID_MEET_EMAIL,
  /* Tasks */
  ID_TASK_DELETE = 1300, ID_TASK_COMPLETE, ID_TASK_REMOVE, ID_TASK_EDIT, ID_TASK_REPORT, ID_TASK_TODAY, ID_TASK_TOMORROW,
  ID_TASK_THISWEEK, ID_TASK_NEXTWEEK, ID_TASK_NODATE, ID_TASK_CUSTOM, ID_TASK_FILTERLIST, ID_TASK_F_ACTIVE, ID_TASK_F_ALL,
  ID_TASK_F_COMPLETED, ID_TASK_F_TODAY, ID_TASK_F_OVERDUE, ID_TASK_CATEGORIZE, ID_TASK_HIGH, ID_TASK_LOW, ID_TASK_RECUR,
  /* not in the menus: classes reporting, contextual tab switches */
  ID_LISTCHG = 1900, ID_LISTOPEN, ID_FOLDERCHG, ID_RAILCHG, ID_STATUSCLICK, ID_BACKSTAGE, ID_SEARCHGO, ID_READLINK,
  ID_ATTCLICK, ID_FOLDERDROP, ID_HEADERCLICK, ID_COMPOSE_EVENT, ID_PIMCHG, ID_TIMER, ID_ESCAPE, ID_READHOVER,
  ID_PIMOPEN, ID_APPT_SELECTED, ID_MEET_SELECTED, ID_READINVITE, ID_DOUBLESTART
};

/* Dispatch's own icons (CS_IC_APP + n) */
enum { IC_MAIL = CS_IC_APP, IC_CALENDAR, IC_PEOPLE, IC_TASKS, IC_NEWMAIL, IC_REPLY, IC_REPLYALL, IC_FORWARD, IC_ARCHIVE,
       IC_JUNK, IC_MOVETO, IC_RULES, IC_CATEGORY, IC_UNREAD, IC_FLAG, IC_FLAGDONE, IC_PIN, IC_SNOOZE, IC_REMINDER,
       IC_SENDRECV, IC_OFFLINE, IC_FOLDER, IC_NEWFOLDER, IC_FAVORITE, IC_CONVERSATION, IC_READPANE, IC_FILTER,
       IC_ADDRBOOK, IC_ATTACH, IC_SIGNATURE, IC_HIGH, IC_LOW, IC_SEND, IC_DRAFT, IC_ACCOUNT, IC_NEWAPPT, IC_TASKNEW,
       IC_CONTACTNEW, IC_SOURCE, IC_INBOX, IC_SENT, IC_TRASH, IC_OUTBOX, IC_GROUPS, IC_VIEW, IC_EMPTY, IC_TODAY,
       IC_DAY, IC_WEEK, IC_MONTH, IC_PROGRESS, IC_RECEIPT, IC_DELAY, IC_SEARCHFOLDER, IC_PAINTER, IC_FONTCOLOR, IC_HIGHLIGHT,
       IC_DISPATCH_N };
extern const char *const dispatch_icons[], *const dispatch_icon_names[];
#define DISPATCH_NICONS (IC_DISPATCH_N - CS_IC_APP)

extern const CsCommand dispatch_commands[];
extern const int dispatch_ncommands;
extern const CsMenuItem dispatch_menus[];

/* the ribbons: one per module (each with its own Home tab, as Outlook's changes with the module)
   and the composer's */
enum { RB_MAIL, RB_CALENDAR, RB_PEOPLE, RB_TASKS, RB_COMPOSE, RB_N };
extern const CsRibbonDef dispatch_ribbons[RB_N];

/* the drop-down lists: entries (English, NULL-ended) and the command each entry runs. The Move,
   Categorize, Signature and Recent Searches lists are filled at run time (dc_set_list) */
const char *const *dc_list(unsigned long id);
/* the command a list's entry stands for (value -1, the button itself: its own default) */
unsigned long dc_list_target(unsigned long id, long value);
/* a run-time list: n entries (Latin-1, copied, cut at 47 characters), each running ids[i] */
void dc_set_list(unsigned long id, const char *const *labels, const unsigned long *ids, int n);

/* the right-click menus (0: a line) */
extern const unsigned long dc_ctx_message[], dc_ctx_folder[], dc_ctx_reading[], dc_ctx_attach[], dc_ctx_compose[];
extern const int dc_nctx_message, dc_nctx_folder, dc_nctx_reading, dc_nctx_attach, dc_nctx_compose;
/* (round 3) an appointment, an empty day or hour, a contact, a task */
extern const unsigned long dc_ctx_appt[], dc_ctx_calday[], dc_ctx_contact[], dc_ctx_task[];
extern const int dc_nctx_appt, dc_nctx_calday, dc_nctx_contact, dc_nctx_task;
/* the File page's column (~0UL: a line), 0-ended */
extern const unsigned long dc_filepage[];

void dc_init(void);              /* the tables registered, the icons handed over */

#endif
