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

typedef struct UiSyncResult { int received, sent, refused, errors; char message[200]; } UiSyncResult;
/* asks for a password: what is "incoming mail" or "outgoing mail" (English); 0 if cancelled */
typedef int (*UiPasswordFn)(void *ctx, const DnAccount *a, const char *what, char *out, int cap);

void ui_proto_init(UiPasswordFn pw, void *ctx, DnTime (*now)(void));
int  ui_proto_available(void);              /* a TCP/IP stack is running */
/* account 0: every account with servers; send_only: the Outbox only. DN_OK when started */
int  ui_sync_start(DnStore *s, u32 account, int send_only);
/* DN_EAGAIN while it runs; DN_OK when done (res says what came of it) */
int  ui_sync_step(DnStore *s, UiSyncResult *res);
int  ui_sync_running(void);
void ui_sync_cancel(void);
const char *ui_sync_status(char *buf, int cap);   /* "Work: Inbox 12 of 40" (English) */
/* the account's servers tried (logging in), a line per server into report; blocking, with cs_progress */
int  ui_test_account(DnStore *s, DnAccount *a, char *report, int cap);
void ui_forget_password(u32 account);
void ui_proto_exit(void);                   /* sessions ended, passwords wiped, the network closed */

#endif
