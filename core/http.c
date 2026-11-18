/* http.c - an HTTPS GET (http.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "http.h"
#include "pt.h"

struct DnHttp {
  DnNet *net;
  DnConn *c;
  char host[256];
  char path[512];
  DnNetOpts o;
  u16 port;
  int lc, status;
  DnBuf raw, body;
  char err[400];
};

static const char *find_crlfcrlf(const char *s, size_t n)
{
  size_t i;
  for (i = 0; i + 3 < n; i++) if (s[i] == '\r' && s[i + 1] == '\n' && s[i + 2] == '\r' && s[i + 3] == '\n') return s + i;
  return NULL;
}

int dn_http_parse(const char *raw, size_t n, int closed, int *status, DnBuf *body)
{
  const char *he = find_crlfcrlf(raw, n), *p, *b;
  long clen = -1;
  int chunked = 0;
  dn_buf_clear(body);
  if (!he) return closed ? DN_EFORMAT : (n > 32768 ? DN_ELIMIT : DN_EAGAIN);
  if (n < 12 || strncmp(raw, "HTTP/1.", 7) || raw[8] != ' ' || raw[9] < '1' || raw[9] > '5' || raw[10] < '0' || raw[10] > '9' || raw[11] < '0' || raw[11] > '9') return DN_EFORMAT;
  *status = (raw[9] - '0') * 100 + (raw[10] - '0') * 10 + (raw[11] - '0');
  for (p = raw; p < he;) {
    const char *e = p;
    while (e < he && *e != '\r') e++;
    if ((size_t)(e - p) > 15 && !dn_ncasecmp(p, "Content-Length:", 15)) {
      const char *q = p + 15;
      clen = 0;
      while (q < e && *q == ' ') q++;
      while (q < e && *q >= '0' && *q <= '9') { clen = clen * 10 + (*q - '0'); if (clen > DN_HTTP_MAX) return DN_ELIMIT; q++; }
    } else if ((size_t)(e - p) > 18 && !dn_ncasecmp(p, "Transfer-Encoding:", 18) && dn_memcasemem(p, (size_t)(e - p), "chunked", 7)) chunked = 1;
    p = e + 2;
  }
  b = he + 4;
  if (chunked) {
    const char *q = b, *end = raw + n;
    for (;;) {
      unsigned long sz = 0;
      int digits = 0;
      while (q < end && ((*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'f') || (*q >= 'A' && *q <= 'F'))) {
        int d = *q <= '9' ? *q - '0' : (*q | 32) - 'a' + 10;
        sz = sz * 16 + (unsigned long)d;
        if (sz > DN_HTTP_MAX || ++digits > 8) return DN_ELIMIT;
        q++;
      }
      while (q < end && *q != '\n') q++;          /* chunk extensions */
      if (q >= end) return closed ? DN_EFORMAT : DN_EAGAIN;
      if (!digits) return DN_EFORMAT;
      q++;
      if (!sz) return body->oom ? DN_ENOMEM : DN_OK;
      if ((size_t)(end - q) < sz + 2) return closed ? DN_EFORMAT : DN_EAGAIN;
      if (body->n + sz > DN_HTTP_MAX) return DN_ELIMIT;
      dn_buf_add(body, q, sz);
      q += sz;
      if (q[0] != '\r' || q[1] != '\n') return DN_EFORMAT;
      q += 2;
    }
  }
  if (clen >= 0) {
    if ((size_t)(raw + n - b) < (size_t)clen) return closed ? DN_EFORMAT : DN_EAGAIN;
    dn_buf_add(body, b, (size_t)clen);
    return body->oom ? DN_ENOMEM : DN_OK;
  }
  if (!closed) return DN_EAGAIN;
  dn_buf_add(body, b, (size_t)(raw + n - b));
  return body->oom ? DN_ENOMEM : DN_OK;
}

int dn_https_get(DnNet *net, const char *host, const char *path, const DnNetOpts *o, DnHttp **out)
{
  DnHttp *h;
  const char *p;
  *out = NULL;
  if (!host || !*host || strlen(host) >= 256 || !path || path[0] != '/' || strlen(path) >= 512) return DN_EINVAL;
  for (p = host; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '.' || *p == '-')) return DN_EINVAL;
  for (p = path; *p; p++) if ((unsigned char)*p <= ' ' || (unsigned char)*p >= 0x7F) return DN_EINVAL;
  if (!(h = (DnHttp *)dn_calloc(1, sizeof *h))) return DN_ENOMEM;
  h->net = net;
  strcpy(h->host, host);
  strcpy(h->path, path);
  if (o) h->o = *o; else h->o.verify = 1;
  h->o.tls = DN_TLS_IMPLICIT;
  h->port = 443;
  dn_buf_init(&h->raw);
  dn_buf_init(&h->body);
  *out = h;
  return DN_OK;
}

static int step(DnHttp *h, int t)
{
  int r;
  PT_BEGIN(h->lc);
  if ((r = dn_conn_open(h->net, h->host, h->port, &h->o, &h->c))) return r;
  PT_CALL(h->lc, r, dn_conn_ready(h->c, t));
  if (r) return r;
  dn_conn_printf(h->c, "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: Dispatch\r\nAccept: application/xml, text/xml\r\nConnection: close\r\n\r\n", h->path, h->host);
  PT_CALL(h->lc, r, dn_conn_flush(h->c, t));
  if (r) return r;
  for (;;) {
    h->lc = __LINE__; /* fall through */ case __LINE__:
    {
      size_t before = h->raw.n;
      r = dn_conn_read(h->c, &h->raw, DN_HTTP_MAX - h->raw.n, t);
      if (h->raw.oom) return DN_ENOMEM;
      if (r == DN_OK) return DN_ELIMIT;
      if (r == DN_ECLOSED) break;
      if (r == DN_EAGAIN && h->raw.n == before) return DN_EAGAIN;
      if (r != DN_EAGAIN) return r;
      r = dn_http_parse(h->raw.p, h->raw.n, 0, &h->status, &h->body);
      if (r == DN_OK) break;
      if (r != DN_EAGAIN) return r;
      return DN_EAGAIN;
    }
  }
  if ((r = dn_http_parse(h->raw.p ? h->raw.p : "", h->raw.n, 1, &h->status, &h->body))) return r;
  dn_conn_close(h->c);
  h->c = NULL;
  PT_END(h->lc);
  return DN_OK;
}

int dn_http_step(DnHttp *h, int timeout_ms)
{
  int r = step(h, timeout_ms);
  if (r != DN_OK && r != DN_EAGAIN) {
    if (h->c && h->c->err[0]) snprintf(h->err, sizeof h->err, "%s", h->c->err);
    else snprintf(h->err, sizeof h->err, "https://%.200s%.100s: %s", h->host, h->path, r == DN_EFORMAT ? "not an HTTP answer" : dn_strerror(r));
    if (h->c) { dn_conn_close(h->c); h->c = NULL; }
    h->lc = 0;
  }
  return r;
}

int dn_http_status(const DnHttp *h) { return h->status; }
const DnBuf *dn_http_body(const DnHttp *h) { return &h->body; }
const char *dn_http_error(const DnHttp *h) { return h->err; }
void dn_http_free(DnHttp *h)
{
  if (!h) return;
  if (h->c) dn_conn_close(h->c);
  dn_buf_free(&h->raw);
  dn_buf_free(&h->body);
  dn_free(h);
}
