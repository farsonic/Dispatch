/*
 * mbox.h - messages in and out as files: .eml (one message, RFC 5322) and .mbox (RFC 4155: each
 * message after a "From " line). Reading takes mboxo and mboxrd alike (">From " lines lose one
 * '>'), CRLF or LF, and goes through the file a line at a time, so a mailbox of any size needs
 * memory for one message only. Writing is mboxrd (lines matching ">*From " get a '>' more).
 * Content-Length headers are not trusted (MailCraft doesn't either).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_MBOX_H
#define DN_MBOX_H

#include "store.h"

/* called for each message read: its bytes (unquoted) and the time on its From line (0 if none);
   return DN_OK to go on, anything else stops the reading with that */
typedef int (*DnMboxEach)(void *ctx, const char *raw, size_t n, DnTime from_time);

int dn_mbox_read_file(const char *path, DnMboxEach each, void *ctx);
int dn_mbox_read_mem(const char *data, size_t n, DnMboxEach each, void *ctx);
/* one message onto an mbox (From line from from_addr and when, quoted, a blank line after) */
int dn_mbox_write(DnBuf *out, const char *raw, size_t n, const char *from_addr, DnTime when);

/* into a folder of the store, marked read (as imported mail is); *count: how many came in */
int dn_mbox_import(DnStore *s, DnFolder *f, const char *path, int *count);
int dn_mbox_export(DnStore *s, DnFolder *f, const char *path, int *count);
int dn_eml_import(DnStore *s, DnFolder *f, const char *path, u32 *id);
int dn_eml_export(DnStore *s, DnFolder *f, u32 id, const char *path);
/* does this look like an mbox (it starts with "From ") or one message? (for File > Import) */
int dn_mbox_sniff(const char *data, size_t n);

#endif
