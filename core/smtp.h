/*
 * smtp.h - sending mail: an SMTP submission client (RFC 5321, RFC 6409) and the Outbox.
 *
 * EHLO and its extensions, STARTTLS (required when the account says starttls: never a fall back
 * to plain text) or TLS from the start (465), AUTH PLAIN, LOGIN or XOAUTH2 (the token the
 * caller's), SIZE (a message too big is refused before it is sent), 8BITMIME and SMTPUTF8 when
 * the message needs them and the server offers them, DSN (NOTIFY=FAILURE,DELAY, RET=HDRS when
 * asked for), PIPELINING (MAIL, RCPT and DATA in one go), dot-stuffing with line ends made CRLF.
 * Like imap.h, a state machine stepped with timeout 0 from the MUI loop or with a timeout from a
 * network process.
 *
 * The Outbox: dn_outbox_add puts a composed message in the account's Outbox (built with its
 * Bcc); dn_smtp_queue_outbox sends every message there: envelope from From, recipients from To,
 * Cc and Bcc, the Bcc field taken out of what is sent. A message sent goes to Sent Items (read);
 * for an IMAP account it is appended to the server's Sent folder at the next sync (not for
 * Gmail, which keeps its own copy). A message the server refuses stays in the Outbox with the
 * reason (dn_smtp_result).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_SMTP_H
#define DN_SMTP_H

#include "store.h"
#include "auth.h"
#include "compose.h"

enum { SC_STARTTLS = 1, SC_AUTH_PLAIN = 2, SC_AUTH_LOGIN = 4, SC_AUTH_XOAUTH2 = 8, SC_SIZE = 16, SC_8BITMIME = 32,
       SC_SMTPUTF8 = 64, SC_DSN = 128, SC_PIPELINING = 256, SC_ENHANCED = 512 };

typedef struct DnSmtpOpts {
  const char *ehlo;           /* the name given in EHLO (NULL: "dispatch.localhost") */
  int dsn;                    /* ask for delivery status notifications of failures and delays */
  const char *ca_file;        /* extra certificates to trust (tests) */
  DnTime (*now)(void);        /* the clock: Outbox messages held (X-Dispatch-Send-After) until then; NULL: none held */
} DnSmtpOpts;

typedef struct DnSmtp DnSmtp;

int  dn_smtp_new(DnStore *st, u32 account, DnNet *net, const DnAuth *auth, const DnSmtpOpts *o, DnSmtp **out);
void dn_smtp_free(DnSmtp *sm);
/* one message: envelope sender, recipients (addresses), the bytes (copied) */
int  dn_smtp_queue(DnSmtp *sm, const char *from, const char *const *rcpt, int nrcpt, const char *raw, size_t n);
int  dn_smtp_queue_outbox(DnSmtp *sm);                     /* the account's Outbox: how many queued, or an error */
/* DN_EAGAIN while sending, DN_OK when every message has been tried (and the session ended), else
   the error that stopped it (dn_smtp_error; messages not tried stay queued and in the Outbox) */
int  dn_smtp_step(DnSmtp *sm, int timeout_ms);
const char *dn_smtp_error(const DnSmtp *sm);
u32  dn_smtp_caps(const DnSmtp *sm);
u32  dn_smtp_max_size(const DnSmtp *sm);                   /* SIZE's limit, 0 none given */
int  dn_smtp_count(const DnSmtp *sm);
/* message i: 1 sent, 0 not yet, -1 refused; the server's last words about it ("550 5.1.1 no such user") */
int  dn_smtp_result(const DnSmtp *sm, int i, const char **text);

/* ---- the pieces, for tests and other callers */
int  dn_smtp_envelope(const char *raw, size_t n, DnBuf *from, DnAddrList *rcpt);   /* From; To, Cc, Bcc (no repeats) */
int  dn_smtp_strip_bcc(const char *raw, size_t n, DnBuf *out);
int  dn_smtp_dotstuff(const char *raw, size_t n, DnBuf *out);  /* CRLF lines, leading dots doubled, ".\r\n" at the end */
/* Delay Delivery: a message whose X-Dispatch-Send-After (ISO 8601) is later than the clock waits in
   the Outbox; the field is taken out of what is sent, like Bcc. Its time (0 if none) */
DnTime dn_outbox_send_after(const char *raw, size_t n);
/* how many of the account's Outbox messages (0: every account's) became due in (from, to] */
int  dn_outbox_released(DnStore *st, u32 account, DnTime from, DnTime to);
/* a composed message into the account's Outbox; *id its id there */
int  dn_outbox_add(DnStore *st, u32 account, DnCompose *c, u32 *id);

#endif
