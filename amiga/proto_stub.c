/*
 * proto_stub.c - proto_ui.h until the proto branch's IMAP, POP3 and SMTP are merged: there is no
 * network, so Send/Receive says so and sending leaves the message in the Outbox (the interface
 * puts it there). Replace with the calls into core/imap.c, pop3.c, smtp.c.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include "proto_ui.h"

int ui_proto_available(void) { return 0; }
int ui_send_receive(DnStore *s, u32 account, UiPasswordFn pw, void *ctx, UiSyncResult *res)
{
  memset(res, 0, sizeof *res);
  dn_strlcpy(res->message, "Send/Receive is not available in this version: the protocols are not built in yet.", sizeof res->message);
  return DN_ENONET;
}
int ui_send_message(DnStore *s, DnAccount *a, const DnCompose *c, const char *raw, size_t n, UiPasswordFn pw, void *ctx, char *err, int cap)
{
  dn_strlcpy(err, "The message waits in the Outbox: sending is not built in yet.", (size_t)cap);
  return DN_ENONET;
}
int ui_test_account(DnStore *s, DnAccount *a, UiPasswordFn pw, void *ctx, char *report, int cap)
{
  dn_strlcpy(report, "The settings were saved. They can't be tried yet: the protocols are not built in yet.", (size_t)cap);
  return DN_ENONET;
}
