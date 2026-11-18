/*
 * rlayout.h - the reading pane's text laid out, without drawing: a message's DnDoc (core/html.h:
 * blocks of styled runs, from HTML or plain text) broken into lines that fit a width, with quote
 * depth (drawn as bars at the left, as Outlook draws quoted text), list markers, headings, rules,
 * pictures (a framed box with their alt text: pictures are never fetched) and links (where they
 * go is shown as the pointer passes them). The text is turned into Latin-1 once, here, for the
 * Amiga's fonts. Measuring is the front end's (a function given the style), so the layout is
 * tested natively with made-up widths and drawn by readmui.c with the real fonts.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_RLAYOUT_H
#define DISPATCH_RLAYOUT_H

#include "../core/html.h"

typedef struct RlMetrics {
  long (*textw)(void *ctx, int style, const char *s, int n);   /* Latin-1 text's width in a style (DN_ST_) */
  int (*fonth)(void *ctx, int style);                          /* a line's height in that style */
  /* (round 4, may be NULL) the size picture i (DnDoc.images) is drawn at: 1, or 0 when it isn't
     drawn (on the web, or no datatype reads it): then a framed box with its alt text */
  int (*imgsize)(void *ctx, int image, int *w, int *h);
  void *ctx;
} RlMetrics;

typedef struct RlSeg {
  int off, len;              /* in RlLayout.text (Latin-1) */
  short x, w;                /* from the pane's left */
  unsigned short style;      /* DN_ST_ */
  short link;                /* DnDoc.links index, -1 */
  unsigned int color, bg;    /* 0xRRGGBB | DN_COLOR_SET, or 0 */
} RlSeg;

enum { RL_TEXT, RL_RULE, RL_IMAGE };
typedef struct RlLine {
  long y; short h;
  unsigned char kind, quote; /* RL_; quote depth (bars) */
  short x0;                  /* where its text starts (after quotes, indent and a list marker) */
  short image;               /* RL_IMAGE: DnDoc.images index */
  char mark[8]; short markx; /* a list item's bullet or number, on its first line */
  int seg, nseg;
  unsigned int bg;           /* the block's background, 0 none */
  unsigned char heading;     /* its block's heading level */
} RlLine;

typedef struct RlLayout {
  char *text; int ntext, captext;
  RlLine *line; int nline, capline;
  RlSeg *seg; int nseg, capseg;
  long height; int width;
  const DnDoc *doc;
} RlLayout;

#define RL_QUOTE_STEP 10     /* pixels per quote level (a bar and room) */
#define RL_INDENT_STEP 16    /* per list or definition level */
#define RL_MARGIN 6

void rl_init(RlLayout *l);
void rl_free(RlLayout *l);
/* d laid out in width pixels: DN_OK or DN_ENOMEM (the layout is then empty) */
int  rl_layout(RlLayout *l, const DnDoc *d, int width, const RlMetrics *m);
int  rl_line_at(const RlLayout *l, long y);              /* -1 outside */
int  rl_link_at(const RlLayout *l, int x, long y);       /* the link under x, y, -1 none */
/* the laid-out text of lines a..b as plain text (for Copy), new string */
char *rl_text(const RlLayout *l, int a, int b);

#endif
