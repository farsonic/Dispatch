/*
 * proto_stub.c - amiga/proto_ui.h for the native tests of the interface's portable parts (they
 * never reach a network): every call says there is none.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include "../amiga/proto_ui.h"

void ui_proto_init(UiPasswordFn pw, void *ctx, DnTime (*now)(void)) { }
void ui_proto_set_pim(int (*sets)(DnStore *s, DnCalSet **cals, DnPeople **ppl)) { }
int ui_proto_available(void) { return 0; }
int ui_sync_start(DnStore *s, u32 account, int send_only) { return DN_ENONET; }
int ui_sync_step(DnStore *s, UiSyncResult *res) { memset(res, 0, sizeof *res); return DN_OK; }
int ui_sync_running(void) { return 0; }
int ui_server_search(DnStore *s, u32 folder, const char *words) { return DN_ENONET; }
void ui_sync_cancel(void) { }
const char *ui_sync_status(char *buf, int cap) { if (cap) buf[0] = 0; return buf; }
int ui_test_account(DnStore *s, DnAccount *a, char *report, int cap) { dn_strlcpy(report, "No network.", (size_t)cap); return DN_ENONET; }
void ui_forget_password(u32 account) { }
int ui_sync_jobs(UiJobInfo *out, int max) { return 0; }
void ui_proto_set_tz(int (*tzoff)(void)) { }
void ui_proto_exit(void) { }
int ui_sieve_apply(DnStore *s, int on, char *report, int cap) { report[0] = 0; return DN_ENONET; }
