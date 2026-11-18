/*
 * draw.c - drawing helpers Dispatch's classes share: text from mail drawn as it is (cs_text
 * translates what it draws; a subject must never be "translated"), cut to a width with "...", UTF-8
 * turned into Latin-1 into a small buffer without allocating, and a category's colour mapped to the
 * nearest of the theme's coloured pens.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <proto/graphics.h>
#include "dispatch.h"
#include "draw.h"
#include "cs_theme.h"
#include "../core/charset.h"

LONG dp_text(struct RastPort *rp, struct TextFont *tf, LONG x, LONG y, const char *s, LONG n, LONG maxw, LONG pen)
{
  struct TextExtent te;
  ULONG fit;
  LONG w, dots;
  if (n < 0) n = (LONG)strlen(s);
  SetFont(rp, tf);
  SetSoftStyle(rp, 0, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
  SetAPen(rp, pen);
  SetDrMd(rp, JAM1);
  if (maxw <= 0 || n <= 0) return 0;
  w = TextLength(rp, (STRPTR)s, (ULONG)n);
  Move(rp, x, y + tf->tf_Baseline);
  if (w <= maxw) { Text(rp, (STRPTR)s, (ULONG)n); return w; }
  dots = TextLength(rp, (STRPTR)"...", 3);
  fit = maxw > dots ? TextFit(rp, (STRPTR)s, (ULONG)n, &te, NULL, 1, (ULONG)(maxw - dots), 200) : 0;
  Text(rp, (STRPTR)s, fit);
  if (maxw >= dots) Text(rp, (STRPTR)"...", 3);
  return TextLength(rp, (STRPTR)s, fit) + (maxw >= dots ? dots : 0);
}
LONG dp_textlen(struct RastPort *rp, struct TextFont *tf, const char *s)
{
  SetFont(rp, tf);
  return TextLength(rp, (STRPTR)s, (ULONG)strlen(s));
}
const char *dp_l1(const char *utf8, char *out, int cap)
{
  const char *p = utf8, *e;
  int k = 0;
  if (!utf8) { out[0] = 0; return out; }
  e = p + strlen(p);
  while (p < e && k < cap - 1) {
    u32 cp = dn_utf8_next(&p, e);
    char b[8];
    int n, i;
    if (cp == '\n' || cp == '\r' || cp == '\t') { out[k++] = ' '; continue; }
    n = dn_cp_latin1(cp, b);
    for (i = 0; i < n && k < cap - 1; i++) out[k++] = b[i];
  }
  out[k] = 0;
  return out;
}
LONG dp_cat_pen(ULONG rgb)
{
  static const int tok[] = { CS_T_RED, CS_T_ORANGE, CS_T_YELLOW, CS_T_GREEN, CS_T_ACCENT, CS_T_DIM };
  long best = 0x7FFFFFFF;
  int i, bi = 0;
  for (i = 0; i < 6; i++) {
    ULONG c = cs_theme_rgb(tok[i]);
    long dr = (long)((rgb >> 16) & 255) - (long)((c >> 16) & 255), dg = (long)((rgb >> 8) & 255) - (long)((c >> 8) & 255), db = (long)(rgb & 255) - (long)(c & 255);
    long d = dr * dr + dg * dg + db * db;
    if (d < best) { best = d; bi = i; }
  }
  return cs_pen(tok[bi]);
}
void dp_triangle(struct RastPort *rp, LONG x, LONG y, int open, LONG pen)
{
  /* a small triangle, 7 wide: pointing right (closed) or down (open) */
  int i;
  SetAPen(rp, pen);
  for (i = 0; i < 4; i++) {
    if (open) { Move(rp, x + i, y + i); Draw(rp, x + 6 - i, y + i); }
    else { Move(rp, x + i, y + i); Draw(rp, x + i, y + 6 - i); }
  }
}
