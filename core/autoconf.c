/* autoconf.c - account setup from an address (autoconf.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "autoconf.h"
#include "http.h"
#include "header.h"

#define T DN_TLS_IMPLICIT
#define S DN_TLS_STARTTLS

typedef struct {
  const char *name, *domains;  /* domains space-separated; "yahoo.*" any yahoo.<tld> */
  const char *imap; u16 iport; int itls;
  const char *pop3; u16 pport;
  const char *smtp; u16 sport; int stls;
  int oauth, apppw;
} Provider;

/* the servers each provider publishes (as MailCraft's provider table has them) */
static const Provider providers[] = {
  { "Gmail", "gmail.com googlemail.com", "imap.gmail.com", 993, T, "pop.gmail.com", 995, "smtp.gmail.com", 465, T, 1, 1 },
  { "Outlook.com", "outlook.com hotmail.com live.com msn.com hotmail.co.uk hotmail.de hotmail.fr hotmail.it hotmail.es "
    "live.de live.fr live.it live.co.uk outlook.de outlook.fr outlook.it outlook.es",
    "outlook.office365.com", 993, T, "outlook.office365.com", 995, "smtp-mail.outlook.com", 587, S, 1, 0 },
  { "Yahoo", "yahoo.* ymail.com rocketmail.com", "imap.mail.yahoo.com", 993, T, "pop.mail.yahoo.com", 995, "smtp.mail.yahoo.com", 465, T, 0, 1 },
  { "iCloud", "icloud.com me.com mac.com", "imap.mail.me.com", 993, T, NULL, 0, "smtp.mail.me.com", 587, S, 0, 1 },
  { "GMX", "gmx.net gmx.de gmx.at gmx.ch", "imap.gmx.net", 993, T, "pop.gmx.net", 995, "mail.gmx.net", 587, S, 0, 0 },
  { "GMX", "gmx.com gmx.us gmx.co.uk gmx.fr gmx.es", "imap.gmx.com", 993, T, "pop.gmx.com", 995, "mail.gmx.com", 587, S, 0, 0 },
  { "Fastmail", "fastmail.com fastmail.fm", "imap.fastmail.com", 993, T, "pop.fastmail.com", 995, "smtp.fastmail.com", 465, T, 0, 1 },
  { "AOL", "aol.com", "imap.aol.com", 993, T, "pop.aol.com", 995, "smtp.aol.com", 465, T, 0, 1 },
  { "mail.com", "mail.com", "imap.mail.com", 993, T, "pop.mail.com", 995, "smtp.mail.com", 587, S, 0, 0 },
  { "Zoho", "zoho.com zohomail.com", "imap.zoho.com", 993, T, "pop.zoho.com", 995, "smtp.zoho.com", 465, T, 0, 0 }
};

static void srv(DnSrvConf *s, const char *host, u16 port, int tls, const char *user)
{
  memset(s, 0, sizeof *s);
  if (!host) return;
  dn_strlcpy(s->host, host, sizeof s->host);
  s->port = port;
  s->tls = tls;
  dn_strlcpy(s->user, user, sizeof s->user);
}

static int domain_in(const char *d, const char *list)
{
  const char *p = list;
  size_t dl = strlen(d);
  while (*p) {
    const char *e = strchr(p, ' ');
    size_t len = e ? (size_t)(e - p) : strlen(p);
    /* "yahoo.*": yahoo.com, yahoo.co.uk, yahoo.de ... */
    if (len >= 2 && p[len - 1] == '*' && dl > len - 1 && !dn_ncasecmp(d, p, len - 1)) return 1;
    if (len == dl && !dn_ncasecmp(d, p, len)) return 1;
    p += len + (e ? 1 : 0);
  }
  return 0;
}

int dn_autoconf_builtin(const char *address, DnAutoconf *out)
{
  const char *d = address ? dn_addr_domain(address) : "";
  size_t i;
  memset(out, 0, sizeof *out);
  if (!*d) return DN_ENOTFOUND;
  for (i = 0; i < sizeof providers / sizeof providers[0]; i++) {
    const Provider *p = &providers[i];
    if (!domain_in(d, p->domains)) continue;
    dn_strlcpy(out->provider, p->name, sizeof out->provider);
    srv(&out->imap, p->imap, p->iport, p->itls, address);
    srv(&out->pop3, p->pop3, p->pport, T, address);
    srv(&out->smtp, p->smtp, p->sport, p->stls, address);
    out->oauth = p->oauth;
    out->app_password = p->apppw;
    return DN_OK;
  }
  return DN_ENOTFOUND;
}

/* ---------------------------------------------------------------- the clientConfig document */

#define X_DEPTH 32
#define X_FIELD 512
#define X_SERVERS 16

