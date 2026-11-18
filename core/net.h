/*
 * net.h - the network as Dispatch's protocols (IMAP, SMTP, POP3) see it: a TCP connection, with
 * TLS from the start (ports 993, 995, 465) or switched on after STARTTLS, behind a small table of
 * functions so the same protocol code runs on every implementation:
 *
 *   host/net_posix.c   POSIX sockets and OpenSSL: the native tests and host tools (never Amiga)
 *   amiga/net_amiga.c  bsdsocket.library and AmiSSL (to be written: see CLAUDE.md "Network")
 *   core/net_mem.c     a scripted fake server, for protocol tests that need no network
 *
 * Every call can be used without blocking (timeout 0: DN_EAGAIN when not ready yet, so the MUI
 * loop can step a connection between its events) or blocking with a timeout (a separate network
 * process). The helpers below (core/net.c) give protocols buffered lines, literals of n bytes and
 * a send queue on top of any implementation. After STARTTLS whatever the server sent before the
 * handshake is thrown away (the STARTTLS command-injection attack, RFC 3207 4.2 / CVE-2011-0411).
 * This follows Seafarer's core/sys/vy_net.h (see Licenses.txt).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_NET_H
#define DN_NET_H

#include "dn.h"

typedef struct DnConn DnConn;

typedef struct DnConnOps {
  /* move the connection on (connecting, TLS handshake): DN_OK when it can carry data,
     DN_EAGAIN to call again, else an error (c->err says what) */
  int  (*poll)(DnConn *c);
  int  (*send)(DnConn *c, const void *p, size_t n);   /* bytes taken (0: would block) or an error */
  int  (*recv)(DnConn *c, void *p, size_t n);         /* bytes (> 0), DN_EAGAIN, DN_ECLOSED or an error */
  int  (*starttls)(DnConn *c);                        /* begin TLS now (then poll until DN_OK) */
  /* wait up to ms for the connection to be readable (or writable): > 0 ready, 0 timed out,
     DN_EBREAK (the user's break: Ctrl-C on the Amiga) or an error */
  int  (*wait)(DnConn *c, int want_write, int ms);
  void (*close)(DnConn *c);                           /* closes and frees c */
} DnConnOps;

struct DnConn {
  const DnConnOps *ops;
  int tls;                    /* TLS is on */
  char err[320];              /* what went wrong, in English, for the front end to show */
  char host[256];             /* as given (for TLS's name check and messages) */
  char *in; size_t in_n, in_off, in_cap;   /* received, not yet taken (core/net.c) */
  DnBuf out;                  /* queued, not yet sent (core/net.c) */
  void *impl;                 /* the implementation's own */
  long patience;              /* (round 4) from DnNet.patience: see there */
  long waited;                /* ms waited in slices since the server last sent or took something */
};

enum { DN_TLS_NONE, DN_TLS_IMPLICIT, DN_TLS_STARTTLS };
typedef struct DnNetOpts {
  int tls;                    /* DN_TLS_NONE or DN_TLS_IMPLICIT (STARTTLS is the protocol's: dn_conn_starttls) */
  int verify;                 /* check the server's certificate chain and name (1 unless the user said not to) */
  const char *ca_file;        /* certificates to trust besides the system's (tests), or NULL */
} DnNetOpts;

/* a way to make connections */
typedef struct DnNet {
  const char *name;
  /* start a connection: DN_OK with *out (connecting may go on: dn_conn_ready), or an error
     (DN_ENOHOST, DN_ENONET, DN_ENOTLS ...) */
  int (*open)(struct DnNet *net, const char *host, u16 port, const DnNetOpts *o, DnConn **out);
  void *ctx;
  /* (round 4) 0: a timeout given to dn_conn_* is the whole wait (DN_ETIMEDOUT when it runs out).
     Else the front end steps its protocols with short slices (the Amiga: 20 ms between looks at
     the interface): a slice running out is DN_EAGAIN, and only this many ms in slices with nothing
     from the server is DN_ETIMEDOUT. Found in FS-UAE: a CalDAV answer 30 ms late failed Send/Receive. */
  long patience;
} DnNet;

/* ---- for implementations: a DnConn's common part made and freed */
DnConn *dn_conn_new(const DnConnOps *ops, const char *host, size_t size);   /* size >= sizeof(DnConn): room for the implementation after it */
void dn_conn_free_common(DnConn *c);

/* ---- for protocols (core/net.c). timeout_ms: 0 = don't wait (DN_EAGAIN if not ready), < 0 = no limit */
int  dn_conn_open(DnNet *net, const char *host, u16 port, const DnNetOpts *o, DnConn **out);
int  dn_conn_ready(DnConn *c, int timeout_ms);              /* connected (and TLS done if asked) */
int  dn_conn_write(DnConn *c, const void *p, size_t n);     /* queue */
int  dn_conn_puts(DnConn *c, const char *s);
int  dn_conn_printf(DnConn *c, const char *fmt, ...);
int  dn_conn_flush(DnConn *c, int timeout_ms);              /* send what is queued */
/* the next line, without its CRLF (or LF), into line (cleared first); DN_ELIMIT past max bytes */
int  dn_conn_line(DnConn *c, DnBuf *line, size_t max, int timeout_ms);
int  dn_conn_read(DnConn *c, DnBuf *out, size_t n, int timeout_ms);   /* exactly n bytes, appended (IMAP literals) */
int  dn_conn_starttls(DnConn *c, int timeout_ms);           /* flush, TLS on, input before it dropped */
void dn_conn_close(DnConn *c);

/* ---- the scripted fake server (core/net_mem.c). A script is lines:
     "S: text"  the server sends text CRLF
     "C: text"  the client must send exactly text CRLF next ("C: *" takes any one line)
     "T:"       the client must start TLS here (dn_conn_starttls); the fake marks c->tls
     "X:"       the server closes the connection
   dn_memnet_done says whether the client did all the script asked, and if not, what differed */
int  dn_memnet_new(const char *script, DnNet **out);
int  dn_memnet_done(DnNet *net, char *why, size_t cap);     /* DN_OK, or DN_EPROTO with why */
void dn_memnet_free(DnNet *net);

#endif
