/*
 * net_posix.c - core/net.h on POSIX sockets and OpenSSL, for the native tests and host tools.
 * Never built for the Amiga (amiga/net_amiga.c is the Amiga's: bsdsocket.library and AmiSSL).
 * Sockets are non-blocking; TLS is OpenSSL's on the same descriptor, at least TLS 1.2,
 * certificates checked against the system's store (and o->ca_file) and the host name.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#define _POSIX_C_SOURCE 200112L
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/x509v3.h>
#include "../core/net.h"
#include "net_posix.h"

typedef struct {
  DnConn c;
  int fd;
  int connecting;             /* the TCP connect is still going on */
  int want_tls;               /* TLS is to be started once connected */
  int handshaking;
  int verify;
  SSL_CTX *ctx;
  SSL *ssl;
} PConn;

static int map_errno(int e)
{
  switch (e) {
  case EAGAIN: case EINPROGRESS: return DN_EAGAIN;
#if EWOULDBLOCK != EAGAIN
  case EWOULDBLOCK: return DN_EAGAIN;
#endif
  case ECONNREFUSED: return DN_ECONNREFUSED;
  case ETIMEDOUT: return DN_ETIMEDOUT;
  case ECONNRESET: case EPIPE: return DN_ECONNRESET;
  case ENETUNREACH: case EHOSTUNREACH: return DN_ENOHOST;
  }
  return DN_EIO;
}

static int tls_begin(PConn *p)
{
  if (!p->ctx) {
    if (!(p->ctx = SSL_CTX_new(TLS_client_method()))) return DN_ENOMEM;
    SSL_CTX_set_min_proto_version(p->ctx, TLS1_2_VERSION);
    SSL_CTX_set_mode(p->ctx, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    if (p->verify) {
      SSL_CTX_set_verify(p->ctx, SSL_VERIFY_PEER, NULL);
      SSL_CTX_set_default_verify_paths(p->ctx);
    } else SSL_CTX_set_verify(p->ctx, SSL_VERIFY_NONE, NULL);
  }
  if (!(p->ssl = SSL_new(p->ctx))) return DN_ENOMEM;
  SSL_set_fd(p->ssl, p->fd);
  SSL_set_tlsext_host_name(p->ssl, p->c.host);
  if (p->verify) SSL_set1_host(p->ssl, p->c.host);
  SSL_set_connect_state(p->ssl);
  p->handshaking = 1;
  return DN_OK;
}

static int p_poll(DnConn *c)
{
  PConn *p = (PConn *)c;
  if (p->connecting) {
    int err = 0;
    socklen_t len = sizeof err;
    struct pollfd pf;
    pf.fd = p->fd;
    pf.events = POLLOUT;
    pf.revents = 0;
    if (poll(&pf, 1, 0) <= 0) return DN_EAGAIN;
    if (getsockopt(p->fd, SOL_SOCKET, SO_ERROR, &err, &len) || err) {
      snprintf(c->err, sizeof c->err, "Could not connect to %s: %s", c->host, strerror(err ? err : errno));
      return map_errno(err ? err : errno) == DN_EAGAIN ? DN_EIO : map_errno(err ? err : errno);
    }
    p->connecting = 0;
    if (p->want_tls) { int r = tls_begin(p); p->want_tls = 0; if (r) return r; }
  }
  if (p->handshaking) {
    int r = SSL_do_handshake(p->ssl), e;
    if (r == 1) { p->handshaking = 0; c->tls = 1; return DN_OK; }
    e = SSL_get_error(p->ssl, r);
    if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) return DN_EAGAIN;
    {
      long v = SSL_get_verify_result(p->ssl);
      if (v != X509_V_OK) snprintf(c->err, sizeof c->err, "The certificate of %s was not accepted: %s", c->host, X509_verify_cert_error_string(v));
      else {
        char e2[100];
        ERR_error_string_n(ERR_get_error(), e2, sizeof e2);
        snprintf(c->err, sizeof c->err, "The secure connection to %s failed: %s", c->host, e2);
      }
    }
    return DN_ETLS;
  }
  return DN_OK;
}

