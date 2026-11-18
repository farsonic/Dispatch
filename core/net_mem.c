/* net_mem.c - net.h's scripted fake server, for protocol tests without a network
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "net.h"

typedef struct { char kind; char *text; } Step;
typedef struct {
  Step *st; int n, pos;       /* the script and how far it has got */
  int bad;                    /* the client went off the script */
  char why[200];
  int opened;
  int closed;                 /* the server has closed (an X: step was reached) */
  DnConn *conn;
} Mem;

typedef struct { DnConn c; DnNet *net; DnBuf sent; } MemConn;

static Mem *mem_of(DnConn *c) { return (Mem *)((MemConn *)c)->net->ctx; }

static void off_script(Mem *m, const char *fmt, const char *a, const char *b)
{
  if (m->bad) return;
  m->bad = 1;
  snprintf(m->why, sizeof m->why, fmt, a, b);
}

/* lines the client has sent, checked against the script's C: steps as they complete */
static void check_sent(MemConn *mc)
{
  Mem *m = mem_of(&mc->c);
  for (;;) {
    char *nl = mc->sent.n ? (char *)memchr(mc->sent.p, '\n', mc->sent.n) : NULL;
    size_t len;
    if (!nl) return;
    len = (size_t)(nl - mc->sent.p);
    if (len && mc->sent.p[len - 1] == '\r') len--;
    if (m->pos >= m->n || m->st[m->pos].kind != 'C') {
      char got[120];
      snprintf(got, sizeof got, "%.*s", (int)(len > 100 ? 100 : len), mc->sent.p);
      off_script(m, "the client sent \"%s\" when %s", got, m->pos >= m->n ? "the script had ended" : "the server was to speak");
    } else if (strcmp(m->st[m->pos].text, "*") && (strlen(m->st[m->pos].text) != len || memcmp(m->st[m->pos].text, mc->sent.p, len))) {
      char got[120];
      snprintf(got, sizeof got, "%.*s", (int)(len > 100 ? 100 : len), mc->sent.p);
      off_script(m, "expected \"%s\", the client sent \"%s\"", m->st[m->pos].text, got);
    } else m->pos++;
    memmove(mc->sent.p, nl + 1, mc->sent.n - (size_t)(nl + 1 - mc->sent.p));
    mc->sent.n -= (size_t)(nl + 1 - mc->sent.p);
  }
}

static int m_poll(DnConn *c) { return mem_of(c)->bad ? DN_EPROTO : DN_OK; }
static int m_send(DnConn *c, const void *p, size_t n)
{
  MemConn *mc = (MemConn *)c;
  Mem *m = mem_of(c);
  if (m->bad) return DN_EPROTO;
  if (m->closed || (m->pos < m->n && m->st[m->pos].kind == 'X')) return DN_ECONNRESET;
  if (dn_buf_add(&mc->sent, p, n)) return DN_ENOMEM;
  check_sent(mc);
  return (int)n;
}
static int m_recv(DnConn *c, void *p, size_t n)
{
  Mem *m = mem_of(c);
  size_t len;
  if (m->bad) return DN_EPROTO;
  if (m->closed) return DN_ECLOSED;
  if (m->pos >= m->n) return DN_EAGAIN;
  if (m->st[m->pos].kind == 'X') { m->closed = 1; m->pos++; return DN_ECLOSED; }
  if (m->st[m->pos].kind != 'S') return DN_EAGAIN;      /* the client's turn (or TLS) */
  len = strlen(m->st[m->pos].text);
  if (len + 2 > n) return DN_ELIMIT;                    /* the helpers always offer 4 KB */
  memcpy(p, m->st[m->pos].text, len);
  memcpy((char *)p + len, "\r\n", 2);
  m->pos++;
  return (int)(len + 2);
}
static int m_starttls(DnConn *c)
{
  Mem *m = mem_of(c);
  if (m->pos >= m->n || m->st[m->pos].kind != 'T') { off_script(m, "TLS was started %s%s", m->pos >= m->n ? "after the script ended" : "where the script didn't ask for it", ""); return DN_EPROTO; }
  m->pos++;
  c->tls = 1;
  return DN_OK;
}
static int m_wait(DnConn *c, int want_write, int ms)
{
  Mem *m = mem_of(c);
  if (m->bad) return DN_EPROTO;
  if (want_write) return 1;
  /* readable when the server is to speak or close; otherwise nothing will ever come */
  return m->closed || (m->pos < m->n && (m->st[m->pos].kind == 'S' || m->st[m->pos].kind == 'X')) ? 1 : 0;
}
static void m_close(DnConn *c)
{
  MemConn *mc = (MemConn *)c;
  Mem *m = mem_of(c);
  m->conn = NULL;
  dn_buf_free(&mc->sent);
  dn_conn_free_common(c);
}
static const DnConnOps mem_ops = { m_poll, m_send, m_recv, m_starttls, m_wait, m_close };

