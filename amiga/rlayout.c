/* rlayout.c - see rlayout.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "rlayout.h"
#include "../core/charset.h"

void rl_init(RlLayout *l) { memset(l, 0, sizeof *l); }
void rl_free(RlLayout *l) { dn_free(l->text); dn_free(l->line); dn_free(l->seg); memset(l, 0, sizeof *l); }

static int grow(void **p, int *cap, int want, size_t size)
{
  void *n;
  int c;
  if (want <= *cap) return 1;
  c = *cap ? *cap : 256;
  while (c < want) c *= 2;
  if (!(n = dn_realloc(*p, (size_t)c * size))) return 0;
  *p = n; *cap = c;
  return 1;
}

typedef struct {
  RlLayout *l; const RlMetrics *m; int oom;
  long y; int cur;           /* the line being filled (-1 none) */
  int x, xmax, x0;
} St;

static RlLine *new_line(St *s, int kind, int quote, int x0, unsigned int bg, int heading)
{
  RlLayout *l = s->l;
  RlLine *ln;
  if (!grow((void **)&l->line, &l->capline, l->nline + 1, sizeof *l->line)) { s->oom = 1; return NULL; }
  ln = &l->line[l->nline];
  memset(ln, 0, sizeof *ln);
  ln->y = s->y; ln->kind = (unsigned char)kind; ln->quote = (unsigned char)quote; ln->x0 = (short)x0;
  ln->seg = l->nseg; ln->image = -1; ln->bg = bg; ln->heading = (unsigned char)heading;
  ln->h = (short)s->m->fonth(s->m->ctx, 0);
  s->cur = l->nline++;
  s->x = x0;
  return ln;
}
static void end_line(St *s)
{
  if (s->cur < 0) return;
  s->y += s->l->line[s->cur].h;
  s->cur = -1;
}
static void put(St *s, int off, int len, int w, int style, int link, unsigned int color, unsigned int bg)
{
  RlLayout *l = s->l;
  RlLine *ln = &l->line[s->cur];
  RlSeg *sg;
  int h;
  /* joined to the segment before when it continues it */
  if (ln->nseg) {
    sg = &l->seg[l->nseg - 1];
    if (sg->off + sg->len == off && sg->style == style && sg->link == link && sg->color == color && sg->bg == bg && sg->x + sg->w == s->x) {
      sg->len += len; sg->w = (short)(sg->w + w); s->x += w;
      return;
    }
  }
  if (!grow((void **)&l->seg, &l->capseg, l->nseg + 1, sizeof *l->seg)) { s->oom = 1; return; }
  sg = &l->seg[l->nseg++];
  sg->off = off; sg->len = len; sg->x = (short)s->x; sg->w = (short)w; sg->style = (unsigned short)style;
  sg->link = (short)link; sg->color = color; sg->bg = bg;
  ln->nseg++;
  h = s->m->fonth(s->m->ctx, style);
  if (h > ln->h) ln->h = (short)h;
  s->x += w;
}