typedef struct { char type[16]; char host[X_FIELD]; char port[16]; char sock[16]; char user[X_FIELD]; } XSrv;

typedef struct {
  char stack[X_DEPTH][32]; int depth;
  XSrv in[X_SERVERS], out[X_SERVERS]; int nin, nout;
  XSrv cur; int in_server;     /* 1 incoming, 2 outgoing */
  char provider[64];
  DnBuf text;
} X;

static int x_entity(const char *s, const char *end, DnBuf *out)
{
  static const struct { const char *e; char c; } t[] = { { "amp;", '&' }, { "lt;", '<' }, { "gt;", '>' }, { "quot;", '"' }, { "apos;", '\'' } };
  size_t i;
  for (i = 0; i < 5; i++) {
    size_t n = strlen(t[i].e);
    if ((size_t)(end - s) >= n && !memcmp(s, t[i].e, n)) { dn_buf_addc(out, t[i].c); return (int)n; }
  }
  if (s < end && *s == '#') {
    const char *q = s + 1;
    unsigned long v = 0;
    int hex = q < end && (*q == 'x' || *q == 'X'), digits = 0;
    if (hex) q++;
    while (q < end && digits < 8 && ((*q >= '0' && *q <= '9') || (hex && ((*q | 32) >= 'a' && (*q | 32) <= 'f')))) {
      v = v * (hex ? 16 : 10) + (unsigned long)(*q <= '9' ? *q - '0' : (*q | 32) - 'a' + 10);
      q++;
      digits++;
    }
    if (digits && q < end && *q == ';') { dn_utf8_put(out, (u32)v); return (int)(q + 1 - s); }
  }
  dn_buf_addc(out, '&');          /* not an entity: as it is */
  return 0;
}

static void x_text_to(X *x, char *dst, size_t cap)
{
  char *t = dn_trim(x->text.p ? x->text.p : (char *)"");
  dn_strlcpy(dst, t, cap);
}

/* an attribute's value, entities undone, into out */
static void x_attr(const char *tag, const char *end, const char *name, char *out, size_t cap)
{
  size_t nl = strlen(name);
  const char *p = tag;
  out[0] = 0;
  while (p < end) {
    if ((size_t)(end - p) > nl + 2 && (p == tag || p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n') && !strncmp(p, name, nl) && p[nl] == '=' && (p[nl + 1] == '"' || p[nl + 1] == '\'')) {
      char q = p[nl + 1];
      const char *v = p + nl + 2, *ve = v;
      size_t k = 0;
      while (ve < end && *ve != q) ve++;
      while (v < ve && k + 1 < cap) out[k++] = *v++;
      out[k] = 0;
      return;
    }
    p++;
  }
}

static void x_end(X *x, const char *name)
{
  const char *parent = x->depth >= 2 ? x->stack[x->depth - 2] : "";
  if (x->in_server && !strcmp(parent, x->in_server == 1 ? "incomingServer" : "outgoingServer")) {
    if (!strcmp(name, "hostname")) x_text_to(x, x->cur.host, sizeof x->cur.host);
    else if (!strcmp(name, "port")) x_text_to(x, x->cur.port, sizeof x->cur.port);
    else if (!strcmp(name, "socketType")) x_text_to(x, x->cur.sock, sizeof x->cur.sock);
    else if (!strcmp(name, "username")) x_text_to(x, x->cur.user, sizeof x->cur.user);
  }
  if (!strcmp(parent, "emailProvider") && !x->provider[0] && (!strcmp(name, "displayName") || !strcmp(name, "displayShortName")))
    x_text_to(x, x->provider, sizeof x->provider);
  if ((!strcmp(name, "incomingServer") && x->in_server == 1) || (!strcmp(name, "outgoingServer") && x->in_server == 2)) {
    if (x->in_server == 1 && x->nin < X_SERVERS) x->in[x->nin++] = x->cur;
    if (x->in_server == 2 && x->nout < X_SERVERS) x->out[x->nout++] = x->cur;
    x->in_server = 0;
  }
}

static int x_parse(X *x, const char *s, size_t n)
{
  const char *p = s, *end = s + n;
  dn_buf_clear(&x->text);
  while (p < end) {
    if (*p != '<') {
      if (*p == '&') { p++; p += x_entity(p, end, &x->text); continue; }
      if (x->text.n < X_FIELD * 2) dn_buf_addc(&x->text, *p);
      p++;
      continue;
    }
    if ((size_t)(end - p) >= 4 && !memcmp(p, "<!--", 4)) {
      const char *e = dn_memcasemem(p + 4, (size_t)(end - p - 4), "-->", 3);
      if (!e) return DN_EFORMAT;
      p = e + 3;
      continue;
    }
    if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
      const char *e = dn_memcasemem(p + 9, (size_t)(end - p - 9), "]]>", 3);
      if (!e) return DN_EFORMAT;
      if (x->text.n + (size_t)(e - p - 9) < X_FIELD * 2) dn_buf_add(&x->text, p + 9, (size_t)(e - p - 9));
      p = e + 3;
      continue;
    }
    {
      const char *e = memchr(p, '>', (size_t)(end - p));
      const char *nm;
      char name[32];
      size_t k = 0;
      int closing, selfc;
      if (!e) return DN_EFORMAT;
      if (p[1] == '?') { p = e + 1; continue; }
      if (p[1] == '!') {                    /* <!DOCTYPE ...>: a DTD with declarations isn't read */
        if (memchr(p, '[', (size_t)(e - p))) return DN_EFORMAT;
        p = e + 1;
        continue;
      }
      closing = p[1] == '/';
      selfc = e[-1] == '/';
      nm = p + 1 + closing;
      while (nm < e && *nm != ' ' && *nm != '\t' && *nm != '\n' && *nm != '\r' && *nm != '/' && *nm != '>' && k + 1 < sizeof name) name[k++] = *nm++;
      name[k] = 0;
      if (closing) {
        if (!x->depth) return DN_EFORMAT;
        x_end(x, name);
        x->depth--;
      } else {
        if (x->depth >= X_DEPTH) return DN_ELIMIT;
        dn_strlcpy(x->stack[x->depth++], name, sizeof x->stack[0]);
        if (!x->in_server && (!strcmp(name, "incomingServer") || !strcmp(name, "outgoingServer")) && x->depth >= 2 && !strcmp(x->stack[x->depth - 2], "emailProvider")) {
          memset(&x->cur, 0, sizeof x->cur);
          x_attr(p, e, "type", x->cur.type, sizeof x->cur.type);
          x->in_server = name[0] == 'i' ? 1 : 2;
        }
        if (selfc) { x_end(x, name); x->depth--; }
      }
      dn_buf_clear(&x->text);
      p = e + 1;
    }
  }
  return x->text.oom ? DN_ENOMEM : DN_OK;
}