static int m_open(DnNet *net, const char *host, u16 port, const DnNetOpts *o, DnConn **out)
{
  Mem *m = (Mem *)net->ctx;
  MemConn *mc;
  if (m->conn) return DN_EINVAL;     /* one connection at a time */
  if (!(mc = (MemConn *)dn_conn_new(&mem_ops, host, sizeof *mc))) return DN_ENOMEM;
  mc->net = net;
  dn_buf_init(&mc->sent);
  if (o && o->tls == DN_TLS_IMPLICIT) mc->c.tls = 1;
  m->conn = &mc->c;
  m->opened++;
  m->closed = 0;              /* a new connection after the server closed the last (the script goes on) */
  *out = &mc->c;
  return DN_OK;
}

int dn_memnet_new(const char *script, DnNet **out)
{
  DnNet *net;
  Mem *m;
  const char *p = script;
  *out = NULL;
  if (!(net = (DnNet *)dn_calloc(1, sizeof *net)) || !(m = (Mem *)dn_calloc(1, sizeof *m))) { dn_free(net); return DN_ENOMEM; }
  net->name = "script";
  net->open = m_open;
  net->ctx = m;
  while (*p) {
    const char *e = strchr(p, '\n');
    size_t len = e ? (size_t)(e - p) : strlen(p);
    if (len >= 2 && p[1] == ':' && strchr("SCTX", p[0])) {
      Step *ns = (Step *)dn_realloc(m->st, (size_t)(m->n + 1) * sizeof *ns);
      const char *t = p + 2;
      size_t tl = len - 2;
      if (tl && *t == ' ') { t++; tl--; }
      if (tl && t[tl - 1] == '\r') tl--;
      if (!ns) { dn_memnet_free(net); return DN_ENOMEM; }
      m->st = ns;
      m->st[m->n].kind = p[0];
      if (!(m->st[m->n].text = dn_strndup(t, tl))) { dn_memnet_free(net); return DN_ENOMEM; }
      m->n++;
    }
    p += len + (e ? 1 : 0);
  }
  *out = net;
  return DN_OK;
}

int dn_memnet_done(DnNet *net, char *why, size_t cap)
{
  Mem *m = (Mem *)net->ctx;
  if (m->bad) { if (why) dn_strlcpy(why, m->why, cap); return DN_EPROTO; }
  if (m->pos < m->n) {
    if (why) snprintf(why, cap, "the script stopped at step %d of %d (%c: %s)", m->pos + 1, m->n, m->st[m->pos].kind, m->st[m->pos].text);
    return DN_EPROTO;
  }
  if (why && cap) why[0] = 0;
  return DN_OK;
}

void dn_memnet_free(DnNet *net)
{
  Mem *m;
  int i;
  if (!net) return;
  m = (Mem *)net->ctx;
  if (m) {
    for (i = 0; i < m->n; i++) dn_free(m->st[i].text);
    dn_free(m->st);
    dn_free(m);
  }
  dn_free(net);
}