/* the block's text into lines: words go where they fit; a word wider than the line is cut */
static void flow(St *s, const DnBlock *b, const int *roff, const int *rlen, int x0, int quote, int heading, int pre)
{
  const DnDoc *d = s->l->doc;
  const char *t = s->l->text;
  u32 r;
  for (r = b->run; r < b->run + b->nrun && !s->oom; r++) {
    const DnRun *run = &d->runs[r];
    int style = run->style | (heading && heading <= 2 ? DN_ST_BOLD | DN_ST_BIG : heading ? DN_ST_BOLD : 0) | (pre ? DN_ST_MONO : 0);
    int p = roff[r], e = roff[r] + rlen[r];
    while (p < e && !s->oom) {
      int q = p, w;
      if (t[p] == '\n') { end_line(s); new_line(s, RL_TEXT, quote, x0, b->bg, heading); p++; continue; }
      /* a word and the spaces after it */
      if (pre) while (q < e && t[q] != '\n') q++;
      else {
        while (q < e && t[q] != ' ' && t[q] != '\n') q++;
        while (q < e && t[q] == ' ') q++;
      }
      w = (int)s->m->textw(s->m->ctx, style, t + p, q - p);
      if (s->x + w > s->xmax && s->x > x0) {
        /* trailing spaces may hang over the edge */
        int k = q;
        while (k > p && t[k - 1] == ' ') k--;
        if (k > p && s->x + s->m->textw(s->m->ctx, style, t + p, k - p) <= s->xmax) { put(s, p, q - p, w, style, run->link, run->color, run->bg); p = q; continue; }
        end_line(s); new_line(s, RL_TEXT, quote, x0, b->bg, heading);
        if (!pre) { while (p < q && t[p] == ' ') p++; if (p == q) continue; w = (int)s->m->textw(s->m->ctx, style, t + p, q - p); }
      }
      if (s->x + w > s->xmax && (pre || s->x == x0)) {
        /* too wide for a line of its own: as many letters as fit (at least one) */
        int n = 1;
        while (p + n < q && s->x + s->m->textw(s->m->ctx, style, t + p, n + 1) <= s->xmax) n++;
        w = (int)s->m->textw(s->m->ctx, style, t + p, n);
        put(s, p, n, w, style, run->link, run->color, run->bg);
        p += n;
        if (p < q && !pre) { end_line(s); new_line(s, RL_TEXT, quote, x0, b->bg, heading); }
        else if (pre && p < q) { end_line(s); new_line(s, RL_TEXT, quote, x0, b->bg, heading); }
        continue;
      }
      put(s, p, q - p, w, style, run->link, run->color, run->bg);
      p = q;
    }
  }
}

int rl_layout(RlLayout *l, const DnDoc *d, int width, const RlMetrics *m)
{
  St s;
  int i, *roff = NULL, *rlen = NULL, lh = m->fonth(m->ctx, 0);
  DnBuf tb;
  l->nline = l->nseg = l->ntext = 0; l->height = 0; l->width = width; l->doc = d;
  if (!d) return DN_OK;
  /* the text in Latin-1, run by run */
  dn_buf_init(&tb);
  if (d->nruns && (!(roff = (int *)dn_alloc((size_t)d->nruns * sizeof *roff)) || !(rlen = (int *)dn_alloc((size_t)d->nruns * sizeof *rlen)))) goto oom;
  for (i = 0; i < d->nruns; i++) {
    size_t before = tb.n;
    const DnRun *r = &d->runs[i];
    u32 off = r->off <= d->text.n ? r->off : (u32)d->text.n, len = r->len <= d->text.n - off ? r->len : (u32)(d->text.n - off);
    roff[i] = (int)before;
    dn_utf8_to_latin1(d->text.p ? d->text.p + off : "", len, &tb);
    rlen[i] = (int)(tb.n - before);
  }
  if (tb.oom) goto oom;
  dn_free(l->text);
  l->ntext = (int)tb.n; l->captext = (int)tb.n;
  l->text = dn_buf_take(&tb);
  if (!l->text) goto oom;
  memset(&s, 0, sizeof s);
  s.l = l; s.m = m; s.cur = -1; s.y = RL_MARGIN;
  for (i = 0; i < d->nblocks && !s.oom; i++) {
    const DnBlock *b = &d->blocks[i];
    int x0 = RL_MARGIN + b->quote * RL_QUOTE_STEP + b->indent * RL_INDENT_STEP, xm, bfirst = l->nline;
    RlLine *ln;
    if (b->space && i) s.y += lh / 2;
    if (b->kind == DN_BK_ITEM) x0 += b->level > 1 ? (b->level - 1) * RL_INDENT_STEP : 0;
    xm = width - RL_MARGIN;
    if (x0 > xm - 40) x0 = xm - 40 > RL_MARGIN ? xm - 40 : RL_MARGIN;
    s.xmax = xm; s.x0 = x0;
    switch (b->kind) {
    case DN_BK_RULE:
      if ((ln = new_line(&s, RL_RULE, b->quote, x0, 0, 0))) { ln->h = (short)(lh / 2 + 3); end_line(&s); }
      continue;
    case DN_BK_IMAGE:
      if ((ln = new_line(&s, RL_IMAGE, b->quote, x0, 0, 0))) {
        const DnImage *im = b->image >= 0 && b->image < d->nimages ? &d->images[b->image] : NULL;
        int h = im && im->height > 0 ? im->height : 2 * lh + 4, pw = 0, ph = 0;
        if (m->imgsize && m->imgsize(m->ctx, b->image, &pw, &ph) && ph > 0) h = ph + 4;   /* drawn: as tall as it is */
        else {
          if (h < lh + 6) h = lh + 6;
          if (h > 4 * lh) h = 4 * lh;                    /* a box for it, not its size: it isn't drawn */
        }
        ln->h = (short)h; ln->image = b->image;
        end_line(&s);
      }
      continue;
    case DN_BK_ITEM: {
      char mk[8];
      int mw;
      if (b->number) snprintf(mk, sizeof mk, "%d.", b->number); else { mk[0] = (char)0xB7; mk[1] = 0; }
      mw = (int)m->textw(m->ctx, 0, mk, (int)strlen(mk));
      if (!(ln = new_line(&s, RL_TEXT, b->quote, x0 + (mw + 6 > 14 ? mw + 6 : 14), b->bg, 0))) break;
      memcpy(ln->mark, mk, sizeof mk); ln->markx = (short)x0;
      flow(&s, b, roff, rlen, ln->x0, b->quote, 0, 0);
      break;
    }
    default:
      if (!new_line(&s, RL_TEXT, b->quote, x0, b->bg, b->kind == DN_BK_HEADING ? (b->level ? b->level : 1) : 0)) break;
      flow(&s, b, roff, rlen, x0, b->quote, b->kind == DN_BK_HEADING ? (b->level ? b->level : 1) : 0, b->kind == DN_BK_PRE);
    }
    /* centred and right-aligned blocks: their lines moved over */
    if (b->align != DN_AL_LEFT && s.cur >= 0) {
      int k;
      for (k = bfirst; k <= s.cur; k++) {
        RlLine *li = &l->line[k];
        int right = li->nseg ? l->seg[li->seg + li->nseg - 1].x + l->seg[li->seg + li->nseg - 1].w : li->x0, dx, j;
        dx = b->align == DN_AL_CENTER ? (xm - right) / 2 : xm - right;
        if (dx > 0) for (j = 0; j < li->nseg; j++) l->seg[li->seg + j].x = (short)(l->seg[li->seg + j].x + dx);
      }
    }
    end_line(&s);
  }
  l->height = s.y + RL_MARGIN;
  dn_free(roff); dn_free(rlen);
  if (s.oom) { l->nline = l->nseg = 0; l->height = 0; return DN_ENOMEM; }
  return DN_OK;
oom:
  dn_buf_free(&tb); dn_free(roff); dn_free(rlen);
  l->nline = l->nseg = 0;
  return DN_ENOMEM;
}

