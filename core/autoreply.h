/*
 * autoreply.h - Automatic Replies ("out of office") kept on this computer: while they are on, each
 * sender whose mail comes into an Inbox during Send/Receive gets one answer (once per sender while
 * they are on; turning them on afresh starts again), put in the account's Outbox and sent with the
 * next messages. MailCraft has them only on a Microsoft server (Graph's automaticRepliesSetting);
 * IMAP has no standard place for them, so Dispatch's work only while it runs and fetches mail; where
 * the server has ManageSieve, core/sieve.c (round 4) puts them there too as a vacation script.
 *
 * RFC 3834's rules: no answer to mail that is itself automatic (Auto-Submitted other than "no",
 * Precedence bulk/list/junk, List-Id/List-Unsubscribe, X-Auto-Response-Suppress OOF or All, an
 * empty Return-Path, a mailer-daemon, postmaster, no-reply or list sender), to mail that isn't
 * addressed to one of the owner's addresses in To or Cc, to the owner's own mail, to blocked
 * senders; the answer carries Auto-Submitted: auto-replied and In-Reply-To/References.
 *
 * Settings (the store's kv): autoreply.on (1), autoreply.text (UTF-8), autoreply.start and
 * autoreply.end (ISO 8601 times, optional: only between them), autoreply.sent (the senders
 * answered, one address a line, at most DN_AUTOREPLY_MAX).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_AUTOREPLY_H
#define DN_AUTOREPLY_H

#include "store.h"

#define DN_AUTOREPLY_MAX 500

/* they are on and now is inside their times */
int  dn_autoreply_active(const DnStore *s, DnTime now);
/* turned on (with text, times 0 for none) or off; on afresh forgets who was answered */
int  dn_autoreply_set(DnStore *s, int on, const char *text, DnTime start, DnTime end);
/* the message may be answered: 1 and its sender's address in sender (cap bytes), else 0 */
int  dn_autoreply_wants(const DnStore *s, const char *raw, size_t n, char *sender, size_t cap);
/* the messages of Inbox f with ids above after answered (each new sender once): the answers built
   and put in the Outbox of f's account. How many in *queued */
int  dn_autoreply_run(DnStore *s, DnFolder *f, u32 after, DnTime now, int tzoff, int *queued);

#endif
