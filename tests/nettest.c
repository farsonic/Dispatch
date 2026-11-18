/*
 * nettest.c - host/net_posix.c through core/net.h against a server in a child process: plain
 * TCP, STARTTLS (with text injected before the handshake, which must be dropped), TLS from the
 * start, certificates checked (a wrong name, an untrusted one), refused connections and the
 * non-blocking calls. The key and certificate are made at test time in $TMP by the openssl
 * command; none is kept in the repository.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#define _POSIX_C_SOURCE 200112L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <openssl/ssl.h>
#include "../core/dn.h"
#include "../core/net.h"
#include "../host/net_posix.h"

static int run, failed;
#define CHECK(c) do { run++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char certf[600], keyf[600];

static int listener(u16 *port)
{
  struct sockaddr_in a;
  socklen_t len = sizeof a;
  int fd = socket(AF_INET, SOCK_STREAM, 0), one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 8)) return -1;
  getsockname(fd, (struct sockaddr *)&a, &len);
  *port = ntohs(a.sin_port);
  return fd;
}

/* ---- the server (child) */
typedef struct { int fd; SSL *ssl; } SConn;
static int s_write(SConn *s, const char *t) { return s->ssl ? SSL_write(s->ssl, t, (int)strlen(t)) : (int)write(s->fd, t, strlen(t)); }
static int s_line(SConn *s, char *buf, int cap)
{
  int n = 0;
  while (n < cap - 1) {
    char ch;
    int k = s->ssl ? SSL_read(s->ssl, &ch, 1) : (int)read(s->fd, &ch, 1);
    if (k <= 0) return -1;
    if (ch == '\n') break;
    if (ch != '\r') buf[n++] = ch;
  }
  buf[n] = 0;
  return n;
}
static void serve(int fd, SSL_CTX *ctx, int implicit)
{
  SConn s;
  char line[512];
  s.fd = fd;
  s.ssl = NULL;
  if (implicit) {
    s.ssl = SSL_new(ctx);
    SSL_set_fd(s.ssl, fd);
    if (SSL_accept(s.ssl) <= 0) { SSL_free(s.ssl); close(fd); return; }
  }
  s_write(&s, "220 hello\r\n");
  while (s_line(&s, line, sizeof line) >= 0) {
    if (!strcmp(line, "STARTTLS") && !s.ssl) {
      /* the go-ahead and, in the same packet, a line an attacker slipped in */
      s_write(&s, "220 go\r\n250 injected\r\n");
      s.ssl = SSL_new(ctx);
      SSL_set_fd(s.ssl, fd);
      if (SSL_accept(s.ssl) <= 0) break;
    } else if (!strncmp(line, "ECHO ", 5)) {
      char out[600];
      snprintf(out, sizeof out, "250 %s\r\n", line + 5);
      s_write(&s, out);
    } else if (!strncmp(line, "BIG ", 4)) {
      int n = atoi(line + 4), i;
      char hdr[40], *data = malloc((size_t)n);
      for (i = 0; i < n; i++) data[i] = (char)('a' + i % 26);
      snprintf(hdr, sizeof hdr, "* {%d}\r\n", n);
      s_write(&s, hdr);
      for (i = 0; i < n; ) { int k = s.ssl ? SSL_write(s.ssl, data + i, n - i) : (int)write(fd, data + i, (size_t)(n - i)); if (k <= 0) break; i += k; }
      s_write(&s, "\r\n250 done\r\n");
      free(data);
    } else if (!strcmp(line, "QUIT")) { s_write(&s, "221 bye\r\n"); break; }
    else s_write(&s, "500 what\r\n");
  }
  if (s.ssl) { SSL_shutdown(s.ssl); SSL_free(s.ssl); }
  close(fd);
}
static void server(int plain, int tls)
{
  SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
  struct pollfd pf[2];
  alarm(60);
  signal(SIGPIPE, SIG_IGN);
  if (!ctx || SSL_CTX_use_certificate_file(ctx, certf, SSL_FILETYPE_PEM) != 1 || SSL_CTX_use_PrivateKey_file(ctx, keyf, SSL_FILETYPE_PEM) != 1) _exit(3);
  pf[0].fd = plain; pf[0].events = POLLIN;
  pf[1].fd = tls; pf[1].events = POLLIN;
  for (;;) {
    int i;
    if (poll(pf, 2, -1) <= 0) continue;
    for (i = 0; i < 2; i++) if (pf[i].revents & POLLIN) {
      int c = accept(pf[i].fd, NULL, NULL);
      if (c >= 0) serve(c, ctx, i == 1);
    }
  }
}

/* ---- the client (the tests) */
static int line_is(DnConn *c, const char *want)
{
  DnBuf b;
  int ok;
  dn_buf_init(&b);
  ok = dn_conn_line(c, &b, 4096, 5000) == DN_OK && !strcmp(dn_buf_str(&b), want);
  if (!ok) printf("   line: \"%s\" (wanted \"%s\")\n", dn_buf_str(&b), want);
  dn_buf_free(&b);
  return ok;
}

