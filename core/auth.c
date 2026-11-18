/* auth.c - server settings, SASL and APOP (auth.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "auth.h"
#include "transfer.h"

static const char *const mechs[] = { "auto", "plain", "login", "xoauth2", "apop", "user" };

int dn_auth_mech_id(const char *name)
{
  int i;
  if (!name) return DN_AUTH_AUTO;
  for (i = 0; i < 6; i++) if (!dn_casecmp(name, mechs[i])) return i;
  return DN_AUTH_AUTO;
}
const char *dn_auth_mech_name(int mech) { return mech >= 0 && mech < 6 ? mechs[mech] : "auto"; }

int dn_server_of(const DnAccount *a, const char *proto, DnServer *out)
{
  char key[32];
  const char *v;
  long port;
  memset(out, 0, sizeof *out);
  snprintf(key, sizeof key, "%s.host", proto);
  if (!(v = dn_kv_get(&a->kv, key)) || !*v) return DN_ENOTFOUND;
  dn_strlcpy(out->host, v, sizeof out->host);
  snprintf(key, sizeof key, "%s.tls", proto);
  v = dn_kv_get(&a->kv, key);
  snprintf(key, sizeof key, "%s.port", proto);
  port = dn_kv_int(&a->kv, key, 0);
  if (v && !dn_casecmp(v, "none")) return DN_ETLS;
  if (v && !dn_casecmp(v, "starttls")) out->tls = DN_TLS_STARTTLS;
  else if (v && !dn_casecmp(v, "tls")) out->tls = DN_TLS_IMPLICIT;
  else out->tls = (port == 143 || port == 587 || port == 25 || port == 110) ? DN_TLS_STARTTLS : DN_TLS_IMPLICIT;
  if (port <= 0 || port > 65535) {
    int imp = out->tls == DN_TLS_IMPLICIT;
    if (!strcmp(proto, "imap")) port = imp ? 993 : 143;
    else if (!strcmp(proto, "smtp")) port = imp ? 465 : 587;
    else port = imp ? 995 : 110;
  }
  out->port = (u16)port;
  out->verify = dn_kv_int(&a->kv, "tls.verify", 1) != 0;
  snprintf(key, sizeof key, "%s.user", proto);
  if ((v = dn_kv_get(&a->kv, key))) dn_strlcpy(out->user, v, sizeof out->user);
  snprintf(key, sizeof key, "%s.auth", proto);
  out->mech = dn_auth_mech_id(dn_kv_get(&a->kv, key));
  return DN_OK;
}

int dn_server_connect(DnNet *net, const DnServer *sv, DnConn **c)
{
  DnNetOpts o;
  memset(&o, 0, sizeof o);
  o.tls = sv->tls == DN_TLS_IMPLICIT ? DN_TLS_IMPLICIT : DN_TLS_NONE;
  o.verify = sv->verify;
  o.ca_file = sv->ca_file;
  return dn_conn_open(net, sv->host, sv->port, &o, c);
}

const char *dn_auth_user(const DnAuth *au, const DnServer *sv, const DnAccount *a)
{
  if (au && au->user && *au->user) return au->user;
  if (sv && sv->user[0]) return sv->user;
  return a && a->address ? a->address : "";
}

int dn_b64_of(const char *s, DnBuf *b64) { return dn_base64_encode(s, strlen(s), 0, "", b64); }

int dn_sasl_plain(const char *user, const char *pass, DnBuf *b64)
{
  DnBuf t;
  int r;
  dn_buf_init(&t);
  dn_buf_addc(&t, 0);
  dn_buf_adds(&t, user);
  dn_buf_addc(&t, 0);
  dn_buf_adds(&t, pass ? pass : "");
  r = t.oom ? DN_ENOMEM : dn_base64_encode(t.p, t.n, 0, "", b64);
  /* the password is not left lying in memory */
  if (t.p) memset(t.p, 0, t.cap);
  dn_buf_free(&t);
  return r;
}

