/* tnef.c - the files inside a winmail.dat (tnef.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "tnef.h"

#define TNEF_SIGNATURE 0x223E9F78u
#define ATT_RENDDATA   0x00069002u   /* attAttachRendData: a new attachment begins */
#define ATT_TITLE      0x00018010u   /* attAttachTitle: its name */
#define ATT_DATA       0x0006800Fu   /* attAttachData: its bytes */
#define ATT_ATTACHMENT 0x00069005u   /* attAttachment: its MAPI properties (PR_ATTACH_LONG_FILENAME) */

static u32 le32(const unsigned char *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static u16 le16(const unsigned char *p) { return (u16)(p[0] | p[1] << 8); }

int dn_tnef_sniff(const char *d, size_t n) { return n >= 6 && le32((const unsigned char *)d) == TNEF_SIGNATURE; }

void dn_tnef_free(DnTnefFile *f, int count)
{
  int i;
  if (!f) return;
  for (i = 0; i < count; i++) dn_free(f[i].name);
  dn_free(f);
}

static char *name_of(const unsigned char *p, size_t n)
{
  size_t k = 0;
  while (k < n && k < 255 && p[k]) k++;
  return k ? dn_strndup((const char *)p, k) : NULL;
}

/* PR_ATTACH_LONG_FILENAME (0x3707, a string: type 0x001E or 0x001F) among the MAPI properties */
static char *long_name(const unsigned char *p, size_t n)
{
  u32 count, i;
  size_t o = 4;
  if (n < 4) return NULL;
  count = le32(p);
  if (count > 1000) return NULL;
  for (i = 0; i < count; i++) {
    u16 type, id;
    u32 vals = 1, v;
    int multi;
    if (o + 4 > n) return NULL;
    type = le16(p + o); id = le16(p + o + 2); o += 4;
    multi = (type & 0x1000) != 0;
    type &= 0x0FFF;
    if (id >= 0x8000) {                            /* a named property: GUID, kind, then a number or a name */
      u32 kind;
      if (o + 20 > n) return NULL;
      kind = le32(p + o + 16); o += 20;
      if (kind == 0) { if (o + 4 > n) return NULL; o += 4; }
      else { u32 l; if (o + 4 > n) return NULL; l = le32(p + o); o += 4; if (l > n - o) return NULL; o += (l + 3) & ~3u; }
    }
    if (multi || type == 0x001E || type == 0x001F || type == 0x0102 || type == 0x000D || type == 0x0048) {
      if (o + 4 > n) return NULL;
      vals = le32(p + o); o += 4;
      if (vals > 1000) return NULL;
    }
    for (v = 0; v < vals; v++) {
      size_t sz;
      switch (type) {
      case 0x0002: case 0x000B: case 0x0003: case 0x0004: sz = 4; break;     /* short, bool, long, float (4 bytes each) */
      case 0x0005: case 0x0006: case 0x0007: case 0x0014: case 0x0040: sz = 8; break;
      case 0x0048: sz = 16; break;
      case 0x001E: case 0x001F: case 0x0102: case 0x000D: {
        u32 l;
        if (o + 4 > n) return NULL;
        l = le32(p + o); o += 4;
        if (l > n - o) return NULL;
        if (id == 0x3707 && type == 0x001E) return name_of(p + o, l);
        if (id == 0x3707 && type == 0x001F) {
          /* UTF-16LE: kept as ASCII, other letters as '_' */
          char t[256]; size_t k = 0, j;
          for (j = 0; j + 1 < l && k < 255; j += 2) { u16 c = le16(p + o + j); if (!c) break; t[k++] = (char)(c >= 0x20 && c < 0x7F ? c : '_'); }
          t[k] = 0;
          return k ? dn_strdup(t) : NULL;
        }
        sz = (l + 3) & ~3u;
        break;
      }
      default: return NULL;                        /* a type it doesn't know: the rest can't be found */
      }
      if (sz > n - o) return NULL;
      o += sz;
    }
  }
  return NULL;
}

int dn_tnef_files(const char *d, size_t n, DnTnefFile **out, int *count)
{
  const unsigned char *p = (const unsigned char *)d;
  size_t o = 6;
  DnTnefFile *v = NULL;
  int k = 0, cur = -1;
  *out = NULL;
  *count = 0;
  if (!dn_tnef_sniff(d, n)) return DN_EFORMAT;
  while (o + 9 <= n) {
    u32 id = le32(p + o + 1), len = le32(p + o + 5);
    const unsigned char *data = p + o + 9;
    u16 sum = 0;
    size_t i;
    if (p[o] != 1 && p[o] != 2) break;
    if (len > n - o - 9 || n - o - 9 - len < 2) break;
    for (i = 0; i < len; i++) sum = (u16)(sum + data[i]);
    if (p[o] == 2) {
      if (id == ATT_RENDDATA) {
        DnTnefFile *nv;
        if (k == DN_TNEF_MAX_FILES) break;
        if (!(nv = (DnTnefFile *)dn_realloc(v, (size_t)(k + 1) * sizeof *nv))) { dn_tnef_free(v, k); return DN_ENOMEM; }
        v = nv;
        memset(&v[k], 0, sizeof v[k]);
        cur = k++;
      } else if (cur >= 0 && sum == le16(data + len)) {
        if (id == ATT_TITLE && !v[cur].name) v[cur].name = name_of(data, len);
        else if (id == ATT_DATA) { v[cur].off = (size_t)(data - p); v[cur].n = len; }
        else if (id == ATT_ATTACHMENT) { char *ln = long_name(data, len); if (ln) { dn_free(v[cur].name); v[cur].name = ln; } }
      }
    }
    o += 9 + len + 2;
  }
  /* only the ones with data; nameless ones get one */
  {
    int j, w = 0;
    for (j = 0; j < k; j++) {
      if (!v[j].n) { dn_free(v[j].name); continue; }
      if (!v[j].name) v[j].name = dn_strdup("attachment.dat");
      v[w++] = v[j];
    }
    k = w;
  }
  if (!k) { dn_free(v); v = NULL; }
  *out = v;
  *count = k;
  return DN_OK;
}