int main(void)
{
  const char *tmp = getenv("TMP");
  char cmd[2000];
  u16 pport, tport, dead;
  int pfd, tfd, dfd;
  pid_t pid;
  DnNet *net = dn_posix_net();
  DnNetOpts o;
  DnConn *c;
  snprintf(certf, sizeof certf, "%s/dispatch_nettest_cert.pem", tmp && *tmp ? tmp : "/tmp");
  snprintf(keyf, sizeof keyf, "%s/dispatch_nettest_key.pem", tmp && *tmp ? tmp : "/tmp");
  snprintf(cmd, sizeof cmd, "openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 2 "
           "-subj /CN=localhost -addext subjectAltName=DNS:localhost -keyout '%s' -out '%s' >/dev/null 2>&1", keyf, certf);
  if (system(cmd) != 0) { printf("nettest: openssl could not make a test certificate: skipped\n"); return 0; }
  signal(SIGPIPE, SIG_IGN);
  pfd = listener(&pport);
  tfd = listener(&tport);
  dfd = listener(&dead);
  close(dfd);                 /* a port nothing listens on */
  if (pfd < 0 || tfd < 0) { printf("nettest: no loopback sockets: skipped\n"); return 0; }
  if ((pid = fork()) == 0) { server(pfd, tfd); _exit(0); }
  close(pfd);
  close(tfd);

  /* 1: plain, blocking with timeouts */
  memset(&o, 0, sizeof o);
  o.verify = 1;
  CHECK(dn_conn_open(net, "localhost", pport, &o, &c) == DN_OK);
  if (c) {
    DnBuf b;
    CHECK(dn_conn_ready(c, 5000) == DN_OK && !c->tls);
    CHECK(line_is(c, "220 hello"));
    dn_conn_puts(c, "ECHO plain\r\nBIG 100000\r\n");
    CHECK(dn_conn_flush(c, 5000) == DN_OK);
    CHECK(line_is(c, "250 plain"));
    CHECK(line_is(c, "* {100000}"));
    dn_buf_init(&b);
    CHECK(dn_conn_read(c, &b, 100000, 5000) == DN_OK && b.n == 100000 && b.p[99999] == (char)('a' + 99999 % 26));
    dn_buf_free(&b);
    CHECK(line_is(c, ""));
    CHECK(line_is(c, "250 done"));
    dn_conn_puts(c, "QUIT\r\n");
    dn_conn_flush(c, 5000);
    CHECK(line_is(c, "221 bye"));
    dn_buf_init(&b);
    CHECK(dn_conn_line(c, &b, 100, 5000) == DN_ECLOSED);
    dn_buf_free(&b);
    dn_conn_close(c);
  }

  /* 2: STARTTLS, the certificate trusted through ca_file; the injected line is dropped */
  o.ca_file = certf;
  CHECK(dn_conn_open(net, "localhost", pport, &o, &c) == DN_OK);
  if (c) {
    CHECK(dn_conn_ready(c, 5000) == DN_OK);
    CHECK(line_is(c, "220 hello"));
    dn_conn_puts(c, "STARTTLS\r\n");
    dn_conn_flush(c, 5000);
    CHECK(line_is(c, "220 go"));
    CHECK(dn_conn_starttls(c, 5000) == DN_OK && c->tls);
    dn_conn_puts(c, "ECHO secret\r\n");
    dn_conn_flush(c, 5000);
    CHECK(line_is(c, "250 secret"));     /* not "250 injected" */
    dn_conn_close(c);
  }

  /* 3: TLS from the start, stepped without blocking as the MUI loop would */
  o.tls = DN_TLS_IMPLICIT;
  CHECK(dn_conn_open(net, "localhost", tport, &o, &c) == DN_OK);
  if (c) {
    int r, steps = 0;
    DnBuf b;
    while ((r = dn_conn_ready(c, 0)) == DN_EAGAIN && steps < 100000) { steps++; poll(NULL, 0, 1); }
    CHECK(r == DN_OK && c->tls);
    dn_buf_init(&b);
    while ((r = dn_conn_line(c, &b, 100, 0)) == DN_EAGAIN && steps < 200000) { steps++; poll(NULL, 0, 1); }
    CHECK(r == DN_OK && !strcmp(dn_buf_str(&b), "220 hello"));
    dn_buf_free(&b);
    dn_conn_close(c);
  }

  /* 4: a name the certificate isn't for */
  CHECK(dn_conn_open(net, "127.0.0.1", tport, &o, &c) == DN_OK);
  if (c) { CHECK(dn_conn_ready(c, 5000) == DN_ETLS && strstr(c->err, "not accepted")); dn_conn_close(c); }

  /* 5: a certificate nobody trusts */
  o.ca_file = NULL;
  CHECK(dn_conn_open(net, "localhost", tport, &o, &c) == DN_OK);
  if (c) { CHECK(dn_conn_ready(c, 5000) == DN_ETLS); dn_conn_close(c); }

  /* 6: not checking (the user said so for a server of their own) works */
  o.verify = 0;
  CHECK(dn_conn_open(net, "127.0.0.1", tport, &o, &c) == DN_OK);
  if (c) { CHECK(dn_conn_ready(c, 5000) == DN_OK && line_is(c, "220 hello")); dn_conn_close(c); }

  /* 7: nothing listening */
  o.tls = DN_TLS_NONE;
  {
    int r = dn_conn_open(net, "127.0.0.1", dead, &o, &c);
    if (r == DN_OK) { r = dn_conn_ready(c, 5000); dn_conn_close(c); }
    CHECK(r == DN_ECONNREFUSED || r == DN_EIO);
  }

  kill(pid, SIGTERM);
  waitpid(pid, NULL, 0);
  remove(certf);
  remove(keyf);
  printf("nettest: %d tests, %d failed\n", run, failed);
  return failed ? 1 : 0;
}