int rl_line_at(const RlLayout *l, long y)
{
  int lo = 0, hi = l->nline - 1;
  if (!l->nline || y < l->line[0].y) return -1;
  while (lo < hi) {
    int mid = (lo + hi + 1) / 2;
    if (l->line[mid].y <= y) lo = mid; else hi = mid - 1;
  }
  return y < l->line[lo].y + l->line[lo].h ? lo : -1;
}
int rl_link_at(const RlLayout *l, int x, long y)
{
  int k = rl_line_at(l, y), j;
  if (k < 0) return -1;
  for (j = 0; j < l->line[k].nseg; j++) {
    const RlSeg *s = &l->seg[l->line[k].seg + j];
    if (x >= s->x && x < s->x + s->w) return s->link;
  }
  if (l->line[k].kind == RL_IMAGE && l->doc && l->line[k].image >= 0 && l->line[k].image < l->doc->nimages) return l->doc->images[l->line[k].image].link;
  return -1;
}
char *rl_text(const RlLayout *l, int a, int b)
{
  DnBuf o;
  int k, j;
  dn_buf_init(&o);
  if (a < 0) a = 0;
  if (b >= l->nline) b = l->nline - 1;
  for (k = a; k <= b; k++) {
    const RlLine *ln = &l->line[k];
    for (j = 0; j < ln->quote; j++) dn_buf_adds(&o, "> ");
    if (ln->mark[0]) { dn_buf_adds(&o, ln->mark); dn_buf_addc(&o, ' '); }
    for (j = 0; j < ln->nseg; j++) dn_buf_add(&o, l->text + l->seg[ln->seg + j].off, (size_t)l->seg[ln->seg + j].len);
    if (k < b) dn_buf_addc(&o, '\n');
  }
  return dn_buf_take(&o);
}
