/* net.c - the protocol helpers of net.h, on any implementation
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "net.h"

DnConn *dn_conn_new(const DnConnOps *ops, const char *host, size_t size)
{
  DnConn *c;
  if (size < sizeof *c) size = sizeof *c;
  if (!(c = (DnConn *)dn_calloc(1, size))) return NULL;
  c->ops = ops;
  dn_strlcpy(c->host, host ? host : "", sizeof c->host);
  dn_buf_init(&c->out);
  return c;
}

void dn_conn_free_common(DnConn *c)
{
  dn_free(c->in);
  dn_buf_free(&c->out);
  dn_free(c);
}

int dn_conn_open(DnNet *net, const char *host, u16 port, const DnNetOpts *o, DnConn **out)
{
  DnNetOpts def;
  *out = NULL;
  if (!net || !net->open || !host || !*host || !port) return DN_EINVAL;
  if (!o) { memset(&def, 0, sizeof def); def.verify = 1; o = &def; }
  {
    int r = net->open(net, host, port, o, out);
    if (!r && *out) { (*out)->patience = net->patience; (*out)->waited = 0; }
    return r;
  }
}

/* wait for the connection (or say DN_EAGAIN at once when timeout is 0) */
static int wait_for(DnConn *c, int want_write, int timeout_ms)
{
  int r;
  if (timeout_ms == 0) return DN_EAGAIN;
  r = c->ops->wait(c, want_write, timeout_ms < 0 ? 60000 : timeout_ms);
  if (r < 0) return r;
  if (r == 0 && timeout_ms > 0) {
    /* a slice gone by: wait on at the next step, unless the server has been quiet too long */
    if (c->patience > 0 && (c->waited += timeout_ms) < c->patience) return DN_EAGAIN;
    snprintf(c->err, sizeof c->err, "%s did not answer in time", c->host);
    return DN_ETIMEDOUT;
  }
  return DN_OK;
}

int dn_conn_ready(DnConn *c, int timeout_ms)
{
  for (;;) {
    int r = c->ops->poll(c);
    if (r != DN_EAGAIN) return r;
    if ((r = wait_for(c, 1, timeout_ms))) return r;
  }
}

int dn_conn_write(DnConn *c, const void *p, size_t n) { return dn_buf_add(&c->out, p, n); }
int dn_conn_puts(DnConn *c, const char *s) { return dn_buf_adds(&c->out, s); }
int dn_conn_printf(DnConn *c, const char *fmt, ...)
{
  char tmp[1024];
  va_list ap;
  int k;
  va_start(ap, fmt);
  k = vsnprintf(tmp, sizeof tmp, fmt, ap);
  va_end(ap);
  if (k < 0 || (size_t)k >= sizeof tmp) return DN_ELIMIT;   /* commands are short; data goes through dn_conn_write */
  return dn_buf_add(&c->out, tmp, (size_t)k);
}

int dn_conn_flush(DnConn *c, int timeout_ms)
{
  size_t done = 0;
  int r = DN_OK;
  if (c->out.oom) return DN_ENOMEM;
  while (done < c->out.n) {
    int k = c->ops->send(c, c->out.p + done, c->out.n - done);
    if (k < 0) { r = k; break; }
    if (k == 0) { if ((r = wait_for(c, 1, timeout_ms))) break; continue; }
    done += (size_t)k;
    c->waited = 0;
  }
  if (done) {
    memmove(c->out.p, c->out.p + done, c->out.n - done);
    c->out.n -= done;
    c->out.p[c->out.n] = 0;
  }
  return r;
}

/* more bytes into c->in: DN_OK if some came */
static int fill(DnConn *c, int timeout_ms)
{
  for (;;) {
    int k;
    if (c->in_off && c->in_off == c->in_n) c->in_off = c->in_n = 0;
    if (c->in_n + 4096 > c->in_cap) {
      size_t cap;
      char *n;
      if (c->in_off) { memmove(c->in, c->in + c->in_off, c->in_n - c->in_off); c->in_n -= c->in_off; c->in_off = 0; }
      cap = c->in_cap ? c->in_cap : 8192;
      while (cap < c->in_n + 4096) cap *= 2;
      if (cap != c->in_cap) {
        if (!(n = (char *)dn_realloc(c->in, cap))) return DN_ENOMEM;
        c->in = n;
        c->in_cap = cap;
      }
    }
    k = c->ops->recv(c, c->in + c->in_n, c->in_cap - c->in_n);
    if (k > 0) { c->in_n += (size_t)k; c->waited = 0; return DN_OK; }
    if (k == 0) k = DN_ECLOSED;
    if (k != DN_EAGAIN) return k;
    if ((k = wait_for(c, 0, timeout_ms))) return k;
  }
}

int dn_conn_line(DnConn *c, DnBuf *line, size_t max, int timeout_ms)
{
  size_t scanned = 0;
  dn_buf_clear(line);
  for (;;) {
    const char *s = c->in + c->in_off, *nl;
    size_t avail = c->in_n - c->in_off;
    nl = avail > scanned ? (const char *)memchr(s + scanned, '\n', avail - scanned) : NULL;
    if (nl) {
      size_t len = (size_t)(nl - s), keep = len;
      if (keep && s[keep - 1] == '\r') keep--;
      if (keep > max) { c->in_off += len + 1; return DN_ELIMIT; }
      if (dn_buf_add(line, s, keep)) return DN_ENOMEM;
      c->in_off += len + 1;
      return DN_OK;
    }
    if (avail > max + 2) return DN_ELIMIT;
    scanned = avail;
    {
      int r = fill(c, timeout_ms);
      if (r) return r;
    }
  }
}

int dn_conn_read(DnConn *c, DnBuf *out, size_t n, int timeout_ms)
{
  while (c->in_n - c->in_off < n) {
    /* take what there is, so a large literal doesn't have to fit in the input buffer */
    size_t avail = c->in_n - c->in_off;
    int r;
    if (avail) {
      if (dn_buf_add(out, c->in + c->in_off, avail)) return DN_ENOMEM;
      c->in_off += avail;
      n -= avail;
    }
    if ((r = fill(c, timeout_ms))) return r;
  }
  if (dn_buf_add(out, c->in + c->in_off, n)) return DN_ENOMEM;
  c->in_off += n;
  return DN_OK;
}

int dn_conn_starttls(DnConn *c, int timeout_ms)
{
  int r;
  if (c->tls) return DN_OK;
  if ((r = dn_conn_flush(c, timeout_ms))) return r;
  /* whatever came before TLS is not to be trusted */
  c->in_off = c->in_n = 0;
  if ((r = c->ops->starttls(c))) return r;
  return dn_conn_ready(c, timeout_ms);
}

void dn_conn_close(DnConn *c)
{
  if (c) c->ops->close(c);
}