/* %EMAILADDRESS% and friends */
static void fill(const char *in, const char *address, char *out, size_t cap)
{
  const char *at = strrchr(address, '@');
  DnBuf b;
  dn_buf_init(&b);
  while (*in) {
    if (!strncmp(in, "%EMAILADDRESS%", 14)) { dn_buf_adds(&b, address); in += 14; }
    else if (!strncmp(in, "%EMAILLOCALPART%", 16)) { dn_buf_add(&b, address, at ? (size_t)(at - address) : strlen(address)); in += 16; }
    else if (!strncmp(in, "%EMAILDOMAIN%", 13)) { dn_buf_adds(&b, at ? at + 1 : ""); in += 13; }
    else dn_buf_addc(&b, *in++);
  }
  dn_strlcpy(out, dn_buf_str(&b), cap);
  dn_buf_free(&b);
}

static int host_ok(const char *h)
{
  const char *p;
  if (!*h || strlen(h) > 253 || (!strchr(h, '.') && strcmp(h, "localhost"))) return 0;
  for (p = h; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '.' || *p == '-')) return 0;
  return 1;
}

static void choose(const XSrv *list, int n, const char *type, const char *address, DnSrvConf *out)
{
  int pass, i;
  memset(out, 0, sizeof *out);
  for (pass = 0; pass < 2; pass++)
    for (i = 0; i < n; i++) {
      const XSrv *s = &list[i];
      long port = atol(s->port);
      char host[256];
      if (strcmp(s->type, type) || port <= 0 || port > 65535) continue;
      if (dn_casecmp(s->sock, pass == 0 ? "SSL" : "STARTTLS")) continue;     /* never "plain" */
      fill(s->host, address, host, sizeof host);
      if (!host_ok(host)) continue;
      dn_strlcpy(out->host, host, sizeof out->host);
      out->port = (u16)port;
      out->tls = pass == 0 ? DN_TLS_IMPLICIT : DN_TLS_STARTTLS;
      fill(s->user[0] ? s->user : "%EMAILADDRESS%", address, out->user, sizeof out->user);
      return;
    }
}

int dn_autoconf_xml(const char *xml, size_t n, const char *address, DnAutoconf *out)
{
  X *x;
  int r;
  memset(out, 0, sizeof *out);
  if (!(x = (X *)dn_calloc(1, sizeof *x))) return DN_ENOMEM;
  dn_buf_init(&x->text);
  r = x_parse(x, xml, n);
  if (r == DN_OK) {
    choose(x->in, x->nin, "imap", address, &out->imap);
    choose(x->in, x->nin, "pop3", address, &out->pop3);
    choose(x->out, x->nout, "smtp", address, &out->smtp);
    {
      size_t k = dn_utf8_cut(x->provider, strlen(x->provider), sizeof out->provider - 1);
      memcpy(out->provider, x->provider, k);
      out->provider[k] = 0;
    }
    if (!out->imap.host[0] && !out->pop3.host[0]) r = DN_ENOTFOUND;
  }
  dn_buf_free(&x->text);
  dn_free(x);
  return r;
}

