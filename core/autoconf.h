/*
 * autoconf.h - setting an account up from its address: the servers of common providers from a
 * built-in table (Gmail, Outlook.com/Hotmail, Yahoo, iCloud, GMX, Fastmail, AOL, mail.com,
 * Zoho; after MailCraft's crates/model/src/provider.rs), Thunderbird's autoconfig document
 * ("clientConfig" 1.1, the format of Mozilla's ISP database) read from a file the user gives,
 * and, only when the user asks, the same document fetched over HTTPS from autoconfig.<domain>
 * or <domain>/.well-known/ (nothing but the domain is sent). No DNS lookups of other kinds.
 *
 * A server that would be plain text is never taken; TLS from the start is preferred to
 * STARTTLS. The document is hostile: read by a small XML reader that takes no DTD and expands
 * only the five standard entities, with depth, field length and server count bounded.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_AUTOCONF_H
#define DN_AUTOCONF_H

#include "store.h"
#include "net.h"

typedef struct DnSrvConf {
  char host[256];             /* "" none */
  u16 port;
  int tls;                    /* DN_TLS_IMPLICIT or DN_TLS_STARTTLS */
  char user[256];             /* the user name, placeholders filled in ("" the address) */
} DnSrvConf;

typedef struct DnAutoconf {
  char provider[64];          /* "Gmail", or the document's displayName */
  DnSrvConf imap, pop3, smtp;
  int oauth;                  /* the provider prefers OAuth 2.0; else an app password is needed */
  int app_password;           /* it takes only an app password (or OAuth) */
} DnAutoconf;

int  dn_autoconf_builtin(const char *address, DnAutoconf *out);   /* DN_OK or DN_ENOTFOUND */
/* a clientConfig document for address: DN_OK if it names an incoming server */
int  dn_autoconf_xml(const char *xml, size_t n, const char *address, DnAutoconf *out);

/* looking it up on the network (when the user asks): stepped */
typedef struct DnAutoLookup DnAutoLookup;
int  dn_autoconf_lookup(DnNet *net, const char *address, const DnNetOpts *o, DnAutoLookup **out);
int  dn_autoconf_lookup_step(DnAutoLookup *l, int timeout_ms, DnAutoconf *out);   /* DN_EAGAIN, DN_OK, DN_ENOTFOUND, error */
void dn_autoconf_lookup_free(DnAutoLookup *l);

/* a new account from what was found: IMAP (or POP3 if pop3 and the provider has it), with the
   standard folders; the kv keys of CLAUDE.md's table. No password is kept */
int  dn_account_setup(DnStore *st, const char *name, const char *address, const char *fullname,
                      const DnAutoconf *c, int pop3, DnAccount **out);

#endif
