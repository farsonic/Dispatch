/* draw.h - see draw.c
 * SPDX-License-Identifier: GPL-2.0-only */
#ifndef DISPATCH_DRAW_H
#define DISPATCH_DRAW_H

#include <graphics/rastport.h>
#include <graphics/text.h>

/* s (Latin-1, n bytes or -1 for all) drawn at x, y (its top) as it is, cut to maxw with "...": the width drawn */
LONG dp_text(struct RastPort *rp, struct TextFont *tf, LONG x, LONG y, const char *s, LONG n, LONG maxw, LONG pen);
LONG dp_textlen(struct RastPort *rp, struct TextFont *tf, const char *s);
/* UTF-8 into out as Latin-1 (line breaks as spaces), cut to cap: out */
const char *dp_l1(const char *utf8, char *out, int cap);
LONG dp_cat_pen(ULONG rgb);
void dp_triangle(struct RastPort *rp, LONG x, LONG y, int open, LONG pen);

#endif