/* ---------------------------------------------------------------- looking it up */

struct DnAutoLookup {
  DnNet *net;
  DnNetOpts o;
  char address[320];
  char domain[256];
  int i;
  DnHttp *h;
};

int dn_autoconf_lookup(DnNet *net, const char *address, const DnNetOpts *o, DnAutoLookup **out)
{
  DnAutoLookup *l;
  const char *d = address ? dn_addr_domain(address) : "";
  *out = NULL;
  if (!host_ok(d) || strlen(address) >= sizeof l->address) return DN_EINVAL;
  if (!(l = (DnAutoLookup *)dn_calloc(1, sizeof *l))) return DN_ENOMEM;
  l->net = net;
  if (o) l->o = *o; else l->o.verify = 1;
  dn_strlcpy(l->address, address, sizeof l->address);
  dn_strlcpy(l->domain, d, sizeof l->domain);
  *out = l;
  return DN_OK;
}

int dn_autoconf_lookup_step(DnAutoLookup *l, int timeout_ms, DnAutoconf *out)
{
  for (;;) {
    int r;
    if (!l->h) {
      char host[300];
      const char *path;
      if (l->i >= 2) return DN_ENOTFOUND;
      if (l->i == 0) { snprintf(host, sizeof host, "autoconfig.%s", l->domain); path = "/mail/config-v1.1.xml"; }
      else { snprintf(host, sizeof host, "%s", l->domain); path = "/.well-known/autoconfig/mail/config-v1.1.xml"; }
      if ((r = dn_https_get(l->net, host, path, &l->o, &l->h))) { l->i++; continue; }
    }
    r = dn_http_step(l->h, timeout_ms);
    if (r == DN_EAGAIN) return r;
    if (r == DN_OK && dn_http_status(l->h) == 200) {
      const DnBuf *b = dn_http_body(l->h);
      if (dn_autoconf_xml(b->p ? b->p : "", b->n, l->address, out) == DN_OK) { dn_http_free(l->h); l->h = NULL; l->i = 2; return DN_OK; }
    }
    dn_http_free(l->h);
    l->h = NULL;
    l->i++;
  }
}

void dn_autoconf_lookup_free(DnAutoLookup *l)
{
  if (!l) return;
  dn_http_free(l->h);
  dn_free(l);
}

/* ---------------------------------------------------------------- the account */

static int set_srv(DnAccount *a, const char *proto, const DnSrvConf *s)
{
  char key[32];
  int r = 0;
  if (!s->host[0]) return DN_OK;
  snprintf(key, sizeof key, "%s.host", proto); r |= dn_kv_set(&a->kv, key, s->host);
  snprintf(key, sizeof key, "%s.port", proto); r |= dn_kv_setint(&a->kv, key, s->port);
  snprintf(key, sizeof key, "%s.tls", proto); r |= dn_kv_set(&a->kv, key, s->tls == DN_TLS_STARTTLS ? "starttls" : "tls");
  snprintf(key, sizeof key, "%s.user", proto); r |= dn_kv_set(&a->kv, key, s->user);
  return r ? DN_ENOMEM : DN_OK;
}

int dn_account_setup(DnStore *st, const char *name, const char *address, const char *fullname, const DnAutoconf *c, int pop3, DnAccount **out)
{
  DnAccount *a;
  int kind = (pop3 && c->pop3.host[0]) || !c->imap.host[0] ? DN_ACC_POP3 : DN_ACC_IMAP;
  int r;
  *out = NULL;
  if (kind == DN_ACC_POP3 && !c->pop3.host[0]) return DN_EINVAL;
  if (!(a = dn_account_add(st, kind, name && *name ? name : address, address))) return DN_ENOMEM;
  if (fullname && *fullname) { dn_free(a->fullname); a->fullname = dn_strdup(fullname); }
  r = set_srv(a, kind == DN_ACC_IMAP ? "imap" : "pop3", kind == DN_ACC_IMAP ? &c->imap : &c->pop3);
  if (!r) r = set_srv(a, "smtp", &c->smtp);
  if (!r && c->oauth) r = dn_kv_set(&a->kv, "auth.oauth", "1");
  if (r) { dn_account_remove(st, a->id); return r; }
  dn_store_touch(st);
  *out = a;
  return DN_OK;
}
