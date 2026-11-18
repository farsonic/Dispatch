/* util.c - see dn.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "dn.h"

const char *dn_strerror(int err)
{
  switch (err) {
  case DN_OK: return "No error";
  case DN_ENOMEM: return "Not enough memory";
  case DN_EIO: return "A file could not be read or written";
  case DN_EFORMAT: return "The data is damaged or not in the expected format";
  case DN_ENOTFOUND: return "Not found";
  case DN_EAGAIN: return "Not ready yet";
  case DN_ENONET: return "No TCP/IP stack is running";
  case DN_ENOHOST: return "The server's name is not known";
  case DN_ECONNREFUSED: return "The server refused the connection";
  case DN_ETIMEDOUT: return "The server did not answer in time";
  case DN_ECONNRESET: return "The connection was broken";
  case DN_ETLS: return "The secure connection failed";
  case DN_ENOTLS: return "Secure connections need AmiSSL";
  case DN_ECLOSED: return "The server closed the connection";
  case DN_ELIMIT: return "Too large";
  case DN_EINVAL: return "Invalid argument";
  case DN_EBREAK: return "Stopped";
  case DN_EPROTO: return "The server's answer was not understood";
  }
  return "Unknown error";
}

/* ---- allocation */
static long fail_after = -1, nalloc;

void dn_alloc_fail_after(long n) { fail_after = n; }
long dn_alloc_count(void) { return nalloc; }
static int fail_now(void)
{
  nalloc++;
  if (fail_after < 0) return 0;
  if (fail_after == 0) return 1;
  fail_after--;
  return 0;
}
void *dn_alloc(size_t n) { if (fail_now()) return NULL; return malloc(n ? n : 1); }
void *dn_calloc(size_t n, size_t size)
{
  if (size && n > (size_t)-1 / size) return NULL;
  if (fail_now()) return NULL;
  return calloc(n ? n : 1, size ? size : 1);
}
void *dn_realloc(void *p, size_t n) { if (fail_now()) return NULL; return realloc(p, n ? n : 1); }
void dn_free(void *p) { free(p); }
char *dn_strndup(const char *s, size_t n)
{
  char *d;
  if (!s) return NULL;
  if (!(d = (char *)dn_alloc(n + 1))) return NULL;
  memcpy(d, s, n);
  d[n] = 0;
  return d;
}
char *dn_strdup(const char *s) { return s ? dn_strndup(s, strlen(s)) : NULL; }

/* ---- buffers */
void dn_buf_init(DnBuf *b) { b->p = NULL; b->n = b->cap = 0; b->oom = 0; }
int dn_buf_reserve(DnBuf *b, size_t extra)
{
  size_t want, cap;
  char *np;
  if (b->oom) return DN_ENOMEM;
  if (extra > (size_t)-1 / 2 - b->n) goto fail;
  want = b->n + extra + 1;
  if (want <= b->cap) return DN_OK;
  cap = b->cap ? b->cap : 64;
  while (cap < want) cap *= 2;
  if (!(np = (char *)dn_realloc(b->p, cap))) goto fail;
  b->p = np;
  b->cap = cap;
  return DN_OK;
fail:
  /* out of memory: the buffer is empty from now on, so its text and length never disagree */
  b->oom = 1;
  b->n = 0;
  if (b->p) b->p[0] = 0;
  return DN_ENOMEM;
}
int dn_buf_add(DnBuf *b, const void *data, size_t n)
{
  if (dn_buf_reserve(b, n)) return DN_ENOMEM;
  if (n) memcpy(b->p + b->n, data, n);
  b->n += n;
  b->p[b->n] = 0;
  return DN_OK;
}
int dn_buf_addc(DnBuf *b, int c) { char ch = (char)c; return dn_buf_add(b, &ch, 1); }
int dn_buf_adds(DnBuf *b, const char *s) { return dn_buf_add(b, s, strlen(s)); }
int dn_buf_printf(DnBuf *b, const char *fmt, ...)
{
  char tmp[256];
  va_list ap;
  int k;
  va_start(ap, fmt);
  k = vsnprintf(tmp, sizeof tmp, fmt, ap);
  va_end(ap);
  if (k < 0) return DN_EINVAL;
  if ((size_t)k < sizeof tmp) return dn_buf_add(b, tmp, (size_t)k);
  if (dn_buf_reserve(b, (size_t)k)) return DN_ENOMEM;
  va_start(ap, fmt);
  vsnprintf(b->p + b->n, (size_t)k + 1, fmt, ap);
  va_end(ap);
  b->n += (size_t)k;
  return DN_OK;
}
void dn_buf_clear(DnBuf *b) { b->n = 0; if (b->p) b->p[0] = 0; }
char *dn_buf_take(DnBuf *b)
{
  char *p;
  if (b->oom) { dn_buf_free(b); return NULL; }
  if (!b->p && dn_buf_reserve(b, 0)) { dn_buf_free(b); return NULL; }
  b->p[b->n] = 0;
  p = b->p;
  dn_buf_init(b);
  return p;
}
void dn_buf_free(DnBuf *b) { dn_free(b->p); dn_buf_init(b); }
const char *dn_buf_str(const DnBuf *b) { return b->p && !b->oom ? b->p : ""; }

