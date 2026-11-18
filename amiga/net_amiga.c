/*
 * net_amiga.c - core/net.h on the Amiga: bsdsocket.library (AmiTCP API v4: Roadshow, AmiTCP,
 * Miami, Genesis, AROS's stack) with TLS from AmiSSL (amiga/tls_amissl.c). After Seafarer's
 * core/sys/amiga/net_amiga.c (GPL-2.0, see Licenses.txt).
 *
 * SocketBase belongs to the process that opened it: the process that runs the protocols calls
 * dn_amiga_net() (which opens the library the first time) and dn_amiga_net_exit() at the end.
 * Sockets are non-blocking (FIONBIO); connect() is started and then polled; DnConnOps.wait is
 * WaitSelect() with the break signal, so Ctrl-C (or the front end's Abort, which signals it)
 * stops a wait with DN_EBREAK. Names are looked up with gethostbyname(), which blocks while the
 * stack asks DNS (bsdsocket.library has no other way); IPv4 only.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <sys/socket.h>
#include <sys/filio.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <proto/bsdsocket.h>
#include "net_amiga.h"
#include "tls_amissl.h"
#include "lang.h"

struct Library *SocketBase = NULL;
static int net_opened;

typedef struct {
  DnConn c;
  LONG fd;
  int connecting;             /* connect() still going on */
  int want_tls;               /* TLS to start once connected */
  int handshaking;
  int verify;
  DnTls *tls;
} AConn;

static int map_errno(LONG e)
{
  switch (e) {
  case 35: case 36: case 37: return DN_EAGAIN;     /* EWOULDBLOCK, EINPROGRESS, EALREADY */
  case 61: return DN_ECONNREFUSED;
  case 60: return DN_ETIMEDOUT;
  case 65: case 51: return DN_ENOHOST;             /* EHOSTUNREACH, ENETUNREACH */
  case 54: case 32: case 57: return DN_ECONNRESET; /* ECONNRESET, EPIPE, ENOTCONN */
  case 55: case 12: return DN_ENOMEM;
  case 4: return DN_EBREAK;                        /* EINTR: the break signal */
  }
  return DN_EIO;
}

static int parse_ip4(const char *s, u8 *a)
{
  int i;
  for (i = 0; i < 4; i++) {
    int v = 0, d = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); d++; if (v > 255) return 0; }
    if (!d) return 0;
    a[i] = (u8)v;
    if (i < 3 && *s++ != '.') return 0;
  }
  return *s == 0;
}

static int tls_start(AConn *p)
{
  int r = dn_tls_lib_open();
  if (r) { snprintf(p->c.err, sizeof p->c.err, tr("A secure connection to %s needs AmiSSL 5 (amisslmaster.library), which is not installed"), p->c.host); return r; }
  if (!(p->tls = dn_tls_new((long)p->fd, p->c.host, p->verify))) return DN_ENOMEM;
  p->handshaking = 1;
  return DN_OK;
}

/* poll one descriptor without waiting: 1 ready, 0 not yet, < 0 error */
static int ready(LONG fd, int w)
{
  fd_set fs;
  struct timeval tv;
  LONG r;
  FD_ZERO(&fs);
  FD_SET(fd, &fs);
  tv.tv_sec = 0;
  tv.tv_usec = 0;
  r = WaitSelect(fd + 1, w ? NULL : &fs, w ? &fs : NULL, NULL, (void *)&tv, NULL);
  if (r < 0) return map_errno(Errno());
  return r > 0;
}

static int a_poll(DnConn *c)
{
  AConn *p = (AConn *)c;
  int r;
  if (p->connecting) {
    LONG err = 0, el = sizeof err;
    if ((r = ready(p->fd, 1)) < 0) return r;
    if (!r) return DN_EAGAIN;
    getsockopt(p->fd, SOL_SOCKET, SO_ERROR, &err, &el);
    if (err) {
      r = map_errno(err);
      if (r == DN_EAGAIN) r = DN_EIO;
      snprintf(c->err, sizeof c->err, tr("Could not connect to %s (%s)"), c->host, tr(dn_strerror(r)));
      return r;
    }
    p->connecting = 0;
    if (p->want_tls) { p->want_tls = 0; if ((r = tls_start(p))) return r; }
  }
  if (p->handshaking) {
    r = dn_tls_handshake(p->tls, c->err, sizeof c->err);
    if (r == DN_EAGAIN) return r;
    if (r) return r;
    p->handshaking = 0;
    c->tls = 1;
  }
  return DN_OK;
}