int dn_sasl_xoauth2(const char *user, const char *token, DnBuf *b64)
{
  DnBuf t;
  int r;
  dn_buf_init(&t);
  dn_buf_printf(&t, "user=%s\001auth=Bearer ", user);
  dn_buf_adds(&t, token ? token : "");
  dn_buf_adds(&t, "\001\001");
  r = t.oom ? DN_ENOMEM : dn_base64_encode(t.p, t.n, 0, "", b64);
  if (t.p) memset(t.p, 0, t.cap);
  dn_buf_free(&t);
  return r;
}

/* ---- MD5, written from RFC 1321's description */
typedef struct { u32 h[4]; u32 len_lo, len_hi; u8 buf[64]; u32 nbuf; } Md5;

static u32 rol(u32 x, int c) { return (x << c) | (x >> (32 - c)); }

static void md5_block(Md5 *m, const u8 *p)
{
  static const u32 K[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
  static const u8 S[16] = { 7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21 };
  u32 w[16], a = m->h[0], b = m->h[1], c = m->h[2], d = m->h[3];
  int i;
  for (i = 0; i < 16; i++) w[i] = (u32)p[i * 4] | ((u32)p[i * 4 + 1] << 8) | ((u32)p[i * 4 + 2] << 16) | ((u32)p[i * 4 + 3] << 24);
  for (i = 0; i < 64; i++) {
    u32 f, t;
    int g;
    if (i < 16) { f = (b & c) | (~b & d); g = i; }
    else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
    else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
    else { f = c ^ (b | ~d); g = (7 * i) & 15; }
    t = d;
    d = c;
    c = b;
    b = b + rol(a + f + K[i] + w[g], S[(i / 16) * 4 + (i & 3)]);
    a = t;
  }
  m->h[0] += a; m->h[1] += b; m->h[2] += c; m->h[3] += d;
}

static void md5_add(Md5 *m, const u8 *p, size_t n)
{
  u32 lo = m->len_lo + (u32)(n << 3);
  if (lo < m->len_lo) m->len_hi++;
  m->len_hi += (u32)((n >> 29) & 0x7);
  m->len_lo = lo;
  while (n) {
    u32 k = 64 - m->nbuf;
    if (k > n) k = (u32)n;
    memcpy(m->buf + m->nbuf, p, k);
    m->nbuf += k;
    p += k;
    n -= k;
    if (m->nbuf == 64) { md5_block(m, m->buf); m->nbuf = 0; }
  }
}

void dn_md5(const void *data, size_t n, u8 out[16])
{
  Md5 m;
  u8 pad[72], len[8];
  u32 lo, hi, padn;
  int i;
  memset(&m, 0, sizeof m);
  m.h[0] = 0x67452301; m.h[1] = 0xefcdab89; m.h[2] = 0x98badcfe; m.h[3] = 0x10325476;
  md5_add(&m, (const u8 *)data, n);
  lo = m.len_lo; hi = m.len_hi;
  for (i = 0; i < 4; i++) { len[i] = (u8)(lo >> (8 * i)); len[4 + i] = (u8)(hi >> (8 * i)); }
  memset(pad, 0, sizeof pad);
  pad[0] = 0x80;
  padn = m.nbuf < 56 ? 56 - m.nbuf : 120 - m.nbuf;
  md5_add(&m, pad, padn);
  md5_add(&m, len, 8);
  for (i = 0; i < 16; i++) out[i] = (u8)(m.h[i / 4] >> (8 * (i & 3)));
}

void dn_apop_digest(const char *timestamp, size_t tn, const char *pass, char hex[33])
{
  DnBuf t;
  u8 d[16];
  int i;
  dn_buf_init(&t);
  dn_buf_add(&t, timestamp, tn);
  dn_buf_adds(&t, pass ? pass : "");
  dn_md5(t.p ? t.p : "", t.n, d);
  if (t.p) memset(t.p, 0, t.cap);
  dn_buf_free(&t);
  for (i = 0; i < 16; i++) sprintf(hex + 2 * i, "%02x", d[i]);
  hex[32] = 0;
}