/* ---- strings */
int dn_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int dn_upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
int dn_is_space(int c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
int dn_casecmp(const char *a, const char *b)
{
  for (;; a++, b++) {
    int x = dn_lower((u8)*a), y = dn_lower((u8)*b);
    if (x != y || !x) return x - y;
  }
}
int dn_ncasecmp(const char *a, const char *b, size_t n)
{
  for (; n; n--, a++, b++) {
    int x = dn_lower((u8)*a), y = dn_lower((u8)*b);
    if (x != y || !x) return x - y;
  }
  return 0;
}
int dn_casestarts(const char *s, const char *prefix) { return dn_ncasecmp(s, prefix, strlen(prefix)) == 0; }
const char *dn_memcasemem(const char *hay, size_t hn, const char *needle, size_t nn)
{
  size_t i, j;
  if (!nn) return hay;
  if (nn > hn) return NULL;
  for (i = 0; i + nn <= hn; i++) {
    for (j = 0; j < nn && dn_lower((u8)hay[i + j]) == dn_lower((u8)needle[j]); j++) ;
    if (j == nn) return hay + i;
  }
  return NULL;
}
const char *dn_casestr(const char *hay, const char *needle) { return dn_memcasemem(hay, strlen(hay), needle, strlen(needle)); }
char *dn_trim(char *s)
{
  char *e;
  while (*s == ' ' || *s == '\t') s++;
  e = s + strlen(s);
  while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
  *e = 0;
  return s;
}
size_t dn_strlcpy(char *dst, const char *src, size_t cap)
{
  size_t n = strlen(src);
  if (cap) {
    size_t k = n < cap - 1 ? n : cap - 1;
    memcpy(dst, src, k);
    dst[k] = 0;
  }
  return n;
}

/* ---- UTF-8 */
u32 dn_utf8_next(const char **pp, const char *end)
{
  const u8 *p = (const u8 *)*pp, *e = (const u8 *)end;
  u32 c, min;
  int need, i;
  if (p >= e) return 0;
  c = *p;
  if (c < 0x80) { *pp = (const char *)p + 1; return c; }
  if (c >= 0xC2 && c <= 0xDF) { need = 1; c &= 0x1F; min = 0x80; }
  else if (c >= 0xE0 && c <= 0xEF) { need = 2; c &= 0x0F; min = 0x800; }
  else if (c >= 0xF0 && c <= 0xF4) { need = 3; c &= 0x07; min = 0x10000; }
  else { *pp = (const char *)p + 1; return 0xFFFD; }
  if (e - p <= need) { *pp = (const char *)p + 1; return 0xFFFD; }
  for (i = 1; i <= need; i++) {
    if ((p[i] & 0xC0) != 0x80) { *pp = (const char *)p + 1; return 0xFFFD; }
    c = (c << 6) | (p[i] & 0x3F);
  }
  if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) { *pp = (const char *)p + 1; return 0xFFFD; }
  *pp = (const char *)p + need + 1;
  return c;
}
int dn_utf8_put(DnBuf *b, u32 c)
{
  char t[4];
  if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) c = 0xFFFD;
  if (c < 0x80) return dn_buf_addc(b, (int)c);
  if (c < 0x800) { t[0] = (char)(0xC0 | (c >> 6)); t[1] = (char)(0x80 | (c & 0x3F)); return dn_buf_add(b, t, 2); }
  if (c < 0x10000) {
    t[0] = (char)(0xE0 | (c >> 12)); t[1] = (char)(0x80 | ((c >> 6) & 0x3F)); t[2] = (char)(0x80 | (c & 0x3F));
    return dn_buf_add(b, t, 3);
  }
  t[0] = (char)(0xF0 | (c >> 18)); t[1] = (char)(0x80 | ((c >> 12) & 0x3F));
  t[2] = (char)(0x80 | ((c >> 6) & 0x3F)); t[3] = (char)(0x80 | (c & 0x3F));
  return dn_buf_add(b, t, 4);
}
int dn_utf8_valid(const char *s, size_t n)
{
  const char *p = s, *e = s + n;
  while (p < e) {
    const char *q = p;
    if ((u8)*p < 0x80) { p++; continue; }
    if (dn_utf8_next(&p, e) == 0xFFFD && !(p - q == 3 && (u8)q[0] == 0xEF && (u8)q[1] == 0xBF && (u8)q[2] == 0xBD)) return 0;
  }
  return 1;
}
size_t dn_utf8_cut(const char *s, size_t n, size_t max)
{
  size_t k;
  if (n <= max) return n;
  k = max;
  while (k > 0 && ((u8)s[k] & 0xC0) == 0x80) k--;
  return k;
}

/* ---- hashing */
DnHash dn_hash(const void *data, size_t n)
{
  const u8 *p = (const u8 *)data;
  DnHash h;
  u32 a = 2166136261u, b = 0x9E3779B9u;
  size_t i;
  for (i = 0; i < n; i++) {
    a = (a ^ p[i]) * 16777619u;
    b = (b + p[i]) * 0x01000193u;
    b ^= b >> 15;
    b *= 0x2C1B3C6Du;
  }
  b ^= (u32)n;
  b ^= b >> 13;
  if (n && !a && !b) b = 1;
  h.a = n ? a : 0;
  h.b = n ? b : 0;
  return h;
}
int dn_hash_eq(DnHash x, DnHash y) { return x.a == y.a && x.b == y.b; }
int dn_hash_zero(DnHash x) { return !x.a && !x.b; }

/* ---- random */
static u32 rnd = 2463534242u;
void dn_random_seed(u32 seed) { rnd = seed ? seed : 2463534242u; }
u32 dn_random(void)
{
  rnd ^= rnd << 13;
  rnd ^= rnd >> 17;
  rnd ^= rnd << 5;
  return rnd;
}

/* ---- big-endian */
u32 dn_get32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
u16 dn_get16(const u8 *p) { return (u16)((p[0] << 8) | p[1]); }
void dn_put32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
void dn_put16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
