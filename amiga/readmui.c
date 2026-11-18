/*
 * readmui.c - the reading pane: the message's header (subject, sender, date, recipients), its notes
 * (follow-up, importance, "pictures on the web were not downloaded" - Dispatch never fetches them),
 * its attachments as chips (a click: Open, Save As, Save All Attachments), then its text as
 * rlayout.c lays out the DnDoc: styled runs in QuillSans and QuillMono, quoted text with bars at the
 * left, list markers, rules, framed boxes for pictures with their alt text, links in the accent
 * colour (where one goes is shown in the status bar as the pointer passes it; a click asks before
 * the web browser opens it). The header stays; the text scrolls under it. Nothing in the message
 * runs, and only the lines that show are drawn.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "draw.h"
#include "cs_theme.h"
#include "cs_classes.h"
#include "cs_common.h"
#include "cs_ctx.h"
#include "cs_lang.h"
#include "picdt.h"

#define MUIA_Read_AttPop DP_TAG(0x420)   /* (private) the entry chosen in an attachment's list */
typedef struct {
  CS_CLASS_HEAD;
  ReadMsg *m;
  Object *vs;
  RlLayout l;
  int laid, width, zoom, hover, popatt, lastlink, lastatt;
  LONG top, headh;
  struct TextFont *f[4];                     /* regular, bold, mono, heading */
  CsBuffer buf;
  LONG chipx[16], chipy[16], chipw[16];
  LONG invx[4], invw[4], invy; int lastinv;   /* the invitation bar's buttons */
  int invr[4], invrows;                        /* (round 4) each one's row: a narrow pane puts them on two */
  const char *empty;
  struct { int image; PicImg img; } pc[8]; int npc;   /* (round 4) the message's pictures drawn */
  struct Screen *scr;
} RData;
static struct MUI_CustomClass *rcls;
static const char *const inv_labels[] = { "Accept", "Tentative", "Decline", "Propose New Time..." };
static const char *const att_menu[] = { "Open", "Save As...", "Save All Attachments...", "Remove Attachment", NULL };

static struct TextFont *font_for(RData *d, int style)
{
  if (style & DN_ST_MONO) return d->f[2] ? d->f[2] : cs_font();
  if (style & DN_ST_BIG) return d->f[3] ? d->f[3] : cs_bold();
  if (style & DN_ST_BOLD) return d->f[1] ? d->f[1] : cs_bold();
  return d->f[0] ? d->f[0] : cs_font();
}
/* (round 4) picture i of the message drawn: made from its bytes the first time, NULL if it can't be */
static PicImg *rpic(RData *d, int image)
{
  int k;
  DnBuf b;
  if (!d->m || !d->m->img || !d->scr || image < 0) return NULL;
  for (k = 0; k < d->npc; k++) if (d->pc[k].image == image) return d->pc[k].img.bm ? &d->pc[k].img : NULL;
  if (d->npc == 8) return NULL;
  k = d->npc++;
  d->pc[k].image = image;
  dn_buf_init(&b);
  CS_LOG("picture %d: making it", image);
  if (d->m->img(image, &b) && b.n) { if (!pic_image(d->scr, b.p, (unsigned long)b.n, d->width > 60 ? d->width - 40 : 300, 400, &d->pc[k].img)) CS_LOG("picture %d (%lu bytes) not drawn: %s", image, (unsigned long)b.n, pic_why); }
  else CS_LOG("picture %d: no bytes for it", image);
  CS_LOG("picture %d: done (%ld x %ld)", image, d->pc[k].img.w, d->pc[k].img.h);
  dn_buf_free(&b);
  return d->pc[k].img.bm ? &d->pc[k].img : NULL;
}
static void rpics_free(RData *d) { int k; for (k = 0; k < d->npc; k++) pic_image_free(&d->pc[k].img); d->npc = 0; }
static int m_imgsize(void *ctx, int image, int *w, int *h)
{
  PicImg *p = rpic((RData *)ctx, image);
  if (!p) return 0;
  *w = (int)p->w; *h = (int)p->h;
  return 1;
}
static struct RastPort *mrp;              /* the rastport the layout measures with */
static long m_textw(void *ctx, int style, const char *s, int n) { RData *d = (RData *)ctx; SetFont(mrp, font_for(d, style)); return n > 0 ? TextLength(mrp, (STRPTR)s, (ULONG)n) : 0; }
static int m_fonth(void *ctx, int style) { return font_for((RData *)ctx, style)->tf_YSize + 2; }
static void open_fonts(RData *d)
{
  static const UWORD sz[3] = { 9, 11, 13 };
  int z = d->zoom < 0 ? 0 : d->zoom > 2 ? 2 : d->zoom;
  int i;
  for (i = 0; i < 4; i++) if (d->f[i]) { cs_close_font(d->f[i]); d->f[i] = NULL; }
  d->f[0] = cs_open_font("QuillSans.font", sz[z]);
  d->f[1] = cs_open_font("QuillSansB.font", sz[z]);
  d->f[2] = cs_open_font("QuillMono.font", sz[z]);
  d->f[3] = cs_open_font("QuillSansB.font", (UWORD)(sz[z] + 4));
  d->laid = 0;
}
static LONG fh(void) { return cs_font()->tf_YSize; }

