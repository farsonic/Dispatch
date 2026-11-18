/*
 * proto_ui.h - the protocols (core/imap.c, pop3.c, smtp.c) as the interface drives them:
 * Send/Receive runs as sessions stepped from the MUI loop (each step waits at most a few
 * milliseconds, so the window stays live), one account after another: the Outbox through SMTP,
 * then the account's IMAP sync or POP3 download. Passwords are asked once a session through the
 * function given (dlg_password), kept in memory for the session only, never written; wiped at the
 * end. The network is the process's (dn_amiga_net); tests/proto_stub.c stands in natively.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_PROTO_UI_H
#define DISPATCH_PROTO_UI_H

#include "../core/store.h"
#include "../core/compose.h"
#include "../core/calendar.h"
#include "../core/contacts.h"

typedef struct UiSyncResult { int received, sent, refused, errors, junked, autoreplied, searched, found, brought; int davdown, davup, davconflicts, dav; char message[200]; } UiSyncResult;
/* one step of Send/Receive, for the progress window: kind 0 sending (SMTP), 1 IMAP, 2 POP3, 3 calendars and contacts (CalDAV/CardDAV);
   state 0 waiting, 1 running, 2 done, 3 failed, 4 cancelled; what (English or a folder's name),
   done of total (0 if not known), err (English) when it failed */
typedef struct UiJobInfo { u32 account; int kind, state; u32 done, total; char what[80], err[120]; } UiJobInfo;
/* asks for a password: what is "incoming mail" or "outgoing mail" (English); 0 if cancelled */
typedef int (*UiPasswordFn)(void *ctx, const DnAccount *a, const char *what, char *out, int cap);

void ui_proto_init(UiPasswordFn pw, void *ctx, DnTime (*now)(void));
/* (round 4) where the calendars and address books are, for CalDAV/CardDAV (pim_core.c's
   pim_dav_sets): after the mail of an account with dav.url, its collections are synced too */
void ui_proto_set_pim(int (*sets)(DnStore *s, DnCalSet **cals, DnPeople **ppl));
int  ui_proto_available(void);              /* a TCP/IP stack is running */
/* account 0: every account with servers; send_only: the Outbox only. DN_OK when started */
int  ui_sync_start(DnStore *s, u32 account, int send_only);
/* DN_EAGAIN while it runs; DN_OK when done (res says what came of it) */
int  ui_sync_step(DnStore *s, UiSyncResult *res);
int  ui_sync_running(void);
/* More Results on the Server: words (UTF-8) looked for in folder on its IMAP server; the matches
   that aren't here come down as headers (res.searched set, res.found and res.brought) */
int  ui_server_search(DnStore *s, u32 folder, const char *words);
void ui_sync_cancel(void);
const char *ui_sync_status(char *buf, int cap);   /* "Work: Inbox 12 of 40" (English) */
int  ui_sync_jobs(UiJobInfo *out, int max);       /* the steps of the last (or running) Send/Receive */
void ui_proto_set_tz(int (*tzoff)(void));         /* the local zone's offset in minutes, for automatic replies' Date */
/* the account's servers tried (logging in), a line per server into report; blocking, with cs_progress */
int  ui_test_account(DnStore *s, DnAccount *a, char *report, int cap);
void ui_forget_password(u32 account);
/* (round 4) Automatic Replies on each IMAP account's server too (Sieve, core/sieve.h): the store's
   autoreply settings put up (on) or taken down; blocking, with cs_progress; a line an account into
   report. DN_OK when every server took it */
int  ui_sieve_apply(DnStore *s, int on, char *report, int cap);
void ui_proto_exit(void);                   /* sessions ended, passwords wiped, the network closed */

#endif
