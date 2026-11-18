/*
 * pop3.h - fetching mail with POP3 (RFC 1939, RFC 2449 CAPA, RFC 2595 STLS, RFC 5034 AUTH) into
 * an account's Inbox. A state machine like imap.h: timeout 0 from the MUI loop, or blocking.
 *
 * STLS (required when the account says starttls) or TLS from the start (995); APOP when the
 * account asks for it (pop3.auth=apop) and the server's greeting allows it, AUTH PLAIN/XOAUTH2,
 * else USER/PASS. UIDL tells messages apart; what has come down before is remembered in the
 * store drawer's pop<account>.uidl ("time uidl" lines, the time it first came), so a message
 * deleted here doesn't come again. Messages bigger than pop3.whole bytes (0: no limit) come as
 * their headers only (TOP n 0, MF_PARTIAL; their UIDL in DnMsg.srvid) and are brought down
 * whole when asked (DnPop3Opts.fetch_id). Account settings: pop3.leave (1: leave mail on the
 * server, the default), pop3.days (with leave: delete from the server after so many days; 0
 * never). The account's rules run on each new message.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_POP3_H
#define DN_POP3_H

#include "store.h"
#include "auth.h"

typedef struct DnPop3Opts {
  const char *ca_file;        /* extra certificates to trust (tests) */
  DnTime (*now)(void);        /* the clock (pop3.days, when mail came); NULL: 0 */
  u32 fetch_id;               /* an Inbox message that has only its headers: bring it down whole */
  int no_rules;               /* don't run the rules on new mail */
} DnPop3Opts;

typedef struct DnPop3 DnPop3;

int  dn_pop3_new(DnStore *st, u32 account, DnNet *net, const DnAuth *auth, const DnPop3Opts *o, DnPop3 **out);
void dn_pop3_free(DnPop3 *p);
/* DN_EAGAIN while working, DN_OK when done (QUIT said and the UIDL list written), else the error */
int  dn_pop3_step(DnPop3 *p, int timeout_ms);
const char *dn_pop3_error(const DnPop3 *p);
const char *dn_pop3_progress(const DnPop3 *p, u32 *done, u32 *total);
int  dn_pop3_new_mail(const DnPop3 *p);                    /* messages that came down */
int  dn_pop3_deleted(const DnPop3 *p);                     /* messages deleted from the server */
u32  dn_pop3_last_id(const DnPop3 *p);                     /* fetch_id's new id */

/* a multi-line answer's line with its dot-stuffing undone (".." at the start -> "."); 1 for the
   end (a lone "."), 0 for a line */
int  dn_pop3_unstuff(const char *line, size_t n, DnBuf *out);

#endif
