/*
 * editmui.c - the composer's text (Cornerstone's text view, from its example Jotter's view.c): the document's lines (or rows, with Word Wrap) in QuillMono on the
 * paper colour, the selection lit, the caret a bar in the accent colour. It is the kit's pattern
 * for a document view (docs/platforms/amiga/04-classes.md, "document views"):
 *   - everything is drawn into an off-screen buffer (cs_buffer.c) and shown in one blit;
 *   - scrolling a few rows moves the buffer's picture with the blitter (ScrollRaster) and draws
 *     only the rows that came into view;
 *   - the view never changes the document itself: keys and clicks call the core (core/text.c),
 *     then the view sets MUIA_View_Changed and main.c refreshes the rest;
 *   - MUIA_FillArea is FALSE (it paints every pixel), and nothing is drawn while it is hidden.
 * Tabs are shown as one space each (Jotter is a plain-text editor; see the guide's limits).
 */
#include <string.h>
#include <stdlib.h>
#include <exec/memory.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <graphics/view.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/keymap.h>
#include <proto/utility.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "cs_theme.h"
#include "cs_classes.h"
#include "cs_ctx.h"
#include "cs_util.h"
#include "draw.h"
#include "rich.h"
#include "picdt.h"
#include <stdio.h>

/* a row: a piece of a line (Word Wrap), its height and baseline (the tallest font in it), and for
   a list paragraph's first row the mark drawn before it (-1 a bullet, n a number) */
typedef struct { long line, col, len; LONG h, base, ind; int mark; } Row;
#define NFC 20                                  /* fonts the rich text keeps open */
#define NPENS (RICH_NCOLORS + RICH_NHILITES)
typedef struct {
  struct MUI_EventHandlerNode ehn;
  EText *t;
  Object *vs, *hs;
  CsBuffer buf;
  Row *rows; long nrows, caprows, top, maxw;
  LONG left, width;
  int shown, wrap, size, dirty, dragging, ctx;
  LONG pick;                                    /* (Dispatch) an entry chosen in a list it owned (address completion) */
  struct TextFont *tf;
  ULONG lastsec, lastmic;
  /* (Dispatch, round 3) rich text: the fonts its letters ask for, the colours' pens, the pictures' names */
  int rich;
  struct { unsigned int key; int px; struct TextFont *tf; UBYTE soft; } fc[NFC];
  int nfc;
  LONG pens[NPENS]; int havepens;
  const RichPic *pics; int *npics;
  /* (round 4) the pictures drawn: each one's bitmap once it was made (tried: a datatype couldn't read it) */
  struct { const char *data; PicImg img; int tried; } pc[8];
  struct Screen *scr;
} VData;
static struct MUI_CustomClass *vcls;
#define PAD 4                                   /* pixels round the text */

static int basepx(VData *d) { return d->size == 0 ? 11 : d->size == 2 ? 17 : 14; }
static LONG lineh(VData *d) { return d->tf ? d->tf->tf_YSize + 1 : 9; }
/* the font for a letter's attribute (the view's own in plain text); *soft the styles drawn by the
   system for what the font lacks */