static int p_send(DnConn *c, const void *buf, size_t n)
{
  PConn *p = (PConn *)c;
  int r = p_poll(c);
  if (r == DN_EAGAIN) return 0;
  if (r) return r;
  if (p->ssl) {
    int k = SSL_write(p->ssl, buf, (int)(n > 65536 ? 65536 : n)), e;
    if (k > 0) return k;
    e = SSL_get_error(p->ssl, k);
    if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) return 0;
    return DN_ECONNRESET;
  } else {
    ssize_t k = send(p->fd, buf, n, MSG_NOSIGNAL);
    if (k >= 0) return (int)k;
    r = map_errno(errno);
    return r == DN_EAGAIN ? 0 : r;
  }
}

static int p_recv(DnConn *c, void *buf, size_t n)
{
  PConn *p = (PConn *)c;
  int r = p_poll(c);
  if (r) return r;
  if (p->ssl) {
    int k = SSL_read(p->ssl, buf, (int)(n > 65536 ? 65536 : n)), e;
    if (k > 0) return k;
    e = SSL_get_error(p->ssl, k);
    if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) return DN_EAGAIN;
    if (e == SSL_ERROR_ZERO_RETURN) return DN_ECLOSED;
    if (e == SSL_ERROR_SYSCALL && !ERR_peek_error()) return DN_ECLOSED;   /* closed without close_notify */
    return DN_ECONNRESET;
  } else {
    ssize_t k = recv(p->fd, buf, n, 0);
    if (k > 0) return (int)k;
    if (k == 0) return DN_ECLOSED;
    return map_errno(errno);
  }
}

static int p_starttls(DnConn *c)
{
  PConn *p = (PConn *)c;
  if (p->ssl) return DN_OK;
  return tls_begin(p);
}

static int p_wait(DnConn *c, int want_write, int ms)
{
  PConn *p = (PConn *)c;
  struct pollfd pf;
  int r;
  if (p->ssl && !want_write && SSL_pending(p->ssl) > 0) return 1;
  pf.fd = p->fd;
  pf.events = (short)(p->connecting || want_write ? POLLOUT : POLLIN);
  /* a handshake may want either */
  if (p->handshaking) pf.events = POLLIN | POLLOUT;
  pf.revents = 0;
  r = poll(&pf, 1, ms);
  if (r < 0) return errno == EINTR ? DN_EBREAK : DN_EIO;
  return r;
}

static void p_close(DnConn *c)
{
  PConn *p = (PConn *)c;
  if (p->ssl) { SSL_shutdown(p->ssl); SSL_free(p->ssl); }
  if (p->ctx) SSL_CTX_free(p->ctx);
  if (p->fd >= 0) close(p->fd);
  dn_conn_free_common(c);
}

static const DnConnOps posix_ops = { p_poll, p_send, p_recv, p_starttls, p_wait, p_close };

typedef struct { char ca[512]; } PosixCtx;

static int p_open(DnNet *net, const char *host, u16 port, const DnNetOpts *o, DnConn **out)
{
  struct addrinfo hints, *res = NULL, *ai;
  char ps[8];
  PConn *p;
  int fd = -1, r;
  (void)net;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  sprintf(ps, "%u", (unsigned)port);
  if (getaddrinfo(host, ps, &hints, &res) || !res) return DN_ENOHOST;
  r = DN_ECONNREFUSED;
  for (ai = res; ai; ai = ai->ai_next) {
    fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0) continue;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0 || errno == EINPROGRESS) { r = DN_OK; break; }
    r = map_errno(errno);
    close(fd);
    fd = -1;
  }
  freeaddrinfo(res);
  if (r) return r;
  {
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  }
  if (!(p = (PConn *)dn_conn_new(&posix_ops, host, sizeof *p))) { close(fd); return DN_ENOMEM; }
  p->fd = fd;
  p->connecting = 1;
  p->want_tls = o->tls == DN_TLS_IMPLICIT;
  p->verify = o->verify;
  if (o->ca_file && o->verify) {
    if (!(p->ctx = SSL_CTX_new(TLS_client_method()))) { p_close(&p->c); return DN_ENOMEM; }
    SSL_CTX_set_min_proto_version(p->ctx, TLS1_2_VERSION);
    SSL_CTX_set_mode(p->ctx, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    SSL_CTX_set_verify(p->ctx, SSL_VERIFY_PEER, NULL);
    SSL_CTX_set_default_verify_paths(p->ctx);
    SSL_CTX_load_verify_locations(p->ctx, o->ca_file, NULL);
  }
  *out = &p->c;
  return DN_OK;
}

static DnNet posix_net = { "POSIX sockets and OpenSSL", p_open, NULL, 0 };
DnNet *dn_posix_net(void) { return &posix_net; }
