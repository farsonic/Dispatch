/* pki_util.c - Folio's byte buffer on Dispatch's allocator (pki_util.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "pki_util.h"
#include "crypto.h"

void buf_init(Buf *b) { memset(b, 0, sizeof *b); }
void buf_free(Buf *b) { dn_free(b->data); memset(b, 0, sizeof *b); }
int buf_reserve(Buf *b, size_t extra)
{
  size_t need, cap;
  char *p;
  if (b->oom) return 0;
  need = b->len + extra + 1;
  if (need <= b->cap) return 1;
  cap = b->cap ? b->cap : 64;
  while (cap < need) cap *= 2;
  if (!(p = (char *)dn_realloc(b->data, cap))) { b->oom = 1; return 0; }
  b->data = p;
  b->cap = cap;
  return 1;
}
void buf_add(Buf *b, const void *p, size_t n)
{
  if (!n || !buf_reserve(b, n)) return;
  memcpy(b->data + b->len, p, n);
  b->len += n;
  b->data[b->len] = 0;
}
void buf_addc(Buf *b, int c) { char x = (char)c; buf_add(b, &x, 1); }
void buf_adds(Buf *b, const char *s) { buf_add(b, s, strlen(s)); }
char *buf_take(Buf *b)
{
  char *p = b->data;
  if (!p && !b->oom && (p = (char *)dn_alloc(1))) p[0] = 0;
  memset(b, 0, sizeof *b);
  return p;
}
int utf8_put(char *out, u32 cp)
{
  if (cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) cp = 0xFFFD;
  if (cp < 0x80) { out[0] = (char)cp; return 1; }
  if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 63)); return 2; }
  if (cp < 0x10000) { out[0] = (char)(0xE0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 63)); out[2] = (char)(0x80 | (cp & 63)); return 3; }
  out[0] = (char)(0xF0 | (cp >> 18)); out[1] = (char)(0x80 | ((cp >> 12) & 63)); out[2] = (char)(0x80 | ((cp >> 6) & 63)); out[3] = (char)(0x80 | (cp & 63));
  return 4;
}
void pdf_random(u8 *out, size_t n, const u8 *seed, size_t sn)
{
  u8 h[32];
  size_t i;
  sha256(seed, sn, h);
  for (i = 0; i < n; i++) out[i] = (u8)(h[i % 32] ^ dn_random());
}
