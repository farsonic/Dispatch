/*
 * auth.h - what IMAP, SMTP and POP3 share: an account's server settings read from its kv
 * (imap.host, smtp.port, pop3.tls ...), the credentials the caller supplies for one session
 * (never stored: the front end asks each session or keeps them in memory), and the SASL pieces
 * (PLAIN, LOGIN, XOAUTH2) and POP3's APOP digest (MD5).
 *
 * Security: a password or token is only ever sent over TLS (TLS from the start or after
 * STARTTLS/STLS); a server that should offer STARTTLS and doesn't is an error, never a silent
 * fall back to plain text. tls "none" in an account is refused (DN_ETLS) for that reason.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_AUTH_H
#define DN_AUTH_H

#include "net.h"
#include "model.h"

enum { DN_AUTH_AUTO, DN_AUTH_PLAIN, DN_AUTH_LOGIN, DN_AUTH_XOAUTH2, DN_AUTH_APOP, DN_AUTH_USER };
/* names as kv keys have them: "auto", "plain", "login", "xoauth2", "apop", "user" (IMAP's LOGIN
   command, POP3's USER/PASS) */
int  dn_auth_mech_id(const char *name);
const char *dn_auth_mech_name(int mech);

/* one session's credentials; pointers the caller keeps alive while the session runs */
typedef struct DnAuth {
  const char *user;           /* NULL: the account's <proto>.user, else its address */
  const char *pass;           /* the password (or an app password) */
  const char *token;          /* an OAuth 2.0 access token for XOAUTH2, got by the caller */
  int mech;                   /* DN_AUTH_; AUTO picks: XOAUTH2 with a token, else PLAIN, LOGIN, ... */
} DnAuth;

/* where a protocol connects */
typedef struct DnServer {
  char host[256];
  u16 port;
  int tls;                    /* DN_TLS_IMPLICIT or DN_TLS_STARTTLS */
  int verify;                 /* check the certificate (account tls.verify, 1 by default) */
  const char *ca_file;        /* extra certificates to trust (tests), or NULL */
  char user[256];
  int mech;                   /* DN_AUTH_ from <proto>.auth */
} DnServer;

/* proto "imap", "smtp" or "pop3": the account's settings. Ports default to 993/465/995 with TLS,
   143/587/110 with STARTTLS; DN_ENOTFOUND without a host, DN_ETLS for tls=none */
int  dn_server_of(const DnAccount *a, const char *proto, DnServer *out);
/* open a connection to it (TLS from the start if implicit); DN_OK with *c */
int  dn_server_connect(DnNet *net, const DnServer *sv, DnConn **c);
const char *dn_auth_user(const DnAuth *au, const DnServer *sv, const DnAccount *a);

/* ---- SASL (RFC 4616 PLAIN, the LOGIN mechanism, Google's/Microsoft's XOAUTH2), base64 */
int  dn_sasl_plain(const char *user, const char *pass, DnBuf *b64);
int  dn_sasl_xoauth2(const char *user, const char *token, DnBuf *b64);
int  dn_b64_of(const char *s, DnBuf *b64);

/* ---- MD5 (RFC 1321) and APOP (RFC 1939): hex of MD5(timestamp + password) */
void dn_md5(const void *data, size_t n, u8 out[16]);
void dn_apop_digest(const char *timestamp, size_t tn, const char *pass, char hex[33]);

#endif