static int a_send(DnConn *c, const void *buf, size_t n)
{
  AConn *p = (AConn *)c;
  int r = a_poll(c);
  LONG k;
  if (r == DN_EAGAIN) return 0;
  if (r) return r;
  if (n > 32768) n = 32768;
  if (p->tls) return dn_tls_send(p->tls, buf, n);
  k = send(p->fd, (APTR)buf, (LONG)n, 0);
  if (k >= 0) return (int)k;
  r = map_errno(Errno());
  return r == DN_EAGAIN || r == DN_EBREAK ? 0 : r;
}

static int a_recv(DnConn *c, void *buf, size_t n)
{
  AConn *p = (AConn *)c;
  int r = a_poll(c);
  LONG k;
  if (r) return r;
  if (n > 32768) n = 32768;
  if (p->tls) return dn_tls_recv(p->tls, buf, n);
  k = recv(p->fd, buf, (LONG)n, 0);
  if (k > 0) return (int)k;
  if (k == 0) return DN_ECLOSED;
  r = map_errno(Errno());
  return r == DN_EBREAK ? DN_EAGAIN : r;
}

static int a_starttls(DnConn *c)
{
  AConn *p = (AConn *)c;
  if (p->tls) return DN_OK;     /* asked again while the handshake goes on */
  return tls_start(p);
}

static int a_wait(DnConn *c, int want_write, int ms)
{
  AConn *p = (AConn *)c;
  fd_set rf, wf;
  struct timeval tv;
  ULONG sigs = SIGBREAKF_CTRL_C;
  LONG r;
  if (p->tls && !want_write && dn_tls_pending(p->tls) > 0) return 1;
  FD_ZERO(&rf);
  FD_ZERO(&wf);
  if (p->handshaking) { FD_SET(p->fd, &rf); FD_SET(p->fd, &wf); }
  else if (p->connecting || want_write) FD_SET(p->fd, &wf);
  else FD_SET(p->fd, &rf);
  tv.tv_sec = ms / 1000;
  tv.tv_usec = (ms % 1000) * 1000;
  r = WaitSelect(p->fd + 1, &rf, &wf, NULL, (void *)&tv, &sigs);
  if (r < 0) return map_errno(Errno());
  if (sigs & SIGBREAKF_CTRL_C) return DN_EBREAK;
  return (int)r;
}

static void a_close(DnConn *c)
{
  AConn *p = (AConn *)c;
  if (p->tls) dn_tls_free(p->tls);
  if (p->fd >= 0) CloseSocket(p->fd);
  dn_conn_free_common(c);
}

static const DnConnOps amiga_ops = { a_poll, a_send, a_recv, a_starttls, a_wait, a_close };

static int a_open(DnNet *net, const char *host, u16 port, const DnNetOpts *o, DnConn **out)
{
  struct sockaddr_in sa;
  u8 ip[4];
  LONG fd, one = 1, r;
  AConn *p;
  *out = NULL;
  if (!SocketBase) return DN_ENONET;
  if (!parse_ip4(host, ip)) {
    struct hostent *he = gethostbyname((STRPTR)host);
    if (!he || he->h_addrtype != AF_INET || !he->h_addr_list[0]) return DN_ENOHOST;
    memcpy(ip, he->h_addr_list[0], 4);
  }
  memset(&sa, 0, sizeof sa);
  sa.sin_len = sizeof sa;
  sa.sin_family = AF_INET;
  sa.sin_port = port;                  /* the 68k is big-endian: network order already */
  memcpy(&sa.sin_addr, ip, 4);
  if ((fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) return map_errno(Errno());
  IoctlSocket(fd, FIONBIO, (char *)&one);
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  r = connect(fd, (struct sockaddr *)&sa, sizeof sa);
  if (r < 0) {
    int e = map_errno(Errno());
    if (e != DN_EAGAIN) { CloseSocket(fd); return e; }
  }
  if (!(p = (AConn *)dn_conn_new(&amiga_ops, host, sizeof *p))) { CloseSocket(fd); return DN_ENOMEM; }
  p->fd = fd;
  p->connecting = r < 0;
  p->verify = o->verify;
  p->want_tls = o->tls == DN_TLS_IMPLICIT;
  if (!p->connecting && p->want_tls) {
    int e;
    p->want_tls = 0;
    if ((e = tls_start(p))) { a_close(&p->c); return e; }
  }
  *out = &p->c;
  return DN_OK;
}

static DnNet amiga_net = { "bsdsocket.library", a_open, 0, 60000 };   /* steps of 20 ms; 60 s of quiet is a timeout */

DnNet *dn_amiga_net(void)
{
  if (!SocketBase) {
    if (!(SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 4))) return &amiga_net;   /* its opens say DN_ENONET */
    net_opened = 1;
  }
  return &amiga_net;
}

int dn_amiga_net_ready(void) { return SocketBase != NULL; }

void dn_amiga_net_exit(void)
{
  dn_tls_lib_close();
  if (net_opened && SocketBase) { CloseLibrary(SocketBase); SocketBase = NULL; net_opened = 0; }
}