static struct TextFont *font_of(VData *d, unsigned int a, UBYTE *soft)
{
  unsigned int key;
  int px, i;
  char nm[48];
  struct TextFont *f = NULL;
  *soft = 0;
  if (!d->rich || (a & TA_PICTURE)) { if (d->rich && (a & TA_PICTURE)) a = 0; else return d->tf; }
  key = a & (TA_BOLD | TA_ITALIC | TA_M_FACE | TA_M_SIZE);
  for (i = 0; i < d->nfc; i++) if (d->fc[i].key == key) { *soft = d->fc[i].soft; return d->fc[i].tf ? d->fc[i].tf : d->tf; }
  px = rich_pixels(a, basepx(d));
  rich_font_name(key, 0, nm, sizeof nm);
  f = cs_open_font(nm, (UWORD)px);
  if (!f && (key & TA_ITALIC)) { rich_font_name(key & ~TA_ITALIC, 0, nm, sizeof nm); f = cs_open_font(nm, (UWORD)px); *soft |= FSF_ITALIC; }
  if (!f && (key & TA_BOLD)) { rich_font_name(key & ~(TA_BOLD | TA_ITALIC), 0, nm, sizeof nm); f = cs_open_font(nm, (UWORD)px); *soft |= FSF_BOLD | (key & TA_ITALIC ? FSF_ITALIC : 0); }
  if (!f) { rich_font_name(key & ~(TA_BOLD | TA_ITALIC | TA_M_FACE), 0, nm, sizeof nm); f = cs_open_font(nm, (UWORD)px); *soft = (key & TA_BOLD ? FSF_BOLD : 0) | (key & TA_ITALIC ? FSF_ITALIC : 0); }
  if (d->nfc < NFC) { d->fc[d->nfc].key = key; d->fc[d->nfc].px = px; d->fc[d->nfc].tf = f; d->fc[d->nfc].soft = *soft; d->nfc++; }
  else if (f) { cs_close_font(f); f = NULL; }
  return f ? f : d->tf;
}
static void close_fonts(VData *d)
{
  int i;
  for (i = 0; i < d->nfc; i++) if (d->fc[i].tf) cs_close_font(d->fc[i].tf);
  d->nfc = 0;
}
static unsigned int attr_at(const TLine *l, long k) { return l->at ? l->at[k] : 0; }
/* the end of the run of letters with l's attribute at k (pictures stand alone) */
static long run_end(VData *d, const TLine *l, long k, long end)
{
  unsigned int a = attr_at(l, k);
  long e = k + 1;
  if (!d->rich) return end;
  if (a & TA_PICTURE) return e;
  while (e < end && attr_at(l, e) == a) e++;
  return e;
}
static void use_run(VData *d, struct RastPort *rp, unsigned int a)
{
  UBYTE soft;
  struct TextFont *f = font_of(d, a, &soft);
  if (f) SetFont(rp, f);
  if (d->rich && (a & TA_UNDER) && !(a & TA_PICTURE)) soft |= FSF_UNDERLINED;
  SetSoftStyle(rp, soft, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
}
static void use_font(VData *d, struct RastPort *rp) { if (d->tf) SetFont(rp, d->tf); SetSoftStyle(rp, 0, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED); }
/* a picture's name as drawn ("[photo.png]"), Latin-1 */
static void pic_label(VData *d, unsigned int a, char *out, int cap)
{
  int i = (int)TA_PIC(a);
  if (d->pics && d->npics && i < *d->npics) { char l1[80]; dp_l1(d->pics[i].name, l1, sizeof l1); snprintf(out, (size_t)cap, "[%s]", l1); }
  else cs_strlcpy(out, "[?]", (size_t)cap);
}
/* picture i drawn (made the first time from its bytes), or NULL: then its name in brackets */
#define PICMAXH 160
static PicImg *pic_of(VData *d, int i)
{
  int k;
  const RichPic *p;
  if (!d->pics || !d->npics || i >= *d->npics || i < 0 || !d->scr) return NULL;
  p = &d->pics[i];
  if (!p->data || !p->n) return NULL;
  for (k = 0; k < 8; k++) if (d->pc[k].data == p->data) return d->pc[k].img.bm ? &d->pc[k].img : NULL;
  for (k = 0; k < 8 && d->pc[k].data; k++) ;
  if (k == 8) { pic_image_free(&d->pc[7].img); d->pc[7].data = NULL; k = 7; }
  d->pc[k].data = p->data;
  d->pc[k].tried = 1;
  pic_image(d->scr, p->data, p->n, d->width > 80 ? d->width - 2 * PAD - 24 : 320, PICMAXH, &d->pc[k].img);
  return d->pc[k].img.bm ? &d->pc[k].img : NULL;
}
static void pics_free(VData *d)
{
  int k;
  for (k = 0; k < 8; k++) { pic_image_free(&d->pc[k].img); d->pc[k].data = NULL; d->pc[k].tried = 0; }
}
/* the width of letters k..e of line l (one run) */
static LONG run_w(VData *d, struct RastPort *rp, const TLine *l, long k, long e)
{
  if (e <= k) return 0;
  if (d->rich && (attr_at(l, k) & TA_PICTURE)) {
    char b[90];
    PicImg *pi = pic_of(d, (int)TA_PIC(attr_at(l, k)));
    if (pi) return pi->w + 4;
    use_font(d, rp); pic_label(d, attr_at(l, k), b, sizeof b); return TextLength(rp, (STRPTR)b, (ULONG)strlen(b)) + 4;
  }
  use_run(d, rp, attr_at(l, k));
  return TextLength(rp, (STRPTR)l->s + k, (ULONG)(e - k));
}
/* the width of letters from..to of line l */
static LONG span_w(VData *d, struct RastPort *rp, const TLine *l, long from, long to)
{
  LONG w = 0;
  long k = from;
  while (k < to) { long e = run_end(d, l, k, to); w += run_w(d, rp, l, k, e); k = e; }
  return w;
}
/* how many letters of line l from col fit in avail pixels (at least one) */
static long fit_in(VData *d, struct RastPort *rp, const TLine *l, long col, LONG avail)
{
  long k = col;
  LONG x = 0;
  while (k < l->len) {
    long e = run_end(d, l, k, l->len), fit;
    LONG w = run_w(d, rp, l, k, e);
    if (x + w <= avail) { x += w; k = e; continue; }
    if (d->rich && (attr_at(l, k) & TA_PICTURE)) return k > col ? k - col : 1;
    {
      struct TextExtent te;
      use_run(d, rp, attr_at(l, k));
      fit = (long)TextFit(rp, (STRPTR)l->s + k, (ULONG)(e - k), &te, NULL, 1, (ULONG)(avail - x > 0 ? avail - x : 0), 32767);
    }
    k += fit;
    return k > col ? k - col : 1;
  }
  return l->len - col;
}
/* a row's height and baseline from the fonts of its letters */
static void row_metrics(VData *d, Row *r)
{
  const TLine *l = &d->t->lines[r->line];
  long k = r->col, end = r->col + r->len;
  LONG asc = d->tf ? d->tf->tf_Baseline : 6, desc = (d->tf ? d->tf->tf_YSize : 8) - asc;
  if (d->rich)
    while (k < end) {
      UBYTE soft;
      long e = run_end(d, l, k, end);
      struct TextFont *f = font_of(d, attr_at(l, k), &soft);
      PicImg *pi = attr_at(l, k) & TA_PICTURE ? pic_of(d, (int)TA_PIC(attr_at(l, k))) : NULL;
      if (pi && pi->h + 2 > asc) asc = pi->h + 2;           /* a picture stands on the baseline */
      if (f) { if (f->tf_Baseline > asc) asc = f->tf_Baseline; if (f->tf_YSize - f->tf_Baseline > desc) desc = f->tf_YSize - f->tf_Baseline; }
      k = e;
    }
  r->base = asc;
  r->h = asc + desc + 1;
}
static LONG mark_w(VData *d) { return d->rich ? (d->tf ? d->tf->tf_XSize * 3 : 18) : 0; }
static LONG visible_h(Object *obj) { return _mheight(obj) - 2 * PAD; }
/* the rows from top that fit in the view (at least one) */
static long visrows(VData *d, Object *obj)
{
  long r = d->top, n = 0;
  LONG y = 0, h = visible_h(obj);
  if (!d->nrows) return (h / lineh(d)) > 0 ? h / lineh(d) : 1;
  while (r < d->nrows && y + d->rows[r].h <= h) { y += d->rows[r].h; r++; n++; }
  return n > 0 ? n : 1;
}
/* a string's width in the view's font (tabs and all, one character each) */
static LONG tlen(struct RastPort *rp, const char *s, long n) { return n > 0 ? TextLength(rp, (STRPTR)s, (ULONG)n) : 0; }
/* the rows: one a line, or with Word Wrap each line broken at its last space that fits */
static void build_rows(VData *d, Object *obj)
{
  struct RastPort *rp = _rp(obj);
  LONG avail0 = _mwidth(obj) - 2 * PAD;
  long i;
  int number = 0;
  d->nrows = 0; d->maxw = 0;
  use_font(d, rp);
  for (i = 0; i < d->t->nlines; i++) {
    TLine *l = &d->t->lines[i];
    long col = 0;
    int para = d->rich ? l->para : TP_NONE;
    LONG ind = para ? mark_w(d) : 0, avail = avail0 - ind;
    if (para == TP_NUMBER) number++; else number = 0;
    do {
      long n = l->len - col;
      Row *row;
      if (d->nrows >= d->caprows) {
        long cap = d->caprows ? d->caprows * 2 : 256;
        Row *r = (Row *)dn_realloc(d->rows, (size_t)cap * sizeof *r);
        if (!r) return;
        d->rows = r; d->caprows = cap;
      }
      if (d->wrap && avail > 20 && n > 0) {
        long fit = fit_in(d, rp, l, col, avail), k;
        if (fit < n) {
          for (k = fit; k > 0 && l->s[col + k - 1] != ' '; k--) ;
          n = k > 0 ? k : (fit > 0 ? fit : 1);
        }
      } else if (!d->wrap) { LONG w = span_w(d, rp, l, 0, l->len) + ind; if (w > d->maxw) d->maxw = w; }
      row = &d->rows[d->nrows];
      row->line = i; row->col = col; row->len = n; row->ind = ind;
      row->mark = col == 0 && para ? (para == TP_BULLET ? -1 : number) : 0;
      row_metrics(d, row);
      d->nrows++;
      col += n;
    } while (col < l->len);
  }
  d->width = _mwidth(obj);
  d->dirty = 0;
}
/* the row holding p */
static long row_of(VData *d, TPos p)
{
  long lo = 0, hi = d->nrows - 1;
  while (lo < hi) {                                 /* the last row starting at or before p */
    long mid = (lo + hi + 1) / 2;
    if (d->rows[mid].line < p.line || (d->rows[mid].line == p.line && d->rows[mid].col <= p.col)) lo = mid; else hi = mid - 1;
  }
  /* a wrapped row's end belongs to the next row, but the line's very end to its last */
  return lo;
}
static void update_scrollbars(VData *d, Object *obj)
{
  if (d->vs) SetAttrs(d->vs, MUIA_NoNotify, TRUE, MUIA_Prop_Entries, d->nrows, MUIA_Prop_Visible, visrows(d, obj), MUIA_Prop_First, d->top, TAG_DONE);
  if (d->hs) SetAttrs(d->hs, MUIA_NoNotify, TRUE, MUIA_Prop_Entries, d->wrap ? 1 : d->maxw + 2 * PAD, MUIA_Prop_Visible, _mwidth(obj),
                      MUIA_Prop_First, d->left, TAG_DONE);
}
/* the top row that shows row r at the foot of the view */
static long top_for_bottom(VData *d, Object *obj, long r)
{
  LONG y = d->rows[r].h, h = visible_h(obj);
  long t = r;
  while (t > 0 && y + d->rows[t - 1].h <= h) { t--; y += d->rows[t].h; }
  return t;
}
/* the caret brought into view by scrolling, if it isn't */
static void show_caret(VData *d, Object *obj)
{
  long r = row_of(d, d->t->caret), vr;
  struct RastPort *rp = _rp(obj);
  LONG cx;
  if (!d->nrows) return;
  if (r < d->top) d->top = r;
  vr = visrows(d, obj);
  if (r >= d->top + vr) d->top = top_for_bottom(d, obj, r);
  if (d->top > d->nrows - 1) d->top = d->nrows - 1;
  if (d->top < 0) d->top = 0;
  if (!d->wrap) {
    cx = span_w(d, rp, &d->t->lines[d->t->caret.line], 0, d->t->caret.col);
    if (cx < d->left) d->left = cx - _mwidth(obj) / 4;
    if (cx > d->left + _mwidth(obj) - 2 * PAD - 4) d->left = cx - _mwidth(obj) * 3 / 4;
    if (d->left < 0) d->left = 0;
  } else d->left = 0;
}
static TPos mkpos(long line, long col) { TPos p; p.line = line; p.col = col; return p; }
/* the top of row r in the view (window coordinates), or -1 when it is above the view */
static LONG row_y(VData *d, Object *obj, long r)
{
  LONG y = _mtop(obj) + PAD;
  long k;
  if (r < d->top) return -1;
  for (k = d->top; k < r; k++) y += d->rows[k].h;
  return y;
}
/* the pen for a colour of rich.h's palette (or highlight: i >= RICH_NCOLORS) */
static LONG rich_pen(VData *d, int i) { return d->havepens && d->pens[i] >= 0 ? d->pens[i] : cs_pen(CS_T_TEXT); }
static void get_pens(VData *d, Object *obj)
{
  struct ColorMap *cm = _screen(obj)->ViewPort.ColorMap;
  int i;
  for (i = 0; i < NPENS; i++) {
    ULONG rgb = i < RICH_NCOLORS ? rich_colors[i] : rich_hilites[i - RICH_NCOLORS];
    d->pens[i] = ObtainBestPen(cm, ((rgb >> 16) & 255) * 0x01010101UL, ((rgb >> 8) & 255) * 0x01010101UL, (rgb & 255) * 0x01010101UL,
                               OBP_Precision, PRECISION_IMAGE, TAG_DONE);
  }
  d->havepens = 1;
}
static void free_pens(VData *d, Object *obj)
{
  int i;
  if (!d->havepens) return;
  for (i = 0; i < NPENS; i++) if (d->pens[i] >= 0) ReleasePen(_screen(obj)->ViewPort.ColorMap, (ULONG)d->pens[i]);
  d->havepens = 0;
}
/* row r drawn at y in rp (the buffer), its selection lit, the caret if it is there */
static void draw_row(VData *d, Object *obj, struct RastPort *rp, long r, LONG y)
{
  LONG x0 = _mleft(obj) + PAD - d->left, h;
  TPos a, b;
  Row *row;
  const TLine *l;
  long k, end;
  if (r < 0 || r >= d->nrows) return;
  row = &d->rows[r];
  h = row->h;
  cs_fill(rp, _mleft(obj), y, _mright(obj), y + h - 1, cs_pen(CS_T_WHITE));
  l = &d->t->lines[row->line];
  end = row->col + row->len;
  if (row->mark) {
    char m[12];
    use_font(d, rp);
    if (row->mark < 0) cs_strlcpy(m, "\267", sizeof m); else snprintf(m, sizeof m, "%d.", row->mark);
    SetAPen(rp, cs_pen(CS_T_TEXT)); SetDrMd(rp, JAM1);
    Move(rp, x0 + row->ind - tlen(rp, m, (long)strlen(m)) - 4, y + row->base);
    Text(rp, (STRPTR)m, (ULONG)strlen(m));
  }
  x0 += row->ind;
  text_sel_range(d->t, &a, &b);
  if (text_has_sel(d->t)) {
    /* the part of this row inside the selection */
    long c0 = row->col, c1 = end;
    int eol = 0;
    if (text_cmp(a, mkpos(row->line, c1)) <= 0 && text_cmp(b, mkpos(row->line, c0)) >= 0) {
      long s0 = a.line == row->line && a.col > c0 ? a.col : (a.line < row->line || a.col <= c0 ? c0 : c1);
      long s1 = b.line == row->line && b.col < c1 ? b.col : (b.line > row->line ? c1 : (b.col >= c1 ? c1 : c0));
      eol = b.line > row->line && c1 == l->len;
      if (s1 > s0 || eol) {
        LONG sx = x0 + span_w(d, rp, l, c0, s0), ex = x0 + span_w(d, rp, l, c0, s1) - 1 + (eol ? 6 : 0);
        cs_fill(rp, sx, y, ex, y + h - 1, cs_pen(CS_T_SELECTION));
      }
    }
  }
  {
    LONG x = x0;
    SetDrMd(rp, JAM1);
    for (k = row->col; k < end;) {
      long e = run_end(d, l, k, end);
      unsigned int at = d->rich ? attr_at(l, k) : 0;
      LONG w = run_w(d, rp, l, k, e);
      PicImg *pi = at & TA_PICTURE ? pic_of(d, (int)TA_PIC(at)) : NULL;
      if (pi) {
        BltBitMapRastPort(pi->bm, 0, 0, rp, x + 2, y + row->base - pi->h, pi->w, pi->h, 0xC0);
      } else if (at & TA_PICTURE) {
        char lb[90];
        pic_label(d, at, lb, sizeof lb);
        use_font(d, rp);
        cs_rect(rp, x, y + 1, x + w - 2, y + h - 2, cs_pen(CS_T_ACCENT));
        SetAPen(rp, cs_pen(CS_T_ACCENT));
        Move(rp, x + 2, y + row->base);
        Text(rp, (STRPTR)lb, (ULONG)strlen(lb));
      } else {
        int hl = (int)TA_HILITE(at), co = (int)TA_COLOR(at);
        if (hl >= 1 && hl <= RICH_NHILITES) {
          /* not over the selection's light */
          LONG sx = x, ex = x + w - 1;
          cs_fill(rp, sx, y, ex, y + h - 1, rich_pen(d, RICH_NCOLORS + hl - 1));
        }
        use_run(d, rp, at);
        SetAPen(rp, co >= 1 && co <= RICH_NCOLORS ? rich_pen(d, co - 1) : cs_pen(CS_T_TEXT));
        Move(rp, x, y + row->base);
        Text(rp, (STRPTR)l->s + k, (ULONG)(e - k));
      }
      x += w;
      k = e;
    }
  }
  if (row_of(d, d->t->caret) == r) {
    LONG cx = x0 + span_w(d, rp, l, row->col, d->t->caret.col);
    cs_fill(rp, cx, y, cx + 1, y + h - 1, cs_pen(CS_T_ACCENT));
  }
  use_font(d, rp);
}
static void draw_all(VData *d, Object *obj)
{
  struct RastPort *rp;
  LONG y, bottom = _mbottom(obj) - PAD;
  long r;
  if (d->dirty || d->width != _mwidth(obj)) build_rows(d, obj);
  if (d->rich && !d->havepens) get_pens(d, obj);
  rp = cs_buf_begin(&d->buf, obj);
  cs_fill(rp, _mleft(obj), _mtop(obj), _mright(obj), _mtop(obj) + PAD - 1, cs_pen(CS_T_WHITE));
  y = _mtop(obj) + PAD;
  for (r = d->top; r < d->nrows && y + d->rows[r].h - 1 <= bottom; r++) { draw_row(d, obj, rp, r, y); y += d->rows[r].h; }
  cs_fill(rp, _mleft(obj), y, _mright(obj), _mbottom(obj), cs_pen(CS_T_WHITE));
  cs_buf_show(&d->buf, obj, _mleft(obj), _mtop(obj), _mright(obj), _mbottom(obj));
  update_scrollbars(d, obj);
}
/* scrolled to row top (drawn again: rows differ in height) */
static void scroll_to(VData *d, Object *obj, long top)
{
  if (top > d->nrows - 1) top = d->nrows - 1;
  if (d->nrows && top > top_for_bottom(d, obj, d->nrows - 1)) top = top_for_bottom(d, obj, d->nrows - 1);
  if (top < 0) top = 0;
  if (top == d->top) return;
  d->top = top;
  if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT);
}
/* the position under the pointer */
static TPos pos_at(VData *d, Object *obj, LONG mx, LONG my)
{
  long r = d->top;
  TPos p;
  struct RastPort *rp = _rp(obj);
  Row *row;
  const TLine *l;
  LONG x, y = _mtop(obj) + PAD;
  long k, end;
  if (my < _mtop(obj) + PAD) r = d->top - (my < _mtop(obj) ? 1 : 0);
  else while (r + 1 < d->nrows && y + d->rows[r].h <= my) { y += d->rows[r].h; r++; }
  if (r < 0) r = 0;
  if (r >= d->nrows) r = d->nrows - 1;
  row = &d->rows[r];
  l = &d->t->lines[row->line];
  p.line = row->line;
  x = mx - _mleft(obj) - PAD + d->left - row->ind;
  end = row->col + row->len;
  k = row->col;
  while (k < end && x > 0) {
    long e = run_end(d, l, k, end);
    LONG w = run_w(d, rp, l, k, e);
    if (x >= w) { x -= w; k = e; continue; }
    if (d->rich && (attr_at(l, k) & TA_PICTURE)) { if (x > w / 2) k = e; break; }
    {
      struct TextExtent te;
      long fit;
      use_run(d, rp, attr_at(l, k));
      fit = (long)TextFit(rp, (STRPTR)l->s + k, (ULONG)(e - k), &te, NULL, 1, (ULONG)x, 32767);
      /* nearer the next character's left edge: after it */
      if (k + fit < e && x - te.te_Width > tlen(rp, l->s + k + fit, 1) / 2) fit++;
      k += fit;
    }
    break;
  }
  use_font(d, rp);
  p.col = k;
  if (d->wrap && r + 1 < d->nrows && d->rows[r + 1].line == row->line && p.col >= end && row->len) p.col = end - 1;
  return p;
}
static void changed(VData *d, Object *obj, int text)
{
  if (text) d->dirty = 1;
  if (d->dirty) build_rows(d, obj);
  show_caret(d, obj);
  if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT);
  SetAttrs(obj, MUIA_View_Changed, TRUE, TAG_DONE);
}
/* a key: 1 if the view used it */
static int key(VData *d, Object *obj, struct IntuiMessage *im)
{
  UWORD q = im->Qualifier, c = im->Code;
  int sh = (q & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0, alt = (q & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) != 0;
  EText *t = d->t;
  if (q & (IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)) return 0;      /* the menus' shortcuts */
  if (c != 0x7A && c != 0x7B && cs_get(_win(obj), MUIA_Window_ActiveObject) != (ULONG)obj) return 0;   /* (Dispatch) typing goes to the field that has it */
  switch (c) {
  case 0x4C: text_move(t, alt ? MV_TOP : MV_UP, sh); changed(d, obj, 0); return 1;              /* cursor up (Alt: the top) */
  case 0x4D: text_move(t, alt ? MV_BOTTOM : MV_DOWN, sh); changed(d, obj, 0); return 1;
  case 0x4F: text_move(t, alt ? MV_WORDLEFT : MV_LEFT, sh); changed(d, obj, 0); return 1;
  case 0x4E: text_move(t, alt ? MV_WORDRIGHT : MV_RIGHT, sh); changed(d, obj, 0); return 1;
  case 0x70: text_move(t, MV_HOME, sh); changed(d, obj, 0); return 1;                 /* Home (PC keyboards) */
  case 0x71: text_move(t, MV_END, sh); changed(d, obj, 0); return 1;                  /* End */
  case 0x48: case 0x49: {                                                            /* Page Up, Page Down */
    long vr = visrows(d, obj), i;
    for (i = 0; i < vr - 1; i++) text_move(t, c == 0x48 ? MV_UP : MV_DOWN, sh);
    changed(d, obj, 0);
    return 1; }
  case 0x41: text_backspace(t); changed(d, obj, 1); return 1;
  case 0x46: text_delete(t); changed(d, obj, 1); return 1;
  case 0x44: case 0x43:
    /* (Dispatch) Enter on an empty list line ends the list, as Outlook's does */
    if (d->rich && !text_has_sel(t) && t->lines[t->caret.line].para && !t->lines[t->caret.line].len) text_set_para(t, TP_NONE);
    else text_insert(t, "\n", 1);
    changed(d, obj, 1); return 1;
  case 0x42: if (sh) text_indent(t, 1); else text_insert(t, "  ", 2); changed(d, obj, 1); return 1;   /* Tab: two spaces */
  case 0x7A: scroll_to(d, obj, d->top - 3); return 1;                                 /* mouse wheel (NewMouse) */
  case 0x7B: scroll_to(d, obj, d->top + 3); return 1;
  }
  if (!(c & IECODE_UP_PREFIX) && c < 0x60) {
    struct InputEvent ie;
    UBYTE buf[8];
    LONG n;
    ie.ie_NextEvent = NULL; ie.ie_Class = IECLASS_RAWKEY; ie.ie_SubClass = 0;
    ie.ie_Code = c; ie.ie_Qualifier = q; ie.ie_EventAddress = (APTR *)*((ULONG *)im->IAddress);
    n = MapRawKey(&ie, (STRPTR)buf, sizeof buf, NULL);
    if (n == 1 && (buf[0] >= 32 && buf[0] != 127)) { text_insert(t, (const char *)buf, 1); changed(d, obj, 1); return 1; }
  }
  return 0;
}
static ULONG vdispatch(__reg("a0") struct IClass *cl, __reg("a2") Object *obj, __reg("a1") Msg msg)
{
  VData *d;
  switch (msg->MethodID) {
  case OM_NEW: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;
    if (!(obj = (Object *)DoSuperMethodA(cl, obj, msg))) return 0;
    d = INST_DATA(cl, obj);
    memset(d, 0, sizeof *d);
    d->t = (EText *)GetTagData(MUIA_View_Text, 0, tags);
    d->vs = (Object *)GetTagData(MUIA_View_VScroll, 0, tags);
    d->hs = (Object *)GetTagData(MUIA_View_HScroll, 0, tags);
    d->wrap = (int)GetTagData(MUIA_View_Wrap, 0, tags);
    d->size = (int)GetTagData(MUIA_View_FontSize, 1, tags);
    d->pics = (const RichPic *)GetTagData(MUIA_View_Pics, 0, tags);
    d->npics = (int *)GetTagData(MUIA_View_NPics, 0, tags);
    d->rich = (int)GetTagData(MUIA_View_Rich, 0, tags);
    d->dirty = 1;
    d->ehn.ehn_Object = obj; d->ehn.ehn_Class = cl; d->ehn.ehn_Events = IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY;
    return (ULONG)obj;
  }
  case OM_DISPOSE:
    d = INST_DATA(cl, obj);
    dn_free(d->rows);
    break;
  case OM_SET: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList, *t;
    d = INST_DATA(cl, obj);
    if ((t = FindTagItem(MUIA_View_Pick, tags))) d->pick = (LONG)t->ti_Data;
    if ((t = FindTagItem(MUIA_View_Rich, tags)) && (int)t->ti_Data != d->rich) {
      d->rich = (int)t->ti_Data;
      d->dirty = 1;
      if (d->shown) { build_rows(d, obj); show_caret(d, obj); MUI_Redraw(obj, MADF_DRAWOBJECT); }
    }
    if ((t = FindTagItem(MUIA_View_Top, tags))) scroll_to(d, obj, (long)t->ti_Data);
    if ((t = FindTagItem(MUIA_View_Left, tags)) && (LONG)t->ti_Data != d->left) { d->left = (LONG)t->ti_Data; if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT); }
    if ((t = FindTagItem(MUIA_View_Wrap, tags)) && (int)t->ti_Data != d->wrap) { d->wrap = (int)t->ti_Data; d->left = 0; d->dirty = 1; if (d->shown) { build_rows(d, obj); show_caret(d, obj); MUI_Redraw(obj, MADF_DRAWOBJECT); } }
    if ((t = FindTagItem(MUIA_View_FontSize, tags)) && (int)t->ti_Data != d->size) {
      d->size = (int)t->ti_Data;
      if (d->tf) {                                  /* the font changed while shown: opened again here */
        cs_close_font(d->tf);
        close_fonts(d);
        d->tf = cs_open_font("QuillMono.font", (UWORD)(d->size == 0 ? 11 : d->size == 2 ? 17 : 14));
        d->dirty = 1;
        if (d->shown) { build_rows(d, obj); show_caret(d, obj); MUI_Redraw(obj, MADF_DRAWOBJECT); }
      }
    }
    break;
  }
  case OM_GET:
    if (((struct opGet *)msg)->opg_AttrID == MUIA_View_Wrap) { *((struct opGet *)msg)->opg_Storage = (ULONG)((VData *)INST_DATA(cl, obj))->wrap; return TRUE; }
    if (((struct opGet *)msg)->opg_AttrID == MUIA_View_Pick) { *((struct opGet *)msg)->opg_Storage = (ULONG)((VData *)INST_DATA(cl, obj))->pick; return TRUE; }
    if (((struct opGet *)msg)->opg_AttrID == MUIA_View_Changed) { *((struct opGet *)msg)->opg_Storage = TRUE; return TRUE; }
    if (((struct opGet *)msg)->opg_AttrID == MUIA_View_Selected) { *((struct opGet *)msg)->opg_Storage = TRUE; return TRUE; }
    if (((struct opGet *)msg)->opg_AttrID == MUIA_View_Rich) { *((struct opGet *)msg)->opg_Storage = (ULONG)((VData *)INST_DATA(cl, obj))->rich; return TRUE; }
    break;
  case MUIM_AskMinMax: {
    struct MUI_MinMax *mm = ((struct MUIP_AskMinMax *)msg)->MinMaxInfo;
    DoSuperMethodA(cl, obj, msg);
    mm->MinWidth += 80; mm->DefWidth += 400; mm->MaxWidth += MUI_MAXMAX;
    mm->MinHeight += 40; mm->DefHeight += 300; mm->MaxHeight += MUI_MAXMAX;
    return 0;
  }
  case MUIM_Setup:
    if (!DoSuperMethodA(cl, obj, msg)) return FALSE;
    d = INST_DATA(cl, obj);
    cs_theme_setup(obj);
    cs_theme_handler(obj, &d->ehn);
    cs_ctx_attach(obj);
    d->tf = cs_open_font("QuillMono.font", (UWORD)(d->size == 0 ? 11 : d->size == 2 ? 17 : 14));
    d->dirty = 1;
    d->havepens = 0;
    d->scr = _screen(obj);
    return TRUE;
  case MUIM_Cleanup:
    d = INST_DATA(cl, obj);
    pics_free(d);
    d->scr = NULL;
    cs_buf_free(&d->buf);
    free_pens(d, obj);
    close_fonts(d);
    if (d->tf) { cs_close_font(d->tf); d->tf = NULL; }
    cs_theme_cleanup(obj);
    break;
  case MUIM_Show: ((VData *)INST_DATA(cl, obj))->shown = 1; break;
  case MUIM_Hide: d = INST_DATA(cl, obj); d->shown = 0; cs_buf_free(&d->buf); break;
  case MUIM_Draw:
    DoSuperMethodA(cl, obj, msg);
    if (((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE)) draw_all(INST_DATA(cl, obj), obj);
    return 0;
  case MUIM_View_Refresh:
    d = INST_DATA(cl, obj);
    d->dirty = 1;
    if (d->shown) { build_rows(d, obj); show_caret(d, obj); MUI_Redraw(obj, MADF_DRAWOBJECT); }
    return 0;
  case MUIM_ContextMenuBuild: {
    struct MUIP_ContextMenuBuild *m = (struct MUIP_ContextMenuBuild *)msg;
    d = INST_DATA(cl, obj);
    /* a click outside the selection moves the caret there first, as a left click would */
    if (d->shown && !d->dirty) {
      TPos p = pos_at(d, obj, m->mx, m->my), a, b;
      text_sel_range(d->t, &a, &b);
      if (!text_has_sel(d->t) || text_cmp(p, a) < 0 || text_cmp(p, b) > 0) { text_set_caret(d->t, p, 0); changed(d, obj, 0); }
    }
    return (ULONG)cs_ctx_menu("Text", dc_ctx_compose, dc_nctx_compose);
  }
  case MUIM_ContextMenuChoice:
    cs_ctx_choice(((struct MUIP_ContextMenuChoice *)msg)->item);
    return 0;
  case MUIM_HandleEvent: {
    struct IntuiMessage *im = ((struct MUIP_HandleEvent *)msg)->imsg;
    d = INST_DATA(cl, obj);
    if (!im || !d->shown || !d->nrows) return 0;
    if (im->Class == IDCMP_RAWKEY) return key(d, obj, im) ? MUI_EventHandlerRC_Eat : 0;
    if (im->Class == IDCMP_MOUSEBUTTONS) {
      if (im->Code == SELECTDOWN && (im->MouseX >= _mleft(obj) && im->MouseX <= _mright(obj) && im->MouseY >= _mtop(obj) && im->MouseY <= _mbottom(obj))) {
        TPos p = pos_at(d, obj, im->MouseX, im->MouseY);
        int sh = (im->Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
        set(_win(obj), MUIA_Window_ActiveObject, (ULONG)obj);
        if (!sh && DoubleClick(d->lastsec, d->lastmic, im->Seconds, im->Micros) && !text_cmp(p, d->t->caret)) text_select_word(d->t, p);
        else text_set_caret(d->t, p, sh);
        d->lastsec = im->Seconds; d->lastmic = im->Micros;
        d->dragging = 1;
        changed(d, obj, 0);
        return MUI_EventHandlerRC_Eat;
      }
      if (im->Code == SELECTUP && d->dragging) {
        d->dragging = 0;
        if (text_has_sel(d->t)) SetAttrs(obj, MUIA_View_Selected, TRUE, TAG_DONE);   /* (Dispatch) for the Format Painter */
        return MUI_EventHandlerRC_Eat;
      }
      return 0;
    }
    if (im->Class == IDCMP_MOUSEMOVE && d->dragging) {
      TPos p = pos_at(d, obj, im->MouseX, im->MouseY);
      if (text_cmp(p, d->t->caret)) { text_set_caret(d->t, p, 1); changed(d, obj, 0); }
      return MUI_EventHandlerRC_Eat;
    }
    return 0;
  }
  }
  return DoSuperMethodA(cl, obj, msg);
}
struct MUI_CustomClass *edit_class(void)
{
  if (!vcls) vcls = MUI_CreateCustomClass(NULL, (STRPTR)MUIC_Area, NULL, sizeof(VData), (APTR)vdispatch);
  return vcls;
}
void edit_class_free(void) { if (vcls) { MUI_DeleteCustomClass(vcls); vcls = NULL; } }
