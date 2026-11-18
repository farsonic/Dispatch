/* dav.c - CalDAV and CardDAV: addresses, multistatus answers, the HTTP exchange and the sync (dav.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "dav.h"
#include "xml.h"
#include "pt.h"
#include "transfer.h"

/* ================================================================ addresses */
static int unreserved(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~'; }
static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

/* a path's escapes made one way (unreserved letters plain, the rest %XX upper case), dot segments
   removed; DN_EINVAL for a bad escape, a backslash or a control character */
static int norm_path(const char *in, char *out, size_t cap)
{
  char tmp[1024];
  size_t n = 0, i, o = 0;
  const char *p;
  static const char hx[] = "0123456789ABCDEF";
  if (*in != '/') return DN_EINVAL;
  for (p = in; *p && *p != '#'; p++) {
    unsigned char c = (unsigned char)*p;
    if (n + 4 >= sizeof tmp) return DN_ELIMIT;
    if (c == '%') {
      int a = hexval((unsigned char)p[1]), b = a < 0 ? -1 : hexval((unsigned char)p[2]);
      if (b < 0) return DN_EINVAL;
      c = (unsigned char)(a * 16 + b);
      p += 2;
      if (unreserved(c)) tmp[n++] = (char)c;
      else { tmp[n++] = '%'; tmp[n++] = hx[c >> 4]; tmp[n++] = hx[c & 15]; }
      continue;
    }
    if (c < 0x21 || c >= 0x7F || c == '\\' || c == '"' || c == '<' || c == '>' || c == '^' || c == '`' || c == '{' || c == '|' || c == '}') {
      if (c < 0x20 || c == 0x7F || c == '\\') return DN_EINVAL;
      tmp[n++] = '%'; tmp[n++] = hx[c >> 4]; tmp[n++] = hx[c & 15];
      continue;
    }
    tmp[n++] = (char)c;
  }
  tmp[n] = 0;
  /* dot segments (RFC 3986 5.2.4), on the part before any query */
  for (i = 0; i < n;) {
    if (tmp[i] == '?') { size_t k = n - i; if (o + k >= cap) return DN_ELIMIT; memcpy(out + o, tmp + i, k); o += k; break; }
    /* tmp[i] == '/' here */
    {
      size_t j = i + 1, len;
      while (j < n && tmp[j] != '/' && tmp[j] != '?') j++;
      len = j - i - 1;
      if (len == 1 && tmp[i + 1] == '.') { if (j >= n || tmp[j] == '?') { if (o + 1 >= cap) return DN_ELIMIT; out[o++] = '/'; } i = j; continue; }
      if (len == 2 && tmp[i + 1] == '.' && tmp[i + 2] == '.') {
        /* the last segment written ("/seg") goes */
        while (o > 0 && out[o - 1] != '/') o--;
        if (o > 0) o--;
        if (j >= n || tmp[j] == '?') { if (o + 1 >= cap) return DN_ELIMIT; out[o++] = '/'; }
        i = j;
        continue;
      }
      if (o + (j - i) >= cap) return DN_ELIMIT;
      memcpy(out + o, tmp + i, j - i);
      o += j - i;
      i = j;
    }
  }
  if (!o) out[o++] = '/';
  out[o] = 0;
  return DN_OK;
}

static int host_ok(const char *h, size_t n)
{
  size_t i;
  if (!n || n >= 256) return 0;
  for (i = 0; i < n; i++) if (!((h[i] >= 'a' && h[i] <= 'z') || (h[i] >= 'A' && h[i] <= 'Z') || (h[i] >= '0' && h[i] <= '9') || h[i] == '.' || h[i] == '-')) return 0;
  return h[0] != '.' && h[0] != '-';
}

/* host[:port] then the rest (s just past "https://" or the start) */
static int parse_authority(const char *s, DnUrl *u, const char **rest)
{
  const char *e = s, *colon = NULL;
  size_t i, hn;
  while (*e && *e != '/' && *e != '?' && *e != '#') { if (*e == '@') return DN_EINVAL; if (*e == ':') colon = e; e++; }
  hn = (size_t)((colon ? colon : e) - s);
  if (!host_ok(s, hn)) return DN_EINVAL;
  memcpy(u->host, s, hn);
  u->host[hn] = 0;
  for (i = 0; i < hn; i++) u->host[i] = (char)dn_lower((unsigned char)u->host[i]);
  u->port = 443;
  if (colon) {
    long p = 0;
    const char *q;
    if (colon + 1 == e) return DN_EINVAL;
    for (q = colon + 1; q < e; q++) { if (*q < '0' || *q > '9') return DN_EINVAL; p = p * 10 + (*q - '0'); if (p > 65535) return DN_EINVAL; }
    if (!p) return DN_EINVAL;
    u->port = (u16)p;
  }
  *rest = e;
  return DN_OK;
}

int dn_url_parse(const char *s, DnUrl *u)
{
  const char *rest;
  int r;
  memset(u, 0, sizeof *u);
  if (!s) return DN_EINVAL;
  while (*s == ' ' || *s == '\t') s++;
  if (strlen(s) >= 1100) return DN_ELIMIT;
  if (!dn_ncasecmp(s, "https://", 8)) s += 8;
  else if (strstr(s, "://")) return DN_EINVAL;          /* http://, webcal:// ...: not with a password */
  if ((r = parse_authority(s, u, &rest))) return r;
  if (!*rest || *rest == '#') { strcpy(u->path, "/"); return DN_OK; }
  if (*rest == '?') { char t[1100]; snprintf(t, sizeof t, "/%s", rest); return norm_path(t, u->path, sizeof u->path); }
  return norm_path(rest, u->path, sizeof u->path);
}

int dn_url_resolve(const DnUrl *base, const char *href, DnUrl *out)
{
  char t[2200];
  if (!href || !*href || strlen(href) >= 1100) return DN_EINVAL;
  if (!dn_ncasecmp(href, "https://", 8)) return dn_url_parse(href, out);
  if (strstr(href, "://") && strchr(href, ':') < strchr(href, '/')) return DN_EINVAL;
  if (href[0] == '/' && href[1] == '/') return dn_url_parse(href + 2, out);
  *out = *base;
  if (href[0] == '/') return norm_path(href, out->path, sizeof out->path);
  {
    const char *slash = strrchr(base->path, '/');
    size_t k = slash ? (size_t)(slash - base->path) + 1 : 1;
    const char *q = strchr(base->path, '?');
    if (q && (size_t)(q - base->path) < k) { slash = q; while (slash > base->path && *slash != '/') slash--; k = (size_t)(slash - base->path) + 1; }
    if (k + strlen(href) + 1 > sizeof t) return DN_ELIMIT;
    memcpy(t, base->path, k);
    strcpy(t + k, href);
    return norm_path(t, out->path, sizeof out->path);
  }
}

void dn_url_format(const DnUrl *u, char *out, size_t cap)
{
  if (u->port == 443) snprintf(out, cap, "https://%s%s", u->host, u->path);
  else snprintf(out, cap, "https://%s:%u%s", u->host, (unsigned)u->port, u->path);
}
int dn_url_same_origin(const DnUrl *a, const DnUrl *b) { return a->port == b->port && !dn_casecmp(a->host, b->host); }

/* the site a host belongs to: its last two labels (three when the second-last is a short
   registry label under a two-letter country: co.uk, com.au, ne.jp) */
static const char *site_of(const char *h)
{
  const char *end = h + strlen(h), *p = end;
  int dots = 0, want = 2;
  const char *last = strrchr(h, '.');
  if (last && strlen(last + 1) == 2) {
    const char *prev = last;
    while (prev > h && prev[-1] != '.') prev--;
    if (last - prev <= 3 && prev > h) want = 3;
  }
  while (p > h) { if (p[-1] == '.' && ++dots == want) break; p--; }
  return p;
}
static int ends_with(const char *h, const char *suffix)
{
  size_t a = strlen(h), b = strlen(suffix);
  return a >= b && !dn_casecmp(h + a - b, suffix) && (a == b || h[a - b - 1] == '.');
}
int dn_dav_password_ok(const char *host, const char *typed, const char *const *mail, int nmail)
{
  static const char *const never[] = { "google.com", "googleapis.com", "gmail.com", "googleusercontent.com",
                                       "outlook.com", "office365.com", "office.com", "live.com", "microsoft.com", "hotmail.com" };
  int i;
  if (!host || !*host) return 0;
  for (i = 0; i < (int)(sizeof never / sizeof never[0]); i++) if (ends_with(host, never[i])) return 0;
  if (typed && !dn_casecmp(host, typed)) return 1;
  if (typed && !dn_casecmp(site_of(host), site_of(typed)) && strchr(site_of(typed), '.')) return 1;
  for (i = 0; i < nmail; i++) if (mail[i] && strchr(site_of(mail[i]), '.') && !dn_casecmp(site_of(host), site_of(mail[i]))) return 1;
  return 0;
}

/* ================================================================ multistatus */
void dn_dav_props_free(DnDavProps *p, int n)
{
  int i;
  if (!p) return;
  for (i = 0; i < n; i++) dn_free(p[i].data);
  dn_free(p);
}
static int status_code(const DnXmlNode *st)
{
  char b[80];
  const char *s = dn_xml_trim(st, b, sizeof b);
  /* "HTTP/1.1 200 OK" */
  s = strchr(s, ' ');
  if (!s || s[1] < '1' || s[1] > '5' || s[2] < '0' || s[2] > '9' || s[3] < '0' || s[3] > '9') return 0;
  return (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
}
static void read_prop(DnDavProps *o, const DnXmlNode *prop)
{
  const DnXmlNode *x, *y;
  for (x = prop->child; x; x = x->next) {
    if (dn_xml_is(x, DN_NS_DAV, "getetag")) dn_xml_trim(x, o->etag, sizeof o->etag);
    else if (dn_xml_is(x, DN_NS_CS, "getctag")) dn_xml_trim(x, o->ctag, sizeof o->ctag);
    else if (dn_xml_is(x, DN_NS_DAV, "sync-token")) dn_xml_trim(x, o->token, sizeof o->token);
    else if (dn_xml_is(x, DN_NS_DAV, "displayname")) dn_xml_trim(x, o->name, sizeof o->name);
    else if (dn_xml_is(x, DN_NS_APPLE, "calendar-color")) dn_xml_trim(x, o->color, sizeof o->color);
    else if (dn_xml_is(x, DN_NS_DAV, "current-user-principal")) dn_xml_trim(dn_xml_child(x, DN_NS_DAV, "href"), o->principal, sizeof o->principal);
    else if (dn_xml_is(x, DN_NS_CALDAV, "calendar-home-set") || dn_xml_is(x, DN_NS_CARDDAV, "addressbook-home-set"))
      dn_xml_trim(dn_xml_child(x, DN_NS_DAV, "href"), o->home, sizeof o->home);
    else if (dn_xml_is(x, DN_NS_DAV, "resourcetype")) {
      for (y = x->child; y; y = y->next) {
        if (dn_xml_is(y, DN_NS_DAV, "collection")) o->coll = 1;
        else if (dn_xml_is(y, DN_NS_CALDAV, "calendar")) o->cal = 1;
        else if (dn_xml_is(y, DN_NS_CARDDAV, "addressbook")) o->book = 1;
      }
    } else if (dn_xml_is(x, DN_NS_CALDAV, "supported-calendar-component-set")) {
      o->comps = 1;
      for (y = dn_xml_child(x, DN_NS_CALDAV, "comp"); y; y = dn_xml_next(y, DN_NS_CALDAV, "comp")) {
        if (y->name_attr && !dn_casecmp(y->name_attr, "VEVENT")) o->vevent = 1;
        if (y->name_attr && !dn_casecmp(y->name_attr, "VTODO")) o->vtodo = 1;
      }
    } else if (dn_xml_is(x, DN_NS_DAV, "current-user-privilege-set")) {
      o->privs = 1;
      for (y = dn_xml_child(x, DN_NS_DAV, "privilege"); y; y = dn_xml_next(y, DN_NS_DAV, "privilege")) {
        const DnXmlNode *z;
        for (z = y->child; z; z = z->next)
          if (!strcmp(z->ns, DN_NS_DAV) && (!strcmp(z->name, "write") || !strcmp(z->name, "all") || !strcmp(z->name, "write-content") || !strcmp(z->name, "bind"))) o->write = 1;
      }
    } else if ((dn_xml_is(x, DN_NS_CALDAV, "calendar-data") || dn_xml_is(x, DN_NS_CARDDAV, "address-data")) && x->text && !o->data) {
      if ((o->data = dn_strndup(x->text, x->ntext))) o->ndata = x->ntext;
    }
  }
}
int dn_dav_multistatus(const char *s, size_t n, DnDavProps **out, int *count, char *token, size_t tokcap)
{
  DnXml x;
  const DnXmlNode *rsp;
  DnDavProps *v = NULL;
  int k = 0, cap = 0, r;
  *out = NULL;
  *count = 0;
  if (token && tokcap) token[0] = 0;
  if ((r = dn_xml_parse(s, n, &x))) return r;
  if (!dn_xml_is(x.root, DN_NS_DAV, "multistatus")) { dn_xml_free(&x); return DN_EFORMAT; }
  if (token && tokcap) dn_xml_trim(dn_xml_child(x.root, DN_NS_DAV, "sync-token"), token, tokcap);
  for (rsp = dn_xml_child(x.root, DN_NS_DAV, "response"); rsp; rsp = dn_xml_next(rsp, DN_NS_DAV, "response")) {
    DnDavProps *o;
    const DnXmlNode *ps;
    if (k == cap) {
      int nc = cap ? cap * 2 : 16;
      DnDavProps *nv;
      if (nc > 20000) break;
      if (!(nv = (DnDavProps *)dn_realloc(v, (size_t)nc * sizeof *nv))) { dn_dav_props_free(v, k); dn_xml_free(&x); return DN_ENOMEM; }
      v = nv; cap = nc;
    }
    o = &v[k];
    memset(o, 0, sizeof *o);
    dn_xml_trim(dn_xml_child(rsp, DN_NS_DAV, "href"), o->href, sizeof o->href);
    if (!o->href[0]) continue;
    o->status = status_code(dn_xml_child(rsp, DN_NS_DAV, "status"));
    for (ps = dn_xml_child(rsp, DN_NS_DAV, "propstat"); ps; ps = dn_xml_next(ps, DN_NS_DAV, "propstat")) {
      const DnXmlNode *prop = dn_xml_child(ps, DN_NS_DAV, "prop");
      if (status_code(dn_xml_child(ps, DN_NS_DAV, "status")) / 100 != 2 || !prop) continue;   /* failed ones say nothing */
      o->ok = 1;
      read_prop(o, prop);
    }
    k++;
  }
  dn_xml_free(&x);
  *out = v;
  *count = k;
  return DN_OK;
}

/* ================================================================ the session */
#define MAXCOLL 64
#define BATCH 30
enum { K_CAL, K_BOOK };

typedef struct Res { char *href, *etag, *uid; DnHash h; int seen; } Res;
typedef struct Coll {
  u32 sec;                    /* its [dav N] */
  DnUrl url;
  char name[256], color[16], ctag[260], token[600];
  int write, has_token, tasks, seen, shared;
} Coll;
typedef struct Op { int del; char *href, *etag, *uid; DnHash h; int isnew; } Op;

struct DnDav {
  DnStore *s;
  u32 acc;
  DnCalSet *cals;
  DnPeople *ppl;
  DnNet *net;
  DnDavOpts o;
  char user[256], pass[256];
  int have_pass;
  char typed[256];            /* the host the user typed */
  const char *mail[3]; char mailh[3][256]; int nmail;
  int lc, xlc;                /* the session's place, the exchange's */
  /* the connection */
  DnConn *c;
  DnUrl at;                   /* its origin */
  int reused, retried;
  DnUrl authed[8]; int nauthed;
  DnDavReq rq;
  DnDavResp rs;
  DnBuf line;
  long clen; int chunked, hdrs;
  /* where we are */
  int kind, cand, hops, sharedi;
  DnUrl start, url, home;
  Coll coll[MAXCOLL]; int ncoll, ci;
  Res *res; int nres, capres;
  Op *ops; int nops, oi;
  char **fetch; int nfetch, capfetch, fi;
  int pushed, full, synctry, coll_failed, kind_failed;
  char newtoken[600];
  DnCal *lcal; DnBook *lbook;
  DnDavCounts n;
  char err[400], prog[300];
};

static DnTime now_of(DnDav *d) { return d->o.now ? d->o.now() : 0; }
static void fail_msg(DnDav *d, const char *fmt, const char *a, const char *b)
{
  if (d->err[0]) return;
  snprintf(d->err, sizeof d->err, fmt, a ? a : "", b ? b : "");
}

int dn_dav_configured(const DnAccount *a)
{
  const char *u = a ? dn_kv_get(&a->kv, "dav.url") : NULL;
  return u && *u && (dn_kv_int(&a->kv, "dav.cal", 1) || dn_kv_int(&a->kv, "dav.card", 1));
}

DnSection *dn_dav_section_of(DnStore *s, int book, u32 local)
{
  int i;
  for (i = 0; i < s->nsec; i++) {
    DnSection *x = &s->sec[i];
    const char *k;
    if (strcmp(x->type, "dav")) continue;
    k = dn_kv_get(&x->kv, "kind");
    if (k && !strcmp(k, book ? "book" : "cal") && (u32)dn_kv_int(&x->kv, "local", 0) == local) return x;
  }
  return NULL;
}

static void state_name(u32 sec, char *base) { sprintf(base, "dav%lu", (unsigned long)sec); }

void dn_dav_forget(DnStore *s, u32 account)
{
  int i;
  for (i = s->nsec - 1; i >= 0; i--) {
    DnSection *x = &s->sec[i];
    if (!strcmp(x->type, "dav") && (u32)dn_kv_int(&x->kv, "account", 0) == account) {
      char base[24];
      u32 id = x->id;
      state_name(id, base);
      dn_pim_file_remove(s, base, "txt");
      dn_section_remove(s, "dav", id);
    }
  }
}

int dn_dav_new(DnStore *s, u32 account, DnCalSet *cals, DnPeople *ppl, DnNet *net, const DnAuth *auth, const DnDavOpts *o, DnDav **out)
{
  DnAccount *a = dn_account_get(s, account);
  DnDav *d;
  const char *u, *user;
  static const char *const mk[] = { "imap.host", "smtp.host", "pop3.host" };
  int i;
  *out = NULL;
  if (!a || !dn_dav_configured(a)) return DN_EINVAL;
  if (!(d = (DnDav *)dn_calloc(1, sizeof *d))) return DN_ENOMEM;
  d->s = s; d->acc = account; d->cals = cals; d->ppl = ppl; d->net = net;
  if (o) d->o = *o; else d->o.verify = 1;
  u = dn_kv_get(&a->kv, "dav.url");
  if (dn_url_parse(u, &d->start)) { dn_free(d); return DN_EINVAL; }
  dn_strlcpy(d->typed, d->start.host, sizeof d->typed);
  user = auth && auth->user ? auth->user : dn_kv_get(&a->kv, "dav.user");
  if (!user || !*user) user = dn_kv_get(&a->kv, "imap.user");
  if (!user || !*user) user = dn_kv_get(&a->kv, "pop3.user");
  if (!user || !*user) user = a->address;
  dn_strlcpy(d->user, user ? user : "", sizeof d->user);
  if (auth && auth->pass && strlen(auth->pass) < sizeof d->pass) { strcpy(d->pass, auth->pass); d->have_pass = 1; }
  for (i = 0; i < 3; i++) {
    const char *h = dn_kv_get(&a->kv, mk[i]);
    if (h && *h) { dn_strlcpy(d->mailh[d->nmail], h, sizeof d->mailh[0]); d->mail[d->nmail] = d->mailh[d->nmail]; d->nmail++; }
  }
  dn_buf_init(&d->rq.body);
  dn_buf_init(&d->rs.body);
  dn_buf_init(&d->line);
  *out = d;
  return DN_OK;
}

static void res_clear(DnDav *d)
{
  int i;
  for (i = 0; i < d->nres; i++) { dn_free(d->res[i].href); dn_free(d->res[i].etag); dn_free(d->res[i].uid); }
  d->nres = 0;
}
static void ops_clear(DnDav *d)
{
  int i;
  for (i = 0; i < d->nops; i++) { dn_free(d->ops[i].href); dn_free(d->ops[i].etag); dn_free(d->ops[i].uid); }
  d->nops = 0;
}
static void fetch_clear(DnDav *d)
{
  int i;
  for (i = 0; i < d->nfetch; i++) dn_free(d->fetch[i]);
  d->nfetch = 0;
}
void dn_dav_free(DnDav *d)
{
  if (!d) return;
  if (d->c) dn_conn_close(d->c);
  res_clear(d); dn_free(d->res);
  ops_clear(d); dn_free(d->ops);
  fetch_clear(d); dn_free(d->fetch);
  dn_buf_free(&d->rq.body);
  dn_buf_free(&d->rs.body);
  dn_buf_free(&d->line);
  memset(d->pass, 0, sizeof d->pass);
  dn_free(d);
}
const char *dn_dav_error(const DnDav *d) { return d->err; }
void dn_dav_counts(const DnDav *d, DnDavCounts *c) { *c = d->n; }
const char *dn_dav_progress(const DnDav *d, u32 *done, u32 *total)
{
  if (done) *done = (u32)d->ci;
  if (total) *total = (u32)d->ncoll;
  return d->prog;
}

/* ---------------------------------------------------------------- the exchange */
static int is_authed(DnDav *d, const DnUrl *u)
{
  int i;
  for (i = 0; i < d->nauthed; i++) if (dn_url_same_origin(&d->authed[i], u)) return 1;
  return 0;
}
static void req(DnDav *d, const char *method, const DnUrl *u, const char *depth, const char *ctype)
{
  memset(d->rq.method, 0, sizeof d->rq.method);
  dn_strlcpy(d->rq.method, method, sizeof d->rq.method);
  d->rq.url = *u;
  dn_strlcpy(d->rq.depth, depth ? depth : "", sizeof d->rq.depth);
  d->rq.ctype = ctype;
  d->rq.if_match[0] = 0;
  d->rq.if_none_match = 0;
  dn_buf_clear(&d->rq.body);
}
static void hdr(DnDav *d, const char *p, size_t n)
{
  DnDavResp *rs = &d->rs;
  const char *v = memchr(p, ':', n), *e = p + n;
  size_t k, vn;
  if (!v) return;
  k = (size_t)(v - p);
  v++;
  while (v < e && (*v == ' ' || *v == '\t')) v++;
  while (e > v && (e[-1] == ' ' || e[-1] == '\t')) e--;
  vn = (size_t)(e - v);
  if (k == 14 && !dn_ncasecmp(p, "Content-Length", 14)) {
    long l = 0;
    const char *q;
    for (q = v; q < e && *q >= '0' && *q <= '9'; q++) { l = l * 10 + (*q - '0'); if (l > DN_XML_MAX) { l = DN_XML_MAX + 1; break; } }
    d->clen = l;
  } else if (k == 17 && !dn_ncasecmp(p, "Transfer-Encoding", 17)) { if (dn_memcasemem(v, vn, "chunked", 7)) d->chunked = 1; }
  else if (k == 4 && !dn_ncasecmp(p, "ETag", 4)) { if (vn < sizeof rs->etag) { memcpy(rs->etag, v, vn); rs->etag[vn] = 0; } }
  else if (k == 8 && !dn_ncasecmp(p, "Location", 8)) { if (vn < sizeof rs->location) { memcpy(rs->location, v, vn); rs->location[vn] = 0; } }
  else if (k == 3 && !dn_ncasecmp(p, "DAV", 3)) { if (vn < sizeof rs->dav) { memcpy(rs->dav, v, vn); rs->dav[vn] = 0; } }
  else if (k == 16 && !dn_ncasecmp(p, "WWW-Authenticate", 16)) { if (vn >= 5 && !dn_ncasecmp(v, "Basic", 5) && (vn == 5 || v[5] == ' ' || v[5] == ',')) rs->basic = 1; else if (dn_memcasemem(v, vn, ", Basic", 7) || dn_memcasemem(v, vn, ",Basic", 6)) rs->basic = 1; }
  else if (k == 10 && !dn_ncasecmp(p, "Connection", 10)) { if (dn_memcasemem(v, vn, "close", 5)) rs->close = 1; }
}
static void conn_drop(DnDav *d) { if (d->c) { dn_conn_close(d->c); d->c = NULL; } }

/* the request in d->rq sent and its answer read into d->rs (one try, reconnecting once if a kept
   connection turns out to have been closed by the server) */
static int xfer(DnDav *d, int t)
{
  int r;
  PT_BEGIN(d->xlc);
  d->retried = 0;
  for (;;) {
    d->rs.status = 0; d->rs.etag[0] = d->rs.location[0] = d->rs.dav[0] = 0; d->rs.basic = d->rs.close = 0;
    dn_buf_clear(&d->rs.body);
    d->rq.auth = d->have_pass && is_authed(d, &d->rq.url);
    d->n.requests++;
    if (d->o.fake) {
      r = d->o.fake(d->o.fake_ctx, &d->rq, &d->rs);
      d->xlc = 0;
      return r;
    }
    if (d->c && !dn_url_same_origin(&d->at, &d->rq.url)) conn_drop(d);
    d->reused = d->c != NULL;
    if (!d->c) {
      DnNetOpts no;
      memset(&no, 0, sizeof no);
      no.tls = DN_TLS_IMPLICIT;
      no.verify = d->o.verify;
      no.ca_file = d->o.ca_file;
      d->at = d->rq.url;
      if ((r = dn_conn_open(d->net, d->rq.url.host, d->rq.url.port, &no, &d->c))) { d->c = NULL; return r; }
    }
    PT_CALL(d->xlc, r, dn_conn_ready(d->c, t));
    if (r) return r;
    {
      char hostport[300];
      if (d->rq.url.port == 443) snprintf(hostport, sizeof hostport, "%s", d->rq.url.host);
      else snprintf(hostport, sizeof hostport, "%s:%u", d->rq.url.host, (unsigned)d->rq.url.port);
      dn_conn_printf(d->c, "%s ", d->rq.method);
      dn_conn_puts(d->c, d->rq.url.path);
      dn_conn_printf(d->c, " HTTP/1.1\r\nHost: %s\r\nUser-Agent: Dispatch\r\n", hostport);
      if (d->rq.auth) {
        DnBuf up, b64;
        dn_buf_init(&up); dn_buf_init(&b64);
        dn_buf_printf(&up, "%s:%s", d->user, d->pass);
        dn_base64_encode(up.p ? up.p : "", up.n, 0, "", &b64);
        dn_conn_puts(d->c, "Authorization: Basic ");
        dn_conn_write(d->c, b64.p ? b64.p : "", b64.n);
        dn_conn_puts(d->c, "\r\n");
        if (up.p) memset(up.p, 0, up.n);
        if (b64.p) memset(b64.p, 0, b64.n);
        dn_buf_free(&up); dn_buf_free(&b64);
      }
      if (d->rq.depth[0]) dn_conn_printf(d->c, "Depth: %s\r\n", d->rq.depth);
      if (d->rq.if_match[0]) dn_conn_printf(d->c, "If-Match: %s\r\n", d->rq.if_match);
      if (d->rq.if_none_match) dn_conn_puts(d->c, "If-None-Match: *\r\n");
      if (d->rq.ctype) dn_conn_printf(d->c, "Content-Type: %s\r\n", d->rq.ctype);
      if (d->rq.body.n || (strcmp(d->rq.method, "GET") && strcmp(d->rq.method, "DELETE"))) dn_conn_printf(d->c, "Content-Length: %lu\r\n", (unsigned long)d->rq.body.n);
      dn_conn_puts(d->c, "\r\n");
      if (d->rq.body.n) dn_conn_write(d->c, d->rq.body.p, d->rq.body.n);
      if (d->c->out.oom) return DN_ENOMEM;
    }
    PT_CALL(d->xlc, r, dn_conn_flush(d->c, t));
    if (r && d->reused && !d->retried) { conn_drop(d); d->retried = 1; continue; }
    if (r) return r;
    /* the status line (a 100 Continue skipped) */
    for (;;) {
      PT_CALL(d->xlc, r, dn_conn_line(d->c, &d->line, 8192, t));
      if (r) break;
      if (d->line.n >= 12 && !strncmp(d->line.p, "HTTP/1.", 7) && d->line.p[8] == ' ') {
        d->rs.status = atoi(d->line.p + 9);
        if (d->rs.status >= 100 && d->rs.status < 200) {
          /* an interim answer: its headers up to the blank line */
          for (;;) { PT_CALL(d->xlc, r, dn_conn_line(d->c, &d->line, 8192, t)); if (r || !d->line.n) break; }
          if (r) break;
          continue;
        }
        break;
      }
      r = DN_EPROTO;
      break;
    }
    if (r && d->reused && !d->retried && (r == DN_ECLOSED || r == DN_ECONNRESET)) { conn_drop(d); d->retried = 1; continue; }
    if (r) { if (r == DN_EPROTO) snprintf(d->c->err, sizeof d->c->err, "%s did not answer in HTTP", d->rq.url.host); return r; }
    if (d->rs.status < 200 || d->rs.status > 599) return DN_EPROTO;
    d->clen = -1; d->chunked = 0; d->hdrs = 0;
    for (;;) {
      PT_CALL(d->xlc, r, dn_conn_line(d->c, &d->line, 8192, t));
      if (r) return r;
      if (!d->line.n) break;
      if (++d->hdrs > 200) return DN_ELIMIT;
      hdr(d, d->line.p, d->line.n);
    }
    if (d->clen > DN_XML_MAX) return DN_ELIMIT;
    if (!strcmp(d->rq.method, "HEAD") || d->rs.status == 204 || d->rs.status == 304) break;
    if (d->chunked) {
      for (;;) {
        PT_CALL(d->xlc, r, dn_conn_line(d->c, &d->line, 1024, t));
        if (r) return r;
        {
          long sz = 0;
          size_t i;
          int digits = 0;
          for (i = 0; i < d->line.n && hexval((unsigned char)d->line.p[i]) >= 0; i++) { sz = sz * 16 + hexval((unsigned char)d->line.p[i]); if (++digits > 7) return DN_ELIMIT; }
          if (!digits) return DN_EPROTO;
          if ((long)d->rs.body.n + sz > DN_XML_MAX) return DN_ELIMIT;
          d->clen = sz;
        }
        if (!d->clen) {
          /* trailers up to the blank line */
          for (;;) { PT_CALL(d->xlc, r, dn_conn_line(d->c, &d->line, 8192, t)); if (r || !d->line.n) break; }
          if (r) return r;
          break;
        }
        PT_CALL(d->xlc, r, dn_conn_read(d->c, &d->rs.body, (size_t)d->clen, t));
        if (r) return r;
        PT_CALL(d->xlc, r, dn_conn_line(d->c, &d->line, 16, t));
        if (r) return r;
      }
    } else if (d->clen >= 0) {
      if (d->clen) { PT_CALL(d->xlc, r, dn_conn_read(d->c, &d->rs.body, (size_t)d->clen, t)); if (r) return r; }
    } else {
      /* to the end of the connection */
      for (;;) {
        PT_CALL(d->xlc, r, dn_conn_read(d->c, &d->rs.body, DN_XML_MAX + 1 - d->rs.body.n, t));
        if (r == DN_ECLOSED) break;
        if (r == DN_OK) return DN_ELIMIT;
        if (r) return r;
      }
      d->rs.close = 1;
    }
    break;
  }
  if (d->rs.body.oom) return DN_ENOMEM;
  if (d->rs.close) conn_drop(d);
  PT_END(d->xlc);
  return DN_OK;
}

/* the exchange with Basic authentication when a host we may give the password to asks for it */
static int exchange(DnDav *d, int t)
{
  int r;
  for (;;) {
    r = xfer(d, t);
    if (r == DN_EAGAIN) return r;
    if (r) {
      if (d->c && d->c->err[0]) fail_msg(d, "%s%s", d->c->err, NULL);
      else fail_msg(d, "%s: %s", d->rq.url.host, dn_strerror(r));
      d->xlc = 0;
      conn_drop(d);
      return r;
    }
    if (d->rs.status != 401) return DN_OK;
    if (d->rq.auth) { fail_msg(d, "%s refused the user name or password.", d->rq.url.host, NULL); return DN_EPROTO; }
    if (!dn_dav_password_ok(d->rq.url.host, d->typed, d->mail, d->nmail)) {
      fail_msg(d, "%s asks for the password, but it isn't the server given in the account (%s); type its address there if it is yours.", d->rq.url.host, d->typed);
      return DN_EPROTO;
    }
    if (!d->rs.basic) { fail_msg(d, "%s asks for a way of signing in that Dispatch doesn't have (only Basic over TLS).", d->rq.url.host, NULL); return DN_EPROTO; }
    if (!d->have_pass) { fail_msg(d, "%s asks for a password and none was given.", d->rq.url.host, NULL); return DN_EPROTO; }
    if (d->nauthed < 8) d->authed[d->nauthed++] = d->rq.url;
    else d->authed[7] = d->rq.url;
  }
}

/* ---------------------------------------------------------------- bodies */
static void body(DnDav *d, const char *s) { dn_buf_adds(&d->rq.body, s); }
static void body_href(DnDav *d, const char *path)
{
  body(d, "<d:href>");
  dn_xml_escape(&d->rq.body, path);
  body(d, "</d:href>");
}
#define XHEAD "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
#define XNS " xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\" xmlns:r=\"urn:ietf:params:xml:ns:carddav\" xmlns:cs=\"http://calendarserver.org/ns/\" xmlns:a=\"http://apple.com/ns/ical/\""

static void prep_discover(DnDav *d)
{
  req(d, "PROPFIND", &d->url, "0", "application/xml; charset=utf-8");
  body(d, XHEAD "<d:propfind" XNS "><d:prop><d:current-user-principal/><d:resourcetype/>");
  body(d, d->kind == K_CAL ? "<c:calendar-home-set/>" : "<r:addressbook-home-set/>");
  body(d, "</d:prop></d:propfind>");
}
static void prep_list(DnDav *d, const DnUrl *u, const char *depth)
{
  req(d, "PROPFIND", u, depth, "application/xml; charset=utf-8");
  body(d, XHEAD "<d:propfind" XNS "><d:prop><d:resourcetype/><d:displayname/><cs:getctag/><d:sync-token/><d:current-user-privilege-set/>");
  if (d->kind == K_CAL) body(d, "<c:supported-calendar-component-set/><a:calendar-color/>");
  body(d, "</d:prop></d:propfind>");
}

/* ---------------------------------------------------------------- discovery */
/* the next place to ask: 1 (d->url set), 0 none left */
static int next_candidate(DnDav *d)
{
  int bare = !strcmp(d->start.path, "/");
  for (;;) {
    int c = d->cand++;
    d->hops = 0;
    if (c == 0 && bare) { d->url = d->start; strcpy(d->url.path, d->kind == K_CAL ? "/.well-known/caldav" : "/.well-known/carddav"); return 1; }
    if (c == 1 && !bare) { d->url = d->start; return 1; }
    if (c == 2) { d->url = d->start; strcpy(d->url.path, "/"); return 1; }
    if (c > 2) return 0;
  }
}
/* 1: ask d->url (changed), 0: home found, < 0: none here */
static int discover_answer(DnDav *d)
{
  DnDavResp *rs = &d->rs;
  DnDavProps *p = NULL;
  int n = 0, i, r, pick = -1;
  if (rs->status >= 300 && rs->status < 400 && rs->location[0]) {
    DnUrl nu;
    if (!dn_ncasecmp(rs->location, "http://", 7)) { fail_msg(d, "%s sent Dispatch to an address without TLS (%s); it wasn't followed.", d->url.host, rs->location); return next_candidate(d) ? 1 : -1; }
    if (dn_url_resolve(&d->url, rs->location, &nu) || ++d->hops > 5) return next_candidate(d) ? 1 : -1;
    d->url = nu;
    return 1;
  }
  if (rs->status != 207 || dn_dav_multistatus(rs->body.p ? rs->body.p : "", rs->body.n, &p, &n, NULL, 0)) {
    dn_dav_props_free(p, 0);
    return next_candidate(d) ? 1 : -1;
  }
  for (i = 0; i < n; i++) {
    DnUrl hu;
    if (!dn_url_resolve(&d->url, p[i].href, &hu) && !strcmp(hu.path, d->url.path)) { pick = i; break; }
  }
  if (pick < 0 && n) pick = 0;
  r = -2;
  if (pick >= 0) {
    DnDavProps *x = &p[pick];
    DnUrl u;
    if (x->home[0] && !dn_url_resolve(&d->url, x->home, &u)) { d->home = u; r = 0; }
    else if (x->principal[0] && !dn_url_resolve(&d->url, x->principal, &u) && (strcmp(u.path, d->url.path) || !dn_url_same_origin(&u, &d->url))) {
      if (++d->hops > 8) r = -2; else { d->url = u; r = 1; }
    } else if ((d->kind == K_CAL && x->cal) || (d->kind == K_BOOK && x->book)) { d->home = d->url; r = 0; }
  }
  dn_dav_props_free(p, n);
  if (r == -2) return next_candidate(d) ? 1 : -1;
  return r;
}

/* ---------------------------------------------------------------- collections */
static const char *kindname(DnDav *d) { return d->kind == K_CAL ? "cal" : "book"; }
static u32 parse_color(const char *s)
{
  u32 v = 0;
  int i;
  if (*s != '#' || strlen(s) < 7) return 0x3A7BD5;
  for (i = 1; i < 7; i++) { int h = hexval((unsigned char)s[i]); if (h < 0) return 0x3A7BD5; v = v * 16 + (u32)h; }
  return v;
}
/* the collections of a listing (Depth 1 on the home, or Depth 0 on a shared calendar) taken in */
static int list_answer(DnDav *d, const DnUrl *base, int shared)
{
  DnDavProps *p = NULL;
  int n = 0, i;
  if (d->rs.status != 207 || dn_dav_multistatus(d->rs.body.p ? d->rs.body.p : "", d->rs.body.n, &p, &n, NULL, 0)) return DN_EPROTO;
  for (i = 0; i < n; i++) {
    DnDavProps *x = &p[i];
    DnUrl u;
    Coll *c;
    int j;
    if (!x->ok || dn_url_resolve(base, x->href, &u)) continue;
    if (d->kind == K_CAL ? !x->cal : !x->book) continue;
    if (d->kind == K_CAL && x->comps && !x->vevent && !x->vtodo) continue;   /* a journal-only calendar */
    for (j = 0; j < d->ncoll; j++) if (dn_url_same_origin(&d->coll[j].url, &u) && !strcmp(d->coll[j].url.path, u.path)) break;
    if (j == d->ncoll) { if (d->ncoll == MAXCOLL) continue; memset(&d->coll[d->ncoll], 0, sizeof d->coll[0]); d->ncoll++; }
    c = &d->coll[j];
    c->url = u;
    dn_strlcpy(c->name, x->name[0] ? x->name : (d->kind == K_CAL ? (x->vtodo && !x->vevent ? "Tasks" : "Calendar") : "Contacts"), sizeof c->name);
    dn_strlcpy(c->color, x->color, sizeof c->color);
    dn_strlcpy(c->ctag, x->ctag, sizeof c->ctag);
    dn_strlcpy(c->token, x->token, sizeof c->token);
    c->has_token = x->token[0] != 0;
    c->write = x->privs ? x->write : 1;
    c->tasks = d->kind == K_CAL && x->comps && x->vtodo && !x->vevent;
    c->seen = 1;
    c->shared = shared;
  }
  dn_dav_props_free(p, n);
  return DN_OK;
}

static DnSection *coll_section(DnDav *d, const Coll *c)
{
  int i;
  char want[1300];
  dn_url_format(&c->url, want, sizeof want);
  for (i = 0; i < d->s->nsec; i++) {
    DnSection *x = &d->s->sec[i];
    const char *k, *u;
    if (strcmp(x->type, "dav") || (u32)dn_kv_int(&x->kv, "account", 0) != d->acc) continue;
    k = dn_kv_get(&x->kv, "kind");
    u = dn_kv_get(&x->kv, "url");
    if (k && u && !strcmp(k, kindname(d)) && !strcmp(u, want)) return x;
  }
  return NULL;
}

/* the [dav] sections of this account and kind not in the listing: their local copies go */
static void drop_gone(DnDav *d)
{
  int i, j;
  for (i = d->s->nsec - 1; i >= 0; i--) {
    DnSection *x = &d->s->sec[i];
    const char *k, *u;
    int keep = 0;
    if (strcmp(x->type, "dav") || (u32)dn_kv_int(&x->kv, "account", 0) != d->acc) continue;
    k = dn_kv_get(&x->kv, "kind");
    u = dn_kv_get(&x->kv, "url");
    if (!k || strcmp(k, kindname(d))) continue;
    for (j = 0; j < d->ncoll && u; j++) { char f[1300]; dn_url_format(&d->coll[j].url, f, sizeof f); if (!strcmp(f, u)) keep = 1; }
    if (!keep) {
      u32 local = (u32)dn_kv_int(&x->kv, "local", 0), id = x->id;
      char base[24];
      if (d->kind == K_CAL) dn_cal_remove(d->cals, local); else if (d->ppl) dn_book_remove(d->ppl, local);
      state_name(id, base);
      dn_pim_file_remove(d->s, base, "txt");
      dn_section_remove(d->s, "dav", id);
      d->n.removed++;
    }
  }
}

/* ---------------------------------------------------------------- one collection's state */
static int res_add(DnDav *d, const char *href, const char *etag, const char *uid, DnHash h)
{
  Res *r;
  if (d->nres == d->capres) {
    int nc = d->capres ? d->capres * 2 : 64;
    Res *nv = (Res *)dn_realloc(d->res, (size_t)nc * sizeof *nv);
    if (!nv) return DN_ENOMEM;
    d->res = nv; d->capres = nc;
  }
  r = &d->res[d->nres];
  memset(r, 0, sizeof *r);
  if (!(r->href = dn_strdup(href)) || !(r->etag = dn_strdup(etag ? etag : "")) || !(r->uid = dn_strdup(uid ? uid : ""))) {
    dn_free(r->href); dn_free(r->etag); dn_free(r->uid); return DN_ENOMEM;
  }
  r->h = h;
  d->nres++;
  return DN_OK;
}
static Res *res_by_href(DnDav *d, const char *href) { int i; for (i = 0; i < d->nres; i++) if (!strcmp(d->res[i].href, href)) return &d->res[i]; return NULL; }
static Res *res_by_uid(DnDav *d, const char *uid) { int i; for (i = 0; i < d->nres; i++) if (!strcmp(d->res[i].uid, uid)) return &d->res[i]; return NULL; }
static void res_drop(DnDav *d, Res *r)
{
  int i = (int)(r - d->res);
  dn_free(r->href); dn_free(r->etag); dn_free(r->uid);
  memmove(d->res + i, d->res + i + 1, (size_t)(d->nres - i - 1) * sizeof *d->res);
  d->nres--;
}
static int res_set(DnDav *d, const char *href, const char *etag, const char *uid, DnHash h)
{
  Res *r = res_by_href(d, href);
  char *e, *u;
  if (!r) return res_add(d, href, etag, uid, h);
  if (!(e = dn_strdup(etag ? etag : ""))) return DN_ENOMEM;
  if (!(u = dn_strdup(uid ? uid : r->uid))) { dn_free(e); return DN_ENOMEM; }
  dn_free(r->etag); r->etag = e;
  dn_free(r->uid); r->uid = u;
  r->h = h;
  return DN_OK;
}

static void state_load(DnDav *d, u32 sec)
{
  char base[24], *data = NULL, *p, *e;
  size_t n;
  res_clear(d);
  state_name(sec, base);
  if (dn_pim_file_read(d->s, base, "txt", &data, &n)) return;
  for (p = data; p < data + n; p = e + 1) {
    char *f[4], *q;
    int k = 0;
    DnHash h;
    e = memchr(p, '\n', (size_t)(data + n - p));
    if (!e) e = data + n;
    *e = 0;
    f[k++] = p;
    for (q = p; *q && k < 4; q++) if (*q == '\t') { *q = 0; f[k++] = q + 1; }
    if (k < 4 || !*f[0]) continue;
    h.a = (u32)strtoul(f[3], &q, 16);
    h.b = (u32)strtoul(q, NULL, 16);
    res_add(d, f[0], f[1], f[2], h);
  }
  dn_free(data);
}
static int state_save(DnDav *d, u32 sec)
{
  char base[24];
  DnBuf b;
  int i, r;
  dn_buf_init(&b);
  for (i = 0; i < d->nres; i++) dn_buf_printf(&b, "%s\t%s\t%s\t%08lx %08lx\n", d->res[i].href, d->res[i].etag, d->res[i].uid, (unsigned long)d->res[i].h.a, (unsigned long)d->res[i].h.b);
  state_name(sec, base);
  r = b.oom ? DN_ENOMEM : dn_pim_file_write(d->s, base, "txt", b.p ? b.p : "", b.n);
  dn_buf_free(&b);
  return r;
}

/* our copy of one UID as it goes to the server, and its hash */
static int local_doc(DnDav *d, const char *uid, DnBuf *out, DnHash *h)
{
  int r = DN_ENOTFOUND;
  dn_buf_clear(out);
  if (d->lcal) {
    DnItem *v[256];
    int i, k = 0;
    for (i = 0; i < d->lcal->n && k < 256; i++) if (d->lcal->item[i]->uid && !strcmp(d->lcal->item[i]->uid, uid)) v[k++] = d->lcal->item[i];
    if (k) r = dn_ical_write(v, k, NULL, NULL, out);
  } else if (d->lbook) {
    int i;
    for (i = 0; i < d->lbook->n; i++) if (d->lbook->c[i]->uid && !strcmp(d->lbook->c[i]->uid, uid)) { r = dn_vcard_write(d->lbook->c[i], 3, out); break; }
  }
  if (!r && out->oom) r = DN_ENOMEM;
  if (!r) {
    /* the hash leaves out what changes without a change (DTSTAMP's line) */
    DnBuf t;
    const char *p = out->p, *e = out->p + out->n;
    dn_buf_init(&t);
    while (p < e) {
      const char *nl = memchr(p, '\n', (size_t)(e - p));
      const char *le = nl ? nl + 1 : e;
      if (!(le - p >= 8 && !memcmp(p, "DTSTAMP:", 8))) dn_buf_add(&t, p, (size_t)(le - p));
      p = le;
    }
    *h = dn_hash(t.p ? t.p : "", t.n);
    dn_buf_free(&t);
  }
  return r;
}
static int uid_listed(char **v, int n, const char *uid) { int i; for (i = 0; i < n; i++) if (!strcmp(v[i], uid)) return 1; return 0; }

/* a new resource's name in the collection: its UID with what isn't safe in a path made '-' */
static void new_href(DnDav *d, const char *uid, char *out, size_t cap)
{
  char nm[120];
  size_t i, k = 0;
  const char *base = d->coll[d->ci].url.path;
  size_t bl = strlen(base);
  for (i = 0; uid[i] && k < 100; i++) { char c = uid[i]; nm[k++] = (char)(unreserved((unsigned char)c) || c == '@' ? c : '-'); }
  if (uid[i] || !k) { DnHash h = dn_hash(uid, strlen(uid)); k = (size_t)sprintf(nm, "%08lx%08lx", (unsigned long)h.a, (unsigned long)h.b); }
  nm[k] = 0;
  snprintf(out, cap, "%s%s%s%s", base, bl && base[bl - 1] == '/' ? "" : "/", nm, d->kind == K_CAL ? ".ics" : ".vcf");
}

static int op_add(DnDav *d, int del, const char *href, const char *etag, const char *uid, DnHash h, int isnew)
{
  Op *o;
  if (!(d->nops % 32)) {
    Op *nv = (Op *)dn_realloc(d->ops, (size_t)(d->nops + 32) * sizeof *nv);
    if (!nv) return DN_ENOMEM;
    d->ops = nv;
  }
  o = &d->ops[d->nops];
  memset(o, 0, sizeof *o);
  o->href = dn_strdup(href); o->etag = dn_strdup(etag ? etag : ""); o->uid = dn_strdup(uid);
  if (!o->href || !o->etag || !o->uid) { dn_free(o->href); dn_free(o->etag); dn_free(o->uid); return DN_ENOMEM; }
  o->del = del; o->h = h; o->isnew = isnew;
  d->nops++;
  return DN_OK;
}
static int fetch_add(DnDav *d, const char *href)
{
  int i;
  for (i = 0; i < d->nfetch; i++) if (!strcmp(d->fetch[i], href)) return DN_OK;
  if (d->nfetch == d->capfetch) {
    int nc = d->capfetch ? d->capfetch * 2 : 64;
    char **nv = (char **)dn_realloc(d->fetch, (size_t)nc * sizeof *nv);
    if (!nv) return DN_ENOMEM;
    d->fetch = nv; d->capfetch = nc;
  }
  if (!(d->fetch[d->nfetch] = dn_strdup(href))) return DN_ENOMEM;
  d->nfetch++;
  return DN_OK;
}

/* the collection's local copy found (or made) and what changed here listed as operations */
static int coll_begin(DnDav *d)
{
  Coll *c = &d->coll[d->ci];
  DnSection *sec = coll_section(d, c);
  char url[1300];
  u32 local = 0;
  DnBuf doc;
  int i, r = DN_OK;
  char **uids = NULL;
  int nu = 0;
  d->lcal = NULL; d->lbook = NULL;
  ops_clear(d); fetch_clear(d);
  d->pushed = 0;
  dn_url_format(&c->url, url, sizeof url);
  if (sec) {
    local = (u32)dn_kv_int(&sec->kv, "local", 0);
    if (d->kind == K_CAL) d->lcal = dn_cal_get(d->cals, local);
    else d->lbook = dn_book_get(d->ppl, local);
  }
  if (!d->lcal && !d->lbook) {
    /* new to us (or its local copy was removed here: made again, everything fetched) */
    if (d->kind == K_CAL) { if (!(d->lcal = dn_cal_add(d->cals, c->tasks ? DN_CAL_TASKS : DN_CAL_EVENTS, c->name))) return DN_ENOMEM; local = d->lcal->id; }
    else { if (!(d->lbook = dn_book_add(d->ppl, c->name))) return DN_ENOMEM; local = d->lbook->id; }
    if (!sec && !(sec = dn_section_add(d->s, "dav", 0))) return DN_ENOMEM;
    dn_kv_setint(&sec->kv, "account", (long)d->acc);
    dn_kv_set(&sec->kv, "kind", kindname(d));
    dn_kv_set(&sec->kv, "url", url);
    dn_kv_set(&sec->kv, "ctag", NULL);
    dn_kv_set(&sec->kv, "token", NULL);
    {
      char base[24];
      state_name(sec->id, base);
      dn_pim_file_remove(d->s, base, "txt");
    }
  }
  c->sec = sec->id;
  dn_kv_setint(&sec->kv, "local", (long)local);
  dn_kv_setint(&sec->kv, "write", c->write);
  dn_kv_set(&sec->kv, "name", c->name);
  if (c->shared) dn_kv_setint(&sec->kv, "shared", 1);
  dn_store_touch(d->s);
  /* the local copy's name, colour, and read-only when the server says we may not write */
  if (d->lcal) {
    DnSection *cs = dn_section_get(d->s, "calendar", d->lcal->id);
    if (strcmp(d->lcal->name ? d->lcal->name : "", c->name)) dn_cal_rename(d->cals, d->lcal, c->name);
    if (c->color[0]) dn_cal_set_color(d->cals, d->lcal, parse_color(c->color));
    d->lcal->readonly = !c->write;
    if (cs) dn_kv_setint(&cs->kv, "readonly", d->lcal->readonly);
  } else {
    DnSection *bs = dn_section_get(d->s, "addressbook", d->lbook->id);
    d->lbook->readonly = !c->write;
    if (bs) { dn_kv_setint(&bs->kv, "readonly", d->lbook->readonly); dn_kv_set(&bs->kv, "name", c->name); }
    if (strcmp(d->lbook->name ? d->lbook->name : "", c->name)) { char *nm = dn_strdup(c->name); if (nm) { dn_free(d->lbook->name); d->lbook->name = nm; } }
  }
  state_load(d, sec->id);
  if (!c->write) return DN_OK;
  /* what changed here: each UID's copy against the hash it had when last in step */
  dn_buf_init(&doc);
  {
    int total = d->lcal ? d->lcal->n : d->lbook->n;
    if (total && !(uids = (char **)dn_alloc((size_t)total * sizeof *uids))) return DN_ENOMEM;
    for (i = 0; i < total && !r; i++) {
      const char *uid = d->lcal ? d->lcal->item[i]->uid : d->lbook->c[i]->uid;
      DnHash h;
      Res *rr;
      if (!uid || !*uid || uid_listed(uids, nu, uid)) continue;
      if (d->lcal && d->lcal->item[i]->kind == DN_ITEM_FREEBUSY) continue;
      uids[nu++] = (char *)uid;
      if ((r = local_doc(d, uid, &doc, &h))) break;
      rr = res_by_uid(d, uid);
      if (!rr) { char href[1200]; new_href(d, uid, href, sizeof href); r = op_add(d, 0, href, NULL, uid, h, 1); }
      else if (!dn_hash_eq(rr->h, h)) r = op_add(d, 0, rr->href, rr->etag, uid, h, 0);
    }
  }
  for (i = 0; i < d->nres && !r; i++)
    if (d->res[i].uid[0] && !uid_listed(uids, nu, d->res[i].uid)) r = op_add(d, 1, d->res[i].href, d->res[i].etag, d->res[i].uid, d->res[i].h, 0);
  dn_free(uids);
  dn_buf_free(&doc);
  return r;
}

static int prep_op(DnDav *d)
{
  Op *o = &d->ops[d->oi];
  DnUrl u = d->coll[d->ci].url;
  DnHash h;
  int r;
  if ((r = norm_path(o->href, u.path, sizeof u.path))) return r;
  if (o->del) {
    req(d, "DELETE", &u, NULL, NULL);
  } else {
    req(d, "PUT", &u, NULL, d->kind == K_CAL ? "text/calendar; charset=utf-8" : "text/vcard; charset=utf-8");
    if ((r = local_doc(d, o->uid, &d->rq.body, &h))) return r;
    o->h = h;
  }
  if (o->isnew) d->rq.if_none_match = 1;
  else if (o->etag[0]) dn_strlcpy(d->rq.if_match, o->etag, sizeof d->rq.if_match);
  return DN_OK;
}
static void op_answer(DnDav *d)
{
  Op *o = &d->ops[d->oi];
  int st = d->rs.status;
  if (o->del) {
    Res *r = res_by_href(d, o->href);
    if (st / 100 == 2 || st == 404) { if (r) res_drop(d, r); d->n.removed++; d->pushed = 1; }
    else if (st == 412) { d->n.conflicts++; fetch_add(d, o->href); d->pushed = 1; }
    else { d->n.errors++; fail_msg(d, "%s didn't delete an item (%s).", d->coll[d->ci].url.host, st == 403 ? "not allowed" : "refused"); }
    return;
  }
  if (st / 100 == 2) {
    /* without an ETag in the answer the next listing brings the server's copy down once */
    res_set(d, o->href, d->rs.etag, o->uid, o->h);
    d->n.up++;
    d->pushed = 1;
  } else if (st == 412) {
    d->n.conflicts++;
    fetch_add(d, o->href);
    d->pushed = 1;
  } else {
    d->n.errors++;
    fail_msg(d, "%s didn't take a change (status %s).", d->coll[d->ci].url.host, st == 403 ? "403: not allowed" : st == 507 ? "507: no room" : st == 415 ? "415: not a format it takes" : "refused");
  }
}

/* every item of a UID (a series and its exceptions) out of the local calendar */
static void cal_drop_uid(DnDav *d, const char *uid)
{
  int j;
  for (j = d->lcal->n - 1; j >= 0; j--) {
    if (j >= d->lcal->n) { j = d->lcal->n; continue; }
    if (d->lcal->item[j]->uid && !strcmp(d->lcal->item[j]->uid, uid)) dn_cal_delete(d->cals, d->lcal, d->lcal->item[j]->id);
  }
}
static void prep_pull(DnDav *d)
{
  Coll *c = &d->coll[d->ci];
  if (c->has_token && d->synctry < 2) {
    DnSection *sec = dn_section_get(d->s, "dav", c->sec);
    const char *tok = sec && !d->synctry ? dn_kv_get(&sec->kv, "token") : NULL;
    req(d, "REPORT", &c->url, NULL, "application/xml; charset=utf-8");
    body(d, XHEAD "<d:sync-collection xmlns:d=\"DAV:\"><d:sync-token>");
    dn_xml_escape(&d->rq.body, tok ? tok : "");
    body(d, "</d:sync-token><d:sync-level>1</d:sync-level><d:prop><d:getetag/></d:prop></d:sync-collection>");
    d->full = !tok;
  } else {
    req(d, "PROPFIND", &c->url, "1", "application/xml; charset=utf-8");
    body(d, XHEAD "<d:propfind xmlns:d=\"DAV:\"><d:prop><d:getetag/><d:resourcetype/></d:prop></d:propfind>");
    d->full = 1;
  }
}
/* 1: ask again (the token wasn't taken: everything listed instead), else DN_OK or an error */
static int pull_answer(DnDav *d)
{
  Coll *c = &d->coll[d->ci];
  DnDavProps *p = NULL;
  int n = 0, i, sync = c->has_token && d->synctry < 2;
  if (d->rs.status != 207) {
    if (sync && d->synctry == 0 && d->rs.status >= 400 && d->rs.status < 500) { d->synctry = 1; return 1; }   /* the token is too old: from the start */
    if (sync) { d->synctry = 2; return 1; }                                                                 /* no sync-collection after all */
    return DN_EPROTO;
  }
  if (dn_dav_multistatus(d->rs.body.p ? d->rs.body.p : "", d->rs.body.n, &p, &n, d->newtoken, sizeof d->newtoken)) return DN_EPROTO;
  if (!sync) d->newtoken[0] = 0;
  for (i = 0; i < d->nres; i++) d->res[i].seen = 0;
  for (i = 0; i < n; i++) {
    DnUrl u;
    Res *r;
    if (dn_url_resolve(&c->url, p[i].href, &u) || !dn_url_same_origin(&u, &c->url)) continue;
    if (!strcmp(u.path, c->url.path) || strncmp(u.path, c->url.path, strlen(c->url.path))) continue;   /* the collection itself, or outside it */
    if (p[i].coll) continue;
    r = res_by_href(d, u.path);
    if (p[i].status == 404) { if (r) { r->seen = -1; } continue; }
    if (!p[i].ok) continue;
    if (r) r->seen = 1;
    if (!r || strcmp(r->etag, p[i].etag) || !p[i].etag[0]) fetch_add(d, u.path);
  }
  dn_dav_props_free(p, n);
  /* gone from the server: what the listing (all of it) didn't name, or sync-collection's 404s */
  for (i = d->nres - 1; i >= 0; i--) {
    Res *r = &d->res[i];
    if (r->seen == -1 || (d->full && r->seen == 0 && !uid_listed(d->fetch, d->nfetch, r->href))) {
      /* the local copy goes */
      const char *uid = r->uid;
      if (d->lcal) {
        cal_drop_uid(d, uid);
      } else {
        int j;
        for (j = d->lbook->n - 1; j >= 0; j--) if (d->lbook->c[j]->uid && !strcmp(d->lbook->c[j]->uid, uid)) dn_contact_delete(d->ppl, d->lbook, d->lbook->c[j]->id);
      }
      res_drop(d, r);
      d->n.removed++;
    }
  }
  return DN_OK;
}

static void prep_fetch(DnDav *d)
{
  int i;
  req(d, "REPORT", &d->coll[d->ci].url, "1", "application/xml; charset=utf-8");
  if (d->kind == K_CAL) body(d, XHEAD "<c:calendar-multiget" XNS "><d:prop><d:getetag/><c:calendar-data/></d:prop>");
  else body(d, XHEAD "<r:addressbook-multiget" XNS "><d:prop><d:getetag/><r:address-data/></d:prop>");
  for (i = d->fi; i < d->nfetch && i < d->fi + BATCH; i++) body_href(d, d->fetch[i]);
  body(d, d->kind == K_CAL ? "</c:calendar-multiget>" : "</r:addressbook-multiget>");
}

/* the server's copy of one resource replaces ours */
static int apply_cal(DnDav *d, const char *href, const char *etag, const char *data, size_t n)
{
  DnIcal ic;
  int i, k, r;
  const char *uid = NULL;
  Res *old;
  struct { DnCalTime rid; u32 id; } keep[64];
  int nkeep = 0;
  DnBuf doc;
  DnHash h;
  if ((r = dn_ical_read(data, n, &ic))) return r;
  for (i = 0; i < ic.n; i++) if (ic.item[i]->kind != DN_ITEM_FREEBUSY && ic.item[i]->uid) { uid = ic.item[i]->uid; break; }
  if (!uid) { dn_ical_free(&ic); return DN_EFORMAT; }
  /* an href that held another UID: that one's copy goes */
  if ((old = res_by_href(d, href)) && old->uid[0] && strcmp(old->uid, uid)) cal_drop_uid(d, old->uid);
  /* the local ids are kept, so windows showing an item still find it */
  for (k = 0; k < d->lcal->n; k++) {
    DnItem *it = d->lcal->item[k];
    if (it->uid && !strcmp(it->uid, uid) && nkeep < 64) { keep[nkeep].rid = it->rid; keep[nkeep].id = it->id; nkeep++; }
  }
  cal_drop_uid(d, uid);
  {
    char *u = dn_strdup(uid);
    if (!u) { dn_ical_free(&ic); return DN_ENOMEM; }
    for (i = 0; i < ic.n; i++) {
      DnItem *it = ic.item[i];
      u32 nid;
      ic.item[i] = NULL;
      if (it->kind == DN_ITEM_FREEBUSY || !it->uid || strcmp(it->uid, u)) { dn_item_free(it); continue; }
      if (dn_cal_put(d->cals, d->lcal, it, now_of(d), &nid)) continue;
      for (k = 0; k < nkeep; k++)
        if (keep[k].rid.kind == it->rid.kind && (it->rid.kind == DN_CT_NONE || !memcmp(&keep[k].rid.w, &it->rid.w, sizeof it->rid.w))) { it->id = keep[k].id; break; }
    }
    ic.n = 0;
    dn_ical_free(&ic);
    dn_buf_init(&doc);
    r = local_doc(d, u, &doc, &h);
    dn_buf_free(&doc);
    if (!r) r = res_set(d, href, etag, u, h);
    dn_free(u);
  }
  d->lcal->dirty = 1;
  return r;
}
static int apply_card(DnDav *d, const char *href, const char *etag, const char *data, size_t n)
{
  DnContact **v = NULL;
  int cnt = 0, i, r, j;
  DnContact *c;
  Res *old;
  DnBuf doc;
  DnHash h;
  if ((r = dn_vcard_read(data, n, &v, &cnt))) return r;
  if (!cnt) { dn_free(v); return DN_EFORMAT; }
  c = v[0];
  for (i = 1; i < cnt; i++) dn_contact_free(v[i]);
  dn_free(v);
  if (!c->uid) {
    DnHash hh = dn_hash(href, strlen(href));
    char t[40];
    sprintf(t, "dav-%08lx%08lx", (unsigned long)hh.a, (unsigned long)hh.b);
    if (dn_contact_set(&c->uid, t)) { dn_contact_free(c); return DN_ENOMEM; }
  }
  if ((old = res_by_href(d, href)) && old->uid[0] && strcmp(old->uid, c->uid))
    for (j = d->lbook->n - 1; j >= 0; j--) if (d->lbook->c[j]->uid && !strcmp(d->lbook->c[j]->uid, old->uid)) dn_contact_delete(d->ppl, d->lbook, d->lbook->c[j]->id);
  for (j = 0; j < d->lbook->n; j++)
    if (d->lbook->c[j]->uid && !strcmp(d->lbook->c[j]->uid, c->uid)) { c->id = d->lbook->c[j]->id; dn_contact_free(d->lbook->c[j]); d->lbook->c[j] = c; d->lbook->dirty = 1; break; }
  if (j == d->lbook->n && (r = dn_contact_put(d->ppl, d->lbook, c, now_of(d), NULL))) return r;
  dn_buf_init(&doc);
  r = local_doc(d, c->uid, &doc, &h);
  dn_buf_free(&doc);
  if (!r) r = res_set(d, href, etag, c->uid, h);
  return r;
}
static void fetch_answer(DnDav *d)
{
  DnDavProps *p = NULL;
  int n = 0, i;
  Coll *c = &d->coll[d->ci];
  if (d->rs.status != 207 || dn_dav_multistatus(d->rs.body.p ? d->rs.body.p : "", d->rs.body.n, &p, &n, NULL, 0)) {
    d->n.errors++;
    fail_msg(d, "%s didn't send the items asked for.", c->url.host, NULL);
    return;
  }
  for (i = 0; i < n; i++) {
    DnUrl u;
    if (dn_url_resolve(&c->url, p[i].href, &u) || !dn_url_same_origin(&u, &c->url)) continue;
    if (!uid_listed(d->fetch + d->fi, DN_MIN(BATCH, d->nfetch - d->fi), u.path)) continue;   /* only what was asked for */
    if (p[i].ok && p[i].data) {
      int r = d->kind == K_CAL ? apply_cal(d, u.path, p[i].etag, p[i].data, p[i].ndata) : apply_card(d, u.path, p[i].etag, p[i].data, p[i].ndata);
      if (r) d->n.errors++; else d->n.down++;
    }
  }
  dn_dav_props_free(p, n);
}

static void coll_end(DnDav *d)
{
  Coll *c = &d->coll[d->ci];
  DnSection *sec = dn_section_get(d->s, "dav", c->sec);
  if (!sec) return;
  if (!d->coll_failed) {
    dn_kv_set(&sec->kv, "ctag", c->ctag[0] && !d->pushed ? c->ctag : NULL);   /* after our own changes the ctag moved: listed again next time */
    if (d->newtoken[0]) dn_kv_set(&sec->kv, "token", d->newtoken);
    else if (!c->has_token) dn_kv_set(&sec->kv, "token", NULL);
  }
  dn_store_touch(d->s);
  state_save(d, c->sec);
  if (d->lcal) dn_cal_save(d->cals, d->lcal);
  d->n.collections++;
}
static int unchanged(DnDav *d)
{
  Coll *c = &d->coll[d->ci];
  DnSection *sec = dn_section_get(d->s, "dav", c->sec);
  const char *ct = sec ? dn_kv_get(&sec->kv, "ctag") : NULL, *tk = sec ? dn_kv_get(&sec->kv, "token") : NULL;
  if (d->pushed || !sec) return 0;
  if (c->ctag[0] && ct && !strcmp(ct, c->ctag)) return 1;
  if (!c->ctag[0] && c->token[0] && tk && !strcmp(tk, c->token)) return 1;
  return 0;
}

/* ---------------------------------------------------------------- the session's course */
static int kind_on(DnDav *d)
{
  DnAccount *a = dn_account_get(d->s, d->acc);
  if (!a) return 0;
  if (d->kind == K_BOOK && !d->ppl) return 0;
  return (int)dn_kv_int(&a->kv, d->kind == K_CAL ? "dav.cal" : "dav.card", 1) != 0;
}
static const char *shared_line(DnDav *d, int i, char *out, size_t cap)
{
  DnAccount *a = dn_account_get(d->s, d->acc);
  const char *s = a ? dn_kv_get(&a->kv, "dav.shared") : NULL;
  out[0] = 0;
  while (s && *s && i >= 0) {
    const char *e = strchr(s, '\n');
    size_t n = e ? (size_t)(e - s) : strlen(s);
    if (!i) { if (n >= cap) n = cap - 1; memcpy(out, s, n); out[n] = 0; return out; }
    i--;
    s = e ? e + 1 : s + n;
  }
  return NULL;
}

static int run(DnDav *d, int t)
{
  int r;
  PT_BEGIN(d->lc);
  for (d->kind = K_CAL; d->kind <= K_BOOK; d->kind++) {
    if (!kind_on(d)) continue;
    d->kind_failed = 0;
    d->ncoll = 0;
    snprintf(d->prog, sizeof d->prog, "%s", d->kind == K_CAL ? "Calendars" : "Contacts");
    {
      DnAccount *a = dn_account_get(d->s, d->acc);
      const char *h = a ? dn_kv_get(&a->kv, d->kind == K_CAL ? "dav.calhome" : "dav.cardhome") : NULL;
      d->home.host[0] = 0;
      if (h && !d->o.rediscover && dn_url_parse(h, &d->home)) d->home.host[0] = 0;
      if (d->o.rediscover) d->home.host[0] = 0;
    }
    if (!d->home.host[0]) {
      d->cand = 0;
      next_candidate(d);
      for (;;) {
        prep_discover(d);
        PT_CALL(d->lc, r, exchange(d, t));
        if (r) return r;
        r = discover_answer(d);
        if (r <= 0) break;
      }
      if (r < 0) {
        d->n.errors++;
        fail_msg(d, d->kind == K_CAL ? "No calendar server (CalDAV) answered at %s." : "No contacts server (CardDAV) answered at %s.", d->start.host, NULL);
        continue;
      }
      {
        DnAccount *a = dn_account_get(d->s, d->acc);
        char hu[1300];
        dn_url_format(&d->home, hu, sizeof hu);
        if (a) { dn_kv_set(&a->kv, d->kind == K_CAL ? "dav.calhome" : "dav.cardhome", hu); dn_store_touch(d->s); }
      }
    }
    /* the home's collections, then (calendars) the shared ones the user added */
    prep_list(d, &d->home, "1");
    PT_CALL(d->lc, r, exchange(d, t));
    if (r) return r;
    if (list_answer(d, &d->home, 0)) {
      DnAccount *a = dn_account_get(d->s, d->acc);
      d->n.errors++;
      fail_msg(d, "%s didn't list the collections at %s.", d->home.host, d->home.path);
      if (a && d->rs.status == 404) { dn_kv_set(&a->kv, d->kind == K_CAL ? "dav.calhome" : "dav.cardhome", NULL); dn_store_touch(d->s); }   /* looked for again next time */
      continue;
    }
    for (d->sharedi = 0; d->kind == K_CAL; d->sharedi++) {
      {
        char line[1100];
        if (!shared_line(d, d->sharedi, line, sizeof line)) break;
        if (!line[0] || dn_url_resolve(&d->home, line, &d->url)) continue;
      }
      prep_list(d, &d->url, "0");
      PT_CALL(d->lc, r, exchange(d, t));
      if (r) return r;
      if (list_answer(d, &d->url, 1)) { d->n.errors++; fail_msg(d, "The shared calendar at %s%s couldn't be opened.", d->url.host, d->url.path); }
    }
    drop_gone(d);
    for (d->ci = 0; d->ci < d->ncoll; d->ci++) {
      snprintf(d->prog, sizeof d->prog, "%s", d->coll[d->ci].name);
      d->coll_failed = 0;
      d->newtoken[0] = 0;
      if ((r = coll_begin(d))) { d->n.errors++; fail_msg(d, "%s: %s", d->coll[d->ci].name, dn_strerror(r)); continue; }
      for (d->oi = 0; d->oi < d->nops; d->oi++) {
        if (prep_op(d)) continue;
        PT_CALL(d->lc, r, exchange(d, t));
        if (r) return r;
        op_answer(d);
      }
      if (!unchanged(d) || d->nfetch) {
        d->synctry = 0;
        for (;;) {
          prep_pull(d);
          PT_CALL(d->lc, r, exchange(d, t));
          if (r) return r;
          r = pull_answer(d);
          if (r != 1) break;
        }
        if (r) { d->coll_failed = 1; d->n.errors++; fail_msg(d, "%s didn't list what changed in %s.", d->coll[d->ci].url.host, d->coll[d->ci].name); }
        for (d->fi = 0; d->fi < d->nfetch; d->fi += BATCH) {
          prep_fetch(d);
          PT_CALL(d->lc, r, exchange(d, t));
          if (r) return r;
          fetch_answer(d);
        }
      }
      coll_end(d);
    }
  }
  conn_drop(d);
  dn_store_save(d->s);
  if (d->ppl) dn_people_save(d->ppl);
  if (d->cals) dn_cals_save(d->cals);
  PT_END(d->lc);
  return DN_OK;
}

int dn_dav_step(DnDav *d, int timeout_ms)
{
  int r = run(d, timeout_ms);
  if (r != DN_OK && r != DN_EAGAIN) {
    if (!d->err[0]) snprintf(d->err, sizeof d->err, "%s", dn_strerror(r));
    conn_drop(d);
    d->lc = d->xlc = 0;
    /* what came down so far is kept */
    if (d->kind <= K_BOOK && d->ci < d->ncoll && (d->lcal || d->lbook)) state_save(d, d->coll[d->ci].sec);
    dn_store_save(d->s);
  }
  return r;
}
