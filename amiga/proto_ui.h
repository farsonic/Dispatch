/*
 * proto_ui.h - what the interface asks of the protocols (IMAP, POP3, SMTP: the proto branch's
 * core/imap.c, pop3.c, smtp.c): Send/Receive, sending one message, trying an account's settings.
 * Until those are merged, proto_stub.c says there is no network (DN_ENONET): mail written then waits
 * in the Outbox, as it does while Work Offline is on. Passwords are given for this call only and
 * never written anywhere (CLAUDE.md); the interface keeps them in memory for the session if asked.
 * Progress goes through cs_progress (cs_util.h), so the jobs window shows it with Abort.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_PROTO_UI_H
#define DISPATCH_PROTO_UI_H

#include "../core/store.h"
#include "../core/compose.h"

/* the outcome of a Send/Receive, for the status bar */
typedef struct UiSyncResult { int received, sent, errors; char message[160]; } UiSyncResult;

/* asks for a password (prompt in English, the account's name filled in); 0 if the user cancelled */
typedef int (*UiPasswordFn)(void *ctx, const DnAccount *a, const char *what, char *out, int cap);

/* every account's folders brought up to date and the Outbox sent (account 0: all) */
int  ui_send_receive(DnStore *s, u32 account, UiPasswordFn pw, void *ctx, UiSyncResult *res);
/* one message sent through the account's SMTP server: raw as dn_compose_build(c, 0) made it */
int  ui_send_message(DnStore *s, DnAccount *a, const DnCompose *c, const char *raw, size_t n, UiPasswordFn pw, void *ctx, char *err, int cap);
/* the servers tried with these settings (Test Account Settings): a line per step into report */
int  ui_test_account(DnStore *s, DnAccount *a, UiPasswordFn pw, void *ctx, char *report, int cap);
int  ui_proto_available(void);   /* 0 while proto_stub.c stands in */

#endif
