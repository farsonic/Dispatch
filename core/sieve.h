/*
 * sieve.h - Automatic Replies on the server: a Sieve script (RFC 5228) with vacation (RFC 5230),
 * between two times with the date extension (RFC 5260), put on the account's server with
 * ManageSieve (RFC 5804: port 4190, STARTTLS always - no plain connection, never a downgrade -,
 * AUTHENTICATE PLAIN, PUTSCRIPT, SETACTIVE). So the replies go while Dispatch isn't running.
 *
 * Dispatch's script is "dispatch-vacation". A server runs one script at a time: when another one
 * (the user's own filters) is active, Dispatch doesn't replace it and says so. Turning the replies
 * off makes no script active (if ours was) and deletes ours.
 *
 * The account's sieve.host (else its IMAP server), sieve.port (4190), sieve.on (1: Automatic
 * Replies are put there too). The password is the IMAP one, given by the caller per session.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_SIEVE_H
#define DN_SIEVE_H

#include "net.h"
#include "auth.h"
#include "store.h"

#define DN_SIEVE_NAME "dispatch-vacation"

/* the script: text (UTF-8) to each sender once every days days; only between start and end
   (DnTime, 0 0 for always); addrs the owner's addresses (:addresses); subject NULL for the
   server's own ("Auto: ...") */
int  dn_sieve_vacation(const char *text, DnTime start, DnTime end, const char *const *addrs, int naddrs,
                       const char *subject, int days, DnBuf *out);
/* a string as Sieve writes it ("..." with \" and \\) */
void dn_sieve_quote(DnBuf *out, const char *s);

typedef struct DnSieve DnSieve;
/* a session that puts script up and makes it active (script NULL: ours made inactive and deleted) */
int  dn_sieve_new(DnStore *s, u32 account, DnNet *net, const DnAuth *auth, const char *ca_file, const char *script, DnSieve **out);
int  dn_sieve_step(DnSieve *v, int timeout_ms);       /* DN_EAGAIN, DN_OK, or an error (dn_sieve_error) */
const char *dn_sieve_error(const DnSieve *v);
int  dn_sieve_has(const DnSieve *v, const char *ext);  /* after a step: the server's SIEVE extensions name ext */
void dn_sieve_free(DnSieve *v);

#endif
