/* transfer.c - see transfer.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "transfer.h"

static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64v(int c)
{
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+' || c == '-') return 62;    /* '-' and '_': the URL-safe alphabet, sometimes seen */
  if (c == '/' || c == '_') return 63;
  return -1;
}

int dn_base64_decode(const char *s, size_t n, DnBuf *out)
{
  u32 acc = 0;
  int nb = 0;
  size_t i;
  if (dn_buf_reserve(out, n / 4 * 3 + 3)) return DN_ENOMEM;
  for (i = 0; i < n; i++) {
    int v = b64v((u8)s[i]);
    if (s[i] == '=') { acc = 0; nb = 0; continue; }   /* padding ends a group; data may go on (joined parts) */
    if (v < 0) continue;
    acc = (acc << 6) | (u32)v;
    nb += 6;
    if (nb >= 8) {
      nb -= 8;
      dn_buf_addc(out, (int)((acc >> nb) & 0xFF));
    }
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

int dn_base64_encode(const void *data, size_t n, int wrap, const char *eol, DnBuf *out)
{
  const u8 *p = (const u8 *)data;
  size_t i;
  int col = 0;
  char q[4];
  if (!eol) eol = "\r\n";
  if (dn_buf_reserve(out, n / 3 * 4 + 4 + (wrap > 0 ? (n / 3 * 4 / (size_t)wrap + 1) * strlen(eol) : 0))) return DN_ENOMEM;
  for (i = 0; i < n; i += 3) {
    u32 v = (u32)p[i] << 16;
    int k = n - i >= 3 ? 3 : (int)(n - i);
    if (k > 1) v |= (u32)p[i + 1] << 8;
    if (k > 2) v |= p[i + 2];
    q[0] = b64[(v >> 18) & 63];
    q[1] = b64[(v >> 12) & 63];
    q[2] = k > 1 ? b64[(v >> 6) & 63] : '=';
    q[3] = k > 2 ? b64[v & 63] : '=';
    dn_buf_add(out, q, 4);
    col += 4;
    if (wrap > 0 && col >= wrap && i + 3 < n) { dn_buf_adds(out, eol); col = 0; }
  }
  if (wrap > 0 && n) dn_buf_adds(out, eol);
  return out->oom ? DN_ENOMEM : DN_OK;
}

static int hexv(int c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

int dn_qp_decode(const char *s, size_t n, DnBuf *out)
{
  size_t i = 0;
  if (dn_buf_reserve(out, n)) return DN_ENOMEM;
  while (i < n) {
    int c = (u8)s[i];
    if (c == '=') {
      size_t j = i + 1;
      int h, l;
      if (j + 1 < n && (h = hexv((u8)s[j])) >= 0 && (l = hexv((u8)s[j + 1])) >= 0) {
        dn_buf_addc(out, h * 16 + l);
        i += 3;
        continue;
      }
      /* a soft line break: '=' then optional spaces, then CRLF or LF (or the end) */
      while (j < n && (s[j] == ' ' || s[j] == '\t')) j++;
      if (j >= n) { i = n; continue; }
      if (s[j] == '\r' && j + 1 < n && s[j + 1] == '\n') { i = j + 2; continue; }
      if (s[j] == '\n' || s[j] == '\r') { i = j + 1; continue; }
      dn_buf_addc(out, '=');   /* not an escape: kept as it is */
      i++;
      continue;
    }
    if (c == ' ' || c == '\t') {
      /* spaces before a line end are padding added in transport (RFC 2045 6.7 rule 3) */
      size_t j = i;
      while (j < n && (s[j] == ' ' || s[j] == '\t')) j++;
      if (j < n && (s[j] == '\r' || s[j] == '\n')) { i = j; continue; }
      dn_buf_add(out, s + i, j - i);
      i = j;
      continue;
    }
    dn_buf_addc(out, c);
    i++;
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* whether byte i of s may stand as it is at column col */
static int qp_literal(const char *s, size_t n, size_t i, int col)
{
  int c = (u8)s[i];
  if (!((c >= 33 && c <= 126 && c != '=') || c == ' ' || c == '\t')) return 0;
  if ((c == ' ' || c == '\t') && (i + 1 == n || s[i + 1] == '\n' || s[i + 1] == '\r')) return 0;
  if (col == 0 && c == '.') return 0;
  if (col == 0 && c == 'F' && n - i >= 5 && !memcmp(s + i, "From ", 5)) return 0;
  return 1;
}

int dn_qp_encode(const char *s, size_t n, int binary, const char *eol, DnBuf *out)
{
  static const char hex[] = "0123456789ABCDEF";
  size_t i;
  int col = 0;
  if (!eol) eol = "\r\n";
  for (i = 0; i < n; i++) {
    int c = (u8)s[i], len;
    if (!binary && (c == '\n' || (c == '\r' && i + 1 < n && s[i + 1] == '\n'))) {
      if (c == '\r') i++;
      dn_buf_adds(out, eol);
      col = 0;
      continue;
    }
    len = qp_literal(s, n, i, col) ? 1 : 3;
    if (col + len > 75) {          /* a soft break keeps lines within 76 with the '=' */
      dn_buf_addc(out, '=');
      dn_buf_adds(out, eol);
      col = 0;
      len = qp_literal(s, n, i, col) ? 1 : 3;
    }
    if (len == 1) dn_buf_addc(out, c);
    else { dn_buf_addc(out, '='); dn_buf_addc(out, hex[c >> 4]); dn_buf_addc(out, hex[c & 15]); }
    col += len;
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

int dn_q_decode(const char *s, size_t n, DnBuf *out)
{
  size_t i;
  for (i = 0; i < n; i++) {
    int h, l;
    if (s[i] == '_') dn_buf_addc(out, ' ');
    else if (s[i] == '=' && i + 2 < n && (h = hexv((u8)s[i + 1])) >= 0 && (l = hexv((u8)s[i + 2])) >= 0) {
      dn_buf_addc(out, h * 16 + l);
      i += 2;
    } else dn_buf_addc(out, (u8)s[i]);
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

int dn_cte_id(const char *name)
{
  char t[24];
  size_t k = 0;
  if (!name) return CTE_7BIT;
  while (*name == ' ' || *name == '\t' || *name == '"') name++;
  while (*name && *name != ' ' && *name != ';' && *name != '"' && k < sizeof t - 1) t[k++] = (char)dn_lower((u8)*name++);
  t[k] = 0;
  if (!k || !strcmp(t, "7bit")) return CTE_7BIT;
  if (!strcmp(t, "8bit")) return CTE_8BIT;
  if (!strcmp(t, "binary")) return CTE_BINARY;
  if (!strcmp(t, "quoted-printable")) return CTE_QP;
  if (!strcmp(t, "base64")) return CTE_BASE64;
  if (!strcmp(t, "x-uuencode") || !strcmp(t, "x-uue") || !strcmp(t, "uuencode")) return CTE_UUENCODE;
  return CTE_OTHER;
}

/* uuencoded data: "begin mode name" lines, then length-prefixed lines, then "end" */
static int uu_decode(const char *s, size_t n, DnBuf *out)
{
  size_t i = 0;
  int started = 0;
  while (i < n) {
    size_t e = i;
    while (e < n && s[e] != '\n') e++;
    if (!started) { if (e - i >= 6 && !memcmp(s + i, "begin ", 6)) started = 1; }
    else if (e - i >= 3 && !memcmp(s + i, "end", 3)) break;
    else if (e > i) {
      int len = ((u8)s[i] - 32) & 63, k;
      size_t j = i + 1;
      for (k = 0; k < len && j + 3 < e + 1; j += 4) {
        int a = ((j < e ? (u8)s[j] : 32) - 32) & 63, b = ((j + 1 < e ? (u8)s[j + 1] : 32) - 32) & 63;
        int c = ((j + 2 < e ? (u8)s[j + 2] : 32) - 32) & 63, d = ((j + 3 < e ? (u8)s[j + 3] : 32) - 32) & 63;
        if (k++ < len) dn_buf_addc(out, (a << 2) | (b >> 4));
        if (k++ < len) dn_buf_addc(out, ((b & 15) << 4) | (c >> 2));
        if (k++ < len) dn_buf_addc(out, ((c & 3) << 6) | d);
        if (j + 4 > e) break;
      }
    }
    i = e + 1;
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

int dn_cte_decode(int cte, const char *s, size_t n, DnBuf *out)
{
  switch (cte) {
  case CTE_QP: return dn_qp_decode(s, n, out);
  case CTE_BASE64: return dn_base64_decode(s, n, out);
  case CTE_UUENCODE: return uu_decode(s, n, out);
  }
  return dn_buf_add(out, s, n);
}