/* the header's height and the chips' places, for the width */
static LONG header_layout(RData *d, Object *obj, struct RastPort *rp)
{
  LONG y = 6, lh = fh() + 3, x, w = _mwidth(obj);
  int i;
  if (!d->m) return 0;
  y += cs_bold()->tf_YSize + 4;                         /* the subject */
  y += lh;                                              /* the sender and the date */
  if (d->m->to[0]) y += lh;
  if (d->m->cc[0]) y += lh;
  if (d->m->info) y += lh + 2;
  if (d->m->invite) {
    /* Accept, Tentative, Decline, Propose New Time under the meeting's line */
    LONG bx = 16;
    d->invy = y;
    d->invrows = 1;
    for (i = 0; i < 4; i++) {
      d->invw[i] = dp_textlen(rp, cs_font(), tr(inv_labels[i])) + 16;
      if (d->invw[i] > w - 24) d->invw[i] = w - 24 > 40 ? w - 24 : 40;
      if (bx + d->invw[i] > w - 8 && i > 0) { bx = 16; d->invrows++; }   /* what doesn't fit goes on a row of its own */
      d->invx[i] = bx; d->invr[i] = d->invrows - 1;
      bx += d->invw[i] + 6;
    }
    y += (lh + 6) * d->invrows;
  }
  if (d->m->remote) y += lh + 4;
  if (d->m->natt) {
    y += 4;
    x = 8;
    for (i = 0; i < d->m->natt; i++) {
      LONG cw = dp_textlen(rp, cs_font(), d->m->att[i].name) + dp_textlen(rp, cs_small(), d->m->att[i].size) + 40;
      if (cw > w - 16) cw = w - 16;
      if (x + cw > w - 8 && x > 8) { x = 8; y += lh + 6; }
      d->chipx[i] = x; d->chipy[i] = y; d->chipw[i] = cw;
      x += cw + 6;
    }
    y += lh + 8;
  }
  return y + 4;
}
static void relayout(RData *d, Object *obj)
{
  RlMetrics mt;
  mrp = _rp(obj);
  d->headh = header_layout(d, obj, _rp(obj));
  mt.textw = m_textw; mt.fonth = m_fonth; mt.imgsize = m_imgsize; mt.ctx = d;
  if (d->width != (int)_mwidth(obj)) rpics_free(d);      /* made again for the new width */
  d->width = (int)_mwidth(obj);
  rl_layout(&d->l, d->m ? d->m->doc : NULL, (int)_mwidth(obj), &mt);
  d->width = (int)_mwidth(obj);
  d->laid = 1;
}
static LONG bodyh(RData *d, Object *obj) { return _mheight(obj) - d->headh; }
static void clamp(RData *d, Object *obj)
{
  LONG max = d->l.height - bodyh(d, obj);
  if (d->top > max) d->top = max;
  if (d->top < 0) d->top = 0;
}
static LONG run_pen(const RlSeg *s)
{
  if (s->link >= 0) return cs_pen(CS_T_ACCENT);
  if (s->color & DN_COLOR_SET) {
    ULONG c = s->color & 0xFFFFFF;
    int r = (int)(c >> 16), g = (int)((c >> 8) & 255), b = (int)(c & 255);
    if (r + g + b < 200 || (r > 200 && g > 200 && b > 200)) return cs_pen(CS_T_TEXT);   /* near black (or white, unreadable on white) */
    return dp_cat_pen(c);
  }
  return cs_pen(CS_T_TEXT);
}
static void draw_header(RData *d, Object *obj, struct RastPort *rp)
{
  LONG x0 = _mleft(obj), x1 = _mright(obj), y = _mtop(obj) + 6, lh = fh() + 3, dw;
  char b[200];
  int i;
  ReadMsg *m = d->m;
  cs_fill(rp, x0, _mtop(obj), x1, _mtop(obj) + d->headh - 1, cs_pen(CS_T_WHITE));
  dp_text(rp, cs_bold(), x0 + 8, y, m->subject[0] ? m->subject : tr("(no subject)"), -1, x1 - x0 - 16, cs_pen(CS_T_TEXT));
  y += cs_bold()->tf_YSize + 4;
  dw = dp_textlen(rp, cs_font(), m->date);
  if (m->importance == DN_IMP_HIGH) { cs_icon(rp, IC_HIGH, x1 - dw - 24, y, 12, 0); }
  if (m->flagged) cs_icon(rp, IC_FLAG, x1 - dw - 38, y, 12, 0);
  dp_text(rp, cs_font(), x1 - 8 - dw, y, m->date, -1, dw + 1, cs_pen(CS_T_DIM));
  dp_text(rp, cs_bold(), x0 + 8, y, m->from, -1, x1 - x0 - dw - 60, cs_pen(CS_T_TEXT));
  y += lh;
  if (m->to[0]) {
    LONG w = cs_text_fit(rp, cs_font(), x0 + 8, y, "To:", 60, cs_pen(CS_T_DIM));
    dp_text(rp, cs_font(), x0 + 12 + w, y, m->to, -1, x1 - x0 - w - 20, cs_pen(CS_T_DIM));
    y += lh;
  }
  if (m->cc[0]) {
    LONG w = cs_text_fit(rp, cs_font(), x0 + 8, y, "Cc:", 60, cs_pen(CS_T_DIM));
    dp_text(rp, cs_font(), x0 + 12 + w, y, m->cc, -1, x1 - x0 - w - 20, cs_pen(CS_T_DIM));
    y += lh;
  }
  if (m->info) {
    cs_fill(rp, x0 + 8, y, x0 + 10, y + lh - 2, cs_pen(CS_T_ACCENT));
    dp_text(rp, cs_font(), x0 + 16, y + 1, m->info, -1, x1 - x0 - 24, cs_pen(CS_T_TEXT));
    y += lh + 2;
  }
  if (m->invite) {
    int k;
    for (k = 0; k < 4; k++) {
      LONG bx = x0 + d->invx[k], by = y + d->invr[k] * (lh + 6);
      if (bx + d->invw[k] > x1 - 2) continue;
      cs_fill(rp, bx, by, bx + d->invw[k] - 1, by + lh + 2, cs_pen(k == 0 ? CS_T_ACCENT : CS_T_PANEL));
      cs_rect(rp, bx, by, bx + d->invw[k] - 1, by + lh + 2, cs_pen(k == 0 ? CS_T_ACCENTDARK : CS_T_BORDER2));
      dp_text(rp, cs_font(), bx + 8, by + 2, tr(inv_labels[k]), -1, d->invw[k] - 10, cs_pen(k == 0 ? CS_T_ONACCENT : CS_T_TEXT));
    }
    y += (lh + 6) * d->invrows;
  }
  if (m->remote) {
    snprintf(b, sizeof b, tr("To protect your privacy, %d pictures on the web were not downloaded."), m->remote);
    cs_fill(rp, x0 + 6, y, x1 - 6, y + lh + 1, cs_pen(CS_T_BALLOON));
    cs_rect(rp, x0 + 6, y, x1 - 6, y + lh + 1, cs_pen(CS_T_BORDER2));
    cs_icon(rp, CS_IC_NOTE, x0 + 9, y + (lh + 2 - 12) / 2, 12, 0);
    dp_text(rp, cs_font(), x0 + 24, y + 2, b, -1, x1 - x0 - 34, cs_pen(CS_T_TEXT));
    y += lh + 4;
  }
  for (i = 0; i < m->natt; i++) {
    LONG cx = x0 + d->chipx[i], cy = _mtop(obj) + d->chipy[i], w;
    cs_fill(rp, cx, cy, cx + d->chipw[i] - 1, cy + lh + 1, cs_pen(CS_T_PANEL));
    cs_rect(rp, cx, cy, cx + d->chipw[i] - 1, cy + lh + 1, cs_pen(CS_T_BORDER2));
    cs_icon(rp, IC_ATTACH, cx + 3, cy + (lh + 2 - 12) / 2, 12, 0);
    w = dp_text(rp, cs_font(), cx + 18, cy + 2, m->att[i].name, -1, d->chipw[i] - 40, cs_pen(CS_T_TEXT));
    dp_text(rp, cs_small(), cx + 22 + w, cy + 2 + fh() - cs_small()->tf_YSize, m->att[i].size, -1, d->chipw[i] - w - 32, cs_pen(CS_T_DIM));
    cs_icon(rp, CS_IC_ARROWDOWN, cx + d->chipw[i] - 11, cy + (lh + 2 - 8) / 2, 8, 0);
  }
  cs_fill(rp, x0 + 6, _mtop(obj) + d->headh - 2, x1 - 6, _mtop(obj) + d->headh - 2, cs_pen(CS_T_BORDER));
}
static void draw_line(RData *d, Object *obj, struct RastPort *rp, int k, LONG y0)
{
  const RlLine *ln = &d->l.line[k];
  LONG x0 = _mleft(obj), y = y0 + ln->y - d->top;
  int q, j;
  for (q = 0; q < ln->quote; q++) {
    LONG bx = x0 + RL_MARGIN + q * RL_QUOTE_STEP + 1;
    cs_fill(rp, bx, y, bx + 1, y + ln->h - 1, cs_pen(q % 2 ? CS_T_DIM : CS_T_ACCENT));
  }
  if (ln->kind == RL_RULE) { cs_fill(rp, x0 + ln->x0, y + ln->h / 2, _mright(obj) - RL_MARGIN, y + ln->h / 2, cs_pen(CS_T_BORDER2)); return; }
  if (ln->kind == RL_IMAGE && rpic(d, ln->image)) {
    PicImg *p = rpic(d, ln->image);
    BltBitMapRastPort(p->bm, 0, 0, rp, x0 + ln->x0, y + 2, p->w, p->h, 0xC0);
    return;
  }
  if (ln->kind == RL_IMAGE) {
    const DnImage *im = d->l.doc && ln->image >= 0 && ln->image < d->l.doc->nimages ? &d->l.doc->images[ln->image] : NULL;
    LONG w = 120, bx = x0 + ln->x0;
    char a[100];
    if (im && im->width > 0 && im->width < _mwidth(obj) - ln->x0 - 8) w = im->width;
    if (w < 60) w = 60;
    cs_rect(rp, bx, y + 1, bx + w - 1, y + ln->h - 2, cs_pen(CS_T_BORDER2));
    cs_icon(rp, CS_IC_PICTURE, bx + 3, y + 3, 14, 1);
    dp_text(rp, cs_small(), bx + 20, y + 4, im && im->alt && im->alt[0] ? dp_l1(im->alt, a, sizeof a) : tr("(picture)"), -1, w - 24, cs_pen(CS_T_DIM));
    return;
  }
  if (ln->mark[0]) dp_text(rp, font_for(d, 0), x0 + ln->markx, y + 1, ln->mark, -1, 40, cs_pen(CS_T_DIM));
  for (j = 0; j < ln->nseg; j++) {
    const RlSeg *s = &d->l.seg[ln->seg + j];
    struct TextFont *tf = font_for(d, s->style);
    LONG pen = run_pen(s), ty = y + ln->h - tf->tf_YSize - 1;
    SetFont(rp, tf);
    SetSoftStyle(rp, (ULONG)(((s->style & DN_ST_ITALIC) ? FSF_ITALIC : 0) | ((s->style & DN_ST_UNDER) || s->link >= 0 ? FSF_UNDERLINED : 0)), FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
    SetAPen(rp, pen); SetDrMd(rp, JAM1);
    Move(rp, x0 + s->x, ty + tf->tf_Baseline);
    Text(rp, (STRPTR)d->l.text + s->off, (ULONG)s->len);
    if (s->style & DN_ST_STRIKE) cs_fill(rp, x0 + s->x, ty + tf->tf_YSize / 2, x0 + s->x + s->w - 1, ty + tf->tf_YSize / 2, pen);
    if (s->link >= 0 && s->link == d->hover) cs_fill(rp, x0 + s->x, ty + tf->tf_YSize, x0 + s->x + s->w - 1, ty + tf->tf_YSize, pen);
  }
  SetSoftStyle(rp, 0, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
}
static void draw_body(RData *d, Object *obj, struct RastPort *rp)
{
  LONG y0 = _mtop(obj) + d->headh, top = d->top, h = bodyh(d, obj);
  int k = rl_line_at(&d->l, top);
  struct Rectangle box;
  box.MinX = (WORD)_mleft(obj); box.MaxX = (WORD)_mright(obj); box.MinY = (WORD)y0; box.MaxY = (WORD)_mbottom(obj);
  cs_buf_clip(&d->buf, &box, 1);
  cs_fill(rp, _mleft(obj), y0, _mright(obj), _mbottom(obj), cs_pen(CS_T_WHITE));
  if (k < 0) { for (k = 0; k < d->l.nline && d->l.line[k].y + d->l.line[k].h <= top; k++) ; }
  for (; k >= 0 && k < d->l.nline && d->l.line[k].y < top + h; k++) draw_line(d, obj, rp, k, y0);
  cs_buf_clip(&d->buf, NULL, 0);
}
static void draw_all(RData *d, Object *obj)
{
  struct RastPort *rp = cs_buf_begin(&d->buf, obj);
  if (!d->laid || d->width != _mwidth(obj)) relayout(d, obj);
  clamp(d, obj);
  if (!d->m) {
    const char *e = d->empty ? d->empty : "Select an item to read";
    LONG w = cs_textlen(rp, cs_font(), e);
    cs_fill(rp, _mleft(obj), _mtop(obj), _mright(obj), _mbottom(obj), cs_pen(CS_T_CANVAS));
    cs_icon(rp, IC_MAIL, _mleft(obj) + _mwidth(obj) / 2 - 16, _mtop(obj) + _mheight(obj) / 2 - 40, 32, 1);
    cs_text_fit(rp, cs_font(), _mleft(obj) + (_mwidth(obj) - (w < _mwidth(obj) - 8 ? w : _mwidth(obj) - 8)) / 2, _mtop(obj) + _mheight(obj) / 2, e, _mwidth(obj) - 8, cs_pen(CS_T_DIM));
  } else {
    draw_header(d, obj, rp);
    draw_body(d, obj, rp);
  }
  cs_buf_show(&d->buf, obj, _mleft(obj), _mtop(obj), _mright(obj), _mbottom(obj));
  if (d->vs) SetAttrs(d->vs, MUIA_NoNotify, TRUE, MUIA_Prop_Entries, d->m ? d->l.height : 0, MUIA_Prop_Visible, bodyh(d, obj), MUIA_Prop_First, d->top, TAG_DONE);
}
static void scroll_to(RData *d, Object *obj, LONG top)
{
  LONG old = d->top;
  d->top = top;
  clamp(d, obj);
  if (d->top == old || !d->shown || !d->m) return;
  draw_body(d, obj, cs_buf_begin(&d->buf, obj));
  cs_buf_show(&d->buf, obj, _mleft(obj), _mtop(obj) + d->headh, _mright(obj), _mbottom(obj));
  if (d->vs) SetAttrs(d->vs, MUIA_NoNotify, TRUE, MUIA_Prop_First, d->top, TAG_DONE);
}
static int chip_at(RData *d, Object *obj, LONG mx, LONG my)
{
  int i;
  if (!d->m) return -1;
  for (i = 0; i < d->m->natt; i++)
    if (mx >= _mleft(obj) + d->chipx[i] && mx < _mleft(obj) + d->chipx[i] + d->chipw[i] && my >= _mtop(obj) + d->chipy[i] && my <= _mtop(obj) + d->chipy[i] + fh() + 4) return i;
  return -1;
}
static int link_at(RData *d, Object *obj, LONG mx, LONG my)
{
  if (!d->m || my < _mtop(obj) + d->headh) return -1;
  return rl_link_at(&d->l, (int)(mx - _mleft(obj)), my - _mtop(obj) - d->headh + d->top);
}

CS_DISPATCHER(rdispatch)
{
  RData *d;
  switch (msg->MethodID) {
  case OM_NEW: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;
    if (!(obj = (Object *)DoSuperMethodA(cl, obj, msg))) return 0;
    d = INST_DATA(cl, obj);
    memset(d, 0, sizeof *d);
    rl_init(&d->l);
    d->vs = (Object *)GetTagData(MUIA_Read_Scroll, 0, tags);
    d->zoom = 1; d->hover = -1; d->popatt = -1;
    CS_EHN(d, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY);
    return (ULONG)obj;
  }
  case OM_DISPOSE: d = INST_DATA(cl, obj); rl_free(&d->l); break;
  case OM_SET: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList, *t;
    d = INST_DATA(cl, obj);
    if ((t = FindTagItem(MUIA_Read_Msg, tags))) { rpics_free(d); d->m = (ReadMsg *)t->ti_Data; d->top = 0; d->laid = 0; d->hover = -1; if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT); }
    if ((t = FindTagItem(MUIA_Read_Top, tags))) scroll_to(d, obj, (LONG)t->ti_Data);
    if ((t = FindTagItem(MUIA_Read_Zoom, tags)) && (int)t->ti_Data != d->zoom) { d->zoom = (int)t->ti_Data; if (d->f[0]) open_fonts(d); if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT); }
    if ((t = FindTagItem(MUIA_Read_Empty, tags))) { d->empty = (const char *)t->ti_Data; if (d->shown && !d->m) MUI_Redraw(obj, MADF_DRAWOBJECT); }
    if ((t = FindTagItem(MUIA_Read_AttPop, tags))) {
      LONG v = (LONG)t->ti_Data;
      if (v >= 0 && v < 4 && d->popatt >= 0) { d->lastatt = d->popatt * 4 + (int)v; SetAttrs(obj, MUIA_Read_Att, d->lastatt, TAG_DONE); }
      d->popatt = -1;
    }
    break;
  }
  case OM_GET: {
    struct opGet *g = (struct opGet *)msg;
    d = INST_DATA(cl, obj);
    if (g->opg_AttrID == MUIA_Read_Hover) { *g->opg_Storage = (ULONG)d->hover; return TRUE; }
    if (g->opg_AttrID == MUIA_Read_Link) { *g->opg_Storage = (ULONG)d->lastlink; return TRUE; }
    if (g->opg_AttrID == MUIA_Read_Att) { *g->opg_Storage = (ULONG)d->lastatt; return TRUE; }
    if (g->opg_AttrID == MUIA_Read_Invite) { *g->opg_Storage = (ULONG)d->lastinv; return TRUE; }
    break;
  }
  case MUIM_AskMinMax:
    DoSuperMethodA(cl, obj, msg);
    CS_MINMAX(msg, 100, 300, MUI_MAXMAX, 60, 200, MUI_MAXMAX);
    return 0;
  case MUIM_Setup:
    if (!DoSuperMethodA(cl, obj, msg)) return FALSE;
    d = INST_DATA(cl, obj);
    cs_theme_setup(obj);
    cs_theme_handler(obj, &d->ehn);
    cs_ctx_attach(obj);
    open_fonts(d);
    d->scr = _screen(obj);
    return TRUE;
  case MUIM_Cleanup: {
    int i;
    d = INST_DATA(cl, obj);
    rpics_free(d);
    d->scr = NULL;
    cs_buf_free(&d->buf);
    for (i = 0; i < 4; i++) if (d->f[i]) { cs_close_font(d->f[i]); d->f[i] = NULL; }
    cs_theme_cleanup(obj);
    break;
  }
  case MUIM_Show: ((RData *)INST_DATA(cl, obj))->shown = 1; break;
  case MUIM_Hide: d = INST_DATA(cl, obj); d->shown = 0; cs_buf_free(&d->buf); break;
  case MUIM_Draw:
    DoSuperMethodA(cl, obj, msg);
    if (((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE)) draw_all(INST_DATA(cl, obj), obj);
    return 0;
  case MUIM_Read_Copy: {
    extern int clip_write(const char *s, long len);
    char *t;
    d = INST_DATA(cl, obj);
    if (!d->m || !d->laid) return 0;
    if ((t = rl_text(&d->l, 0, d->l.nline - 1))) { clip_write(t, (long)strlen(t)); dn_free(t); }
    return 1;
  }
  case MUIM_ContextMenuBuild: return (ULONG)cs_ctx_menu("Message", dc_ctx_reading, dc_nctx_reading);
  case MUIM_ContextMenuChoice: cs_ctx_choice(((struct MUIP_ContextMenuChoice *)msg)->item); return 0;
  case MUIM_HandleEvent: {
    struct IntuiMessage *im = ((struct MUIP_HandleEvent *)msg)->imsg;
    d = INST_DATA(cl, obj);
    if (!im || !d->shown) return 0;
    if (im->Class == IDCMP_RAWKEY) {
      LONG step = fh() + 3;
      if (!CS_INSIDE(obj, im)) return 0;
      if (im->Code == 0x7A || im->Code == 0x7B) { scroll_to(d, obj, d->top + (im->Code == 0x7A ? -3 : 3) * step); return MUI_EventHandlerRC_Eat; }
      return 0;
    }
    if (im->Class == IDCMP_MOUSEMOVE) {
      int k = CS_INSIDE(obj, im) ? link_at(d, obj, im->MouseX, im->MouseY) : -1;
      if (k != d->hover) { d->hover = k; MUI_Redraw(obj, MADF_DRAWOBJECT); SetAttrs(obj, MUIA_Read_Hover, k, TAG_DONE); }
      return 0;
    }
    if (im->Class == IDCMP_MOUSEBUTTONS && im->Code == SELECTDOWN && CS_INSIDE(obj, im)) {
      int c = chip_at(d, obj, im->MouseX, im->MouseY), k;
      struct Window *w = _window(obj);
      if (d->m && d->m->invite && im->MouseY >= _mtop(obj) + d->invy && im->MouseY <= _mtop(obj) + d->invy + (fh() + 9) * d->invrows) {
        int k;
        LONG row = (im->MouseY - _mtop(obj) - d->invy) / (fh() + 9);
        for (k = 0; k < 4; k++) if (d->invr[k] == row && im->MouseX >= _mleft(obj) + d->invx[k] && im->MouseX < _mleft(obj) + d->invx[k] + d->invw[k]) {
          d->lastinv = k;
          SetAttrs(obj, MUIA_Read_Invite, k, TAG_DONE);
          return MUI_EventHandlerRC_Eat;
        }
      }
      if (c >= 0 && w) {
        d->popatt = c;
        cs_popup(obj, w->LeftEdge + _mleft(obj) + d->chipx[c], w->TopEdge + _mtop(obj) + d->chipy[c] + fh() + 5, d->chipw[c], att_menu, NULL, 4, -1, MUIA_Read_AttPop);
        return MUI_EventHandlerRC_Eat;
      }
      k = link_at(d, obj, im->MouseX, im->MouseY);
      if (k >= 0) { d->lastlink = k; SetAttrs(obj, MUIA_Read_Link, k, TAG_DONE); return MUI_EventHandlerRC_Eat; }
      return 0;
    }
    return 0;
  }
  }
  return DoSuperMethodA(cl, obj, msg);
}
struct MUI_CustomClass *read_class(void)
{
  if (!rcls) rcls = MUI_CreateCustomClass(NULL, (STRPTR)MUIC_Area, NULL, sizeof(RData), (APTR)rdispatch);
  return rcls;
}
void read_class_free(void) { if (rcls) { MUI_DeleteCustomClass(rcls); rcls = NULL; } }
