/*
 * mlistmui.c - the message list as an MUI class: a virtual list that draws only the rows that show
 * (mlist.c decides the rows, their places and the selection), so 10,000s of messages scroll as fast
 * as ten. Three arrangements, as Outlook's: Compact (the sender and the time, then the subject and
 * the marks), Preview (and 1-3 lines of the message's first words) and Single (one line in
 * columns, their titles a header that sorts). Group headings with a triangle and their count,
 * conversations with a triangle that opens them, unread messages in bold with a bar in the accent
 * colour, flags, attachments, importance, pins and category colours. Drawn into an off-screen
 * buffer and shown in one blit; scrolled a little with the blitter. Keys while it is the active
 * object: the cursor keys, Page Up/Down, Home/End, Return (open), Del (Delete), Shift for ranges;
 * Ctrl-click adds and takes away, Shift-click selects a range.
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
#include "../core/datetime.h"

typedef struct {
  CS_CLASS_HEAD;
  MlView *v;
  Object *vs;
  CsBuffer buf;
  LONG top;
  int mode, dragging, header;
  ULONG lastsec, lastmic; int lastrow;
  const char *empty;
} LData;
static struct MUI_CustomClass *lcls;

static LONG fh(void) { return cs_font()->tf_YSize; }
static LONG headh(void) { return fh() + 8; }
static LONG areah(Object *obj) { return _mheight(obj) - headh(); }
static LONG area0(Object *obj) { return _mtop(obj) + headh(); }

/* the rows' heights for the arrangement */
static void heights(LData *d)
{
  LONG l = fh() + 2, pad = prefs.density ? 3 : 6;
  d->v->h_group = (int)(fh() + (prefs.density ? 6 : 10));
  d->v->h_child = (int)(l + 2 * (pad - 1));
  if (d->mode == LV_SINGLE) d->v->h_msg = (int)(l + 2 * (pad - 1));
  else d->v->h_msg = (int)(2 * l + 2 * pad + (d->mode == LV_PREVIEW ? (prefs.preview ? prefs.preview : 1) * l : 0));
}
static void clamp(LData *d, Object *obj)
{
  LONG maxtop = ml_height(d->v) - areah(obj);
  if (d->top > maxtop) d->top = maxtop;
  if (d->top < 0) d->top = 0;
}
static void update_scroll(LData *d, Object *obj)
{
  if (d->vs) SetAttrs(d->vs, MUIA_NoNotify, TRUE, MUIA_Prop_Entries, ml_height(d->v), MUIA_Prop_Visible, areah(obj), MUIA_Prop_First, d->top, TAG_DONE);
}

/* ---------------------------------------------------------------- drawing */
static void header(LData *d, Object *obj, struct RastPort *rp)
{
  LONG x0 = _mleft(obj), x1 = _mright(obj), y0 = _mtop(obj), y1 = y0 + headh() - 1;
  cs_fill(rp, x0, y0, x1, y1, cs_pen(CS_T_PANEL));
  cs_fill(rp, x0, y1, x1, y1, cs_pen(CS_T_BORDER));
  {
    /* All | Unread, then the arrangement at the right with its arrow */
    LONG x = x0 + 10, w;
    const char *all = tr("All"), *unr = tr("Unread");
    char arr[64];
    int f = d->v->filter;
    w = cs_textlen(rp, f == ML_FILT_ALL ? cs_bold() : cs_font(), all);
    cs_text(rp, f == ML_FILT_ALL ? cs_bold() : cs_font(), x, y0 + 4, all, cs_pen(f == ML_FILT_ALL ? CS_T_ACCENT : CS_T_TEXT));
    if (f == ML_FILT_ALL) cs_fill(rp, x, y1 - 2, x + w - 1, y1 - 1, cs_pen(CS_T_ACCENT));
    x += w + 14;
    w = cs_textlen(rp, f == ML_FILT_UNREAD ? cs_bold() : cs_font(), unr);
    cs_text(rp, f == ML_FILT_UNREAD ? cs_bold() : cs_font(), x, y0 + 4, unr, cs_pen(f == ML_FILT_UNREAD ? CS_T_ACCENT : CS_T_TEXT));
    if (f == ML_FILT_UNREAD) cs_fill(rp, x, y1 - 2, x + w - 1, y1 - 1, cs_pen(CS_T_ACCENT));
    {
      static const char *const by[] = { "By Date", "By Date Sent", "By From", "By To", "By Subject", "By Size", "By Importance",
                                         "By Flag", "By Categories", "By Attachments", "By Unread" };
      const char *b = tr(by[d->v->sort >= 0 && d->v->sort < 11 ? d->v->sort : 0]);
      LONG bw;
      snprintf(arr, sizeof arr, "%s", b);
      bw = cs_textlen(rp, cs_font(), arr);
      if (x1 - 24 - bw > x + 30) {
        cs_text(rp, cs_font(), x1 - 22 - bw, y0 + 4, arr, cs_pen(CS_T_DIM));
        cs_icon(rp, d->v->descending ? CS_IC_ARROWDOWN : CS_IC_ARROWUP, x1 - 18, y0 + (headh() - 12) / 2, 12, 0);
      }
    }
  }
}
static long tw_rp(void *ctx, const char *s) { return cs_textlen((struct RastPort *)ctx, cs_font(), s); }
static void header_single(LData *d, Object *obj, struct RastPort *rp)
{
  MlCols c;
  int i;
  LONG y0 = _mtop(obj), x0 = _mleft(obj);
  ml_columns((int)_mwidth(obj), tw_rp, rp, &c);
  for (i = 0; i < MLC_N; i++) {
    const char *t = ml_column_title(i);
    if (!c.w[i]) continue;
    if (i == MLC_ATTACH) cs_icon(rp, IC_ATTACH, x0 + c.x[i], y0 + (headh() - 12) / 2, 12, 0);
    else if (i == MLC_FLAG) cs_icon(rp, IC_FLAG, x0 + c.x[i] + 2, y0 + (headh() - 12) / 2, 12, 0);
    else if (i == MLC_IMP) dp_text(rp, cs_bold(), x0 + c.x[i] + 2, y0 + 4, "!", 1, c.w[i], cs_pen(CS_T_TEXT));
    else if (t[0]) cs_text_fit(rp, ml_column_sort(i) == d->v->sort ? cs_bold() : cs_font(), x0 + c.x[i] + 3, y0 + 4, t, c.w[i] - 6, cs_pen(CS_T_TEXT));
    if (ml_column_sort(i) == d->v->sort && c.w[i] > 30) cs_icon(rp, d->v->descending ? CS_IC_ARROWDOWN : CS_IC_ARROWUP, x0 + c.x[i] + c.w[i] - 12, y0 + (headh() - 10) / 2, 10, 0);
    if (i) cs_fill(rp, x0 + c.x[i] - 1, y0 + 3, x0 + c.x[i] - 1, y0 + headh() - 4, cs_pen(CS_T_BORDER));
  }
}
/* the marks at the right of a row from x1 leftwards: flag, attachment, importance, pin, categories */
static LONG marks(struct RastPort *rp, const DnMsg *m, LONG x1, LONG y, LONG h)
{
  LONG x = x1, iy = y + (h - 12) / 2;
  int i;
  if (m->flags & MF_FLAGGED) { x -= 14; cs_icon(rp, (m->flags & MF_COMPLETE) ? IC_FLAGDONE : IC_FLAG, x, iy, 12, 0); }
  if (m->flags & MF_ATTACH) { x -= 14; cs_icon(rp, IC_ATTACH, x, iy, 12, 0); }
  if (DN_MSG_IMP(m) == DN_IMP_HIGH) { x -= 10; cs_icon(rp, IC_HIGH, x - 2, iy, 12, 0); }
  else if (DN_MSG_IMP(m) == DN_IMP_LOW) { x -= 12; cs_icon(rp, IC_LOW, x, iy, 12, 0); }
  if (m->flags & MF_PINNED) { x -= 14; cs_icon(rp, IC_PIN, x, iy, 12, 0); }
  if (m->flags & MF_ANSWERED) { x -= 14; cs_icon(rp, IC_REPLY, x, iy, 12, 1); }
  else if (m->flags & MF_FORWARDED) { x -= 14; cs_icon(rp, IC_FORWARD, x, iy, 12, 1); }
  for (i = 0; i < 32 && m->cats; i++)
    if ((m->cats & (1u << i)) && ui.store && ui.store->cat[i].name) {
      x -= 8;
      cs_fill(rp, x, iy + 2, x + 5, iy + 9, dp_cat_pen(ui.store->cat[i].rgb));
    }
  return x;
}
static void draw_row(LData *d, Object *obj, struct RastPort *rp, int r)
{
  MlView *v = d->v;
  LONG x0 = _mleft(obj), x1 = _mright(obj), y = area0(obj) + ml_row_y(v, r) - d->top, h = ml_row_h(v, r), lh = fh() + 2;
  LONG pad = prefs.density ? 3 : 6, bg = cs_pen(CS_T_WHITE);
  const MlRow *row = &v->row[r];
  int sel = ml_is_selected(v, r), foc = r == v->focus;
  char a[160], b[64];
  if (sel) bg = cs_pen(CS_T_SELECTION);
  cs_fill(rp, x0, y, x1, y + h - 1, bg);
  if (row->kind == ML_GROUP) {
    const MlGroup *g = &v->group[row->ref];
    const char *lab = dn_group_label(&g->g);
    LONG w;
    dp_triangle(rp, x0 + 6, y + (h - 7) / 2, !g->collapsed, cs_pen(CS_T_DIM));
    if (g->g.kind == DN_GRP_TEXT) w = dp_text(rp, cs_bold(), x0 + 18, y + (h - fh()) / 2, dp_l1(lab, a, sizeof a), -1, x1 - x0 - 70, cs_pen(CS_T_TEXT));
    else if (g->g.kind == DN_GRP_CATEGORY && ui.store && ui.store->cat[g->g.arg & 31].name)
      w = dp_text(rp, cs_bold(), x0 + 18, y + (h - fh()) / 2, dp_l1(ui.store->cat[g->g.arg & 31].name, a, sizeof a), -1, x1 - x0 - 70, cs_pen(CS_T_TEXT));
    else w = cs_text_fit(rp, cs_bold(), x0 + 18, y + (h - fh()) / 2, lab, x1 - x0 - 70, cs_pen(CS_T_TEXT));
    snprintf(b, sizeof b, "%d", g->count);
    dp_text(rp, cs_font(), x0 + 18 + w + 8, y + (h - fh()) / 2, b, -1, 60, cs_pen(CS_T_DIM));
    cs_fill(rp, x0 + 2, y + h - 1, x1, y + h - 1, cs_pen(CS_T_BORDER));
  } else {
    const DnMsg *m = v->item[row->ref];
    int unread = !(m->flags & MF_READ), c = v->conv ? v->conv[row->ref] : -1;
    struct TextFont *sf = unread ? cs_bold() : cs_font();
    LONG tx = x0 + 18 + (row->kind == ML_CHILD ? 14 : 0), right;
    const char *who = m->from_name && m->from_name[0] ? m->from_name : m->from_addr;
    if (ui.folder && dn_folder_get(ui.store, ui.folder) &&
        (dn_folder_get(ui.store, ui.folder)->kind == FK_SENT || dn_folder_get(ui.store, ui.folder)->kind == FK_DRAFTS || dn_folder_get(ui.store, ui.folder)->kind == FK_OUTBOX))
      who = m->rcpt && m->rcpt[0] ? m->rcpt : tr("(no recipients)");
    if (unread) cs_fill(rp, x0 + 2, y + 2, x0 + 4, y + h - 3, cs_pen(CS_T_ACCENT));
    if (row->flags & ML_F_CONV) dp_triangle(rp, x0 + 8, y + pad + (lh - 7) / 2, (row->flags & ML_F_EXPANDED) != 0, cs_pen(CS_T_DIM));
    ml_format_date(m->received ? m->received : m->date, v->now, v->tzoff, v->week_start, b);
    if (d->mode == LV_SINGLE || row->kind == ML_CHILD) {
      MlCols cl;
      LONG ty = y + (h - fh()) / 2;
      if (row->kind == ML_CHILD) {
        LONG dw = dp_textlen(rp, cs_font(), b);
        right = marks(rp, m, x1 - 8 - dw - 6, y, h);
        dp_text(rp, cs_font(), x1 - 6 - dw, ty, b, -1, dw + 1, cs_pen(CS_T_DIM));
        dp_text(rp, sf, tx, ty, dp_l1(who, a, sizeof a), -1, (right - tx) / 2, cs_pen(CS_T_TEXT));
        dp_text(rp, cs_font(), tx + (right - tx) / 2 + 6, ty, dp_l1(m->subject[0] ? m->subject : tr("(no subject)"), a, sizeof a), -1, (right - tx) / 2 - 8, cs_pen(CS_T_DIM));
      } else {
        char sz[16];
        ml_columns((int)_mwidth(obj), tw_rp, rp, &cl);
        if (cl.w[MLC_IMP] && DN_MSG_IMP(m) == DN_IMP_HIGH) cs_icon(rp, IC_HIGH, x0 + cl.x[MLC_IMP] - 2, y + (h - 12) / 2, 12, 0);
        if (cl.w[MLC_IMP] && DN_MSG_IMP(m) == DN_IMP_LOW) cs_icon(rp, IC_LOW, x0 + cl.x[MLC_IMP] - 2, y + (h - 12) / 2, 12, 0);
        cs_icon(rp, unread ? IC_UNREAD : (m->flags & MF_ANSWERED) ? IC_REPLY : (m->flags & MF_FORWARDED) ? IC_FORWARD : IC_MAIL,
                x0 + cl.x[MLC_ICON] + 2, y + (h - 12) / 2, 12, !unread);
        if (row->flags & ML_F_CONV) dp_triangle(rp, x0 + cl.x[MLC_ICON] - 8 > x0 ? x0 + cl.x[MLC_ICON] - 8 : x0 + 1, y + (h - 7) / 2, (row->flags & ML_F_EXPANDED) != 0, cs_pen(CS_T_DIM));
        if (m->flags & MF_ATTACH) cs_icon(rp, IC_ATTACH, x0 + cl.x[MLC_ATTACH], y + (h - 12) / 2, 12, 0);
        dp_text(rp, sf, x0 + cl.x[MLC_FROM] + 3, ty, dp_l1(who, a, sizeof a), -1, cl.w[MLC_FROM] - 6, cs_pen(CS_T_TEXT));
        dp_text(rp, sf, x0 + cl.x[MLC_SUBJECT] + 3, ty, dp_l1(m->subject[0] ? m->subject : tr("(no subject)"), a, sizeof a), -1, cl.w[MLC_SUBJECT] - 6,
                cs_pen(unread ? CS_T_ACCENT : CS_T_TEXT));
        dp_text(rp, cs_font(), x0 + cl.x[MLC_DATE] + 3, ty, b, -1, cl.w[MLC_DATE] - 6, cs_pen(CS_T_DIM));
        if (cl.w[MLC_SIZE]) { ml_format_size(m->len, sz); dp_text(rp, cs_font(), x0 + cl.x[MLC_SIZE] + 3, ty, sz, -1, cl.w[MLC_SIZE] - 6, cs_pen(CS_T_DIM)); }
        if (cl.w[MLC_CATS]) {
          int i;
          LONG cx = x0 + cl.x[MLC_CATS] + 3;
          for (i = 0; i < 32 && m->cats; i++) if ((m->cats & (1u << i)) && ui.store->cat[i].name && cx < x0 + cl.x[MLC_CATS] + cl.w[MLC_CATS] - 8) {
            cs_fill(rp, cx, y + (h - 8) / 2, cx + 5, y + (h - 8) / 2 + 7, dp_cat_pen(ui.store->cat[i].rgb)); cx += 8;
          }
        }
        if (m->flags & MF_FLAGGED) cs_icon(rp, (m->flags & MF_COMPLETE) ? IC_FLAGDONE : IC_FLAG, x0 + cl.x[MLC_FLAG] + 3, y + (h - 12) / 2, 12, 0);
        else if (m->flags & MF_PINNED) cs_icon(rp, IC_PIN, x0 + cl.x[MLC_FLAG] + 3, y + (h - 12) / 2, 12, 0);
      }
    } else {
      /* Compact and Preview: the sender and the time; the subject and the marks; the first words */
      LONG dw = dp_textlen(rp, cs_font(), b), y1 = y + pad, y2 = y1 + lh, y3 = y2 + lh;
      int lines = d->mode == LV_PREVIEW ? (prefs.preview ? prefs.preview : 1) : 0, k;
      dp_text(rp, sf, tx, y1, dp_l1(who, a, sizeof a), -1, x1 - tx - dw - 12, cs_pen(CS_T_TEXT));
      if (c >= 0 && v->cn[c] > 1) {
        char nb[12];
        LONG sw = dp_textlen(rp, sf, a);
        snprintf(nb, sizeof nb, "(%d)", v->cn[c]);
        if (tx + sw + 40 < x1 - dw - 12) dp_text(rp, cs_font(), tx + sw + 6, y1, nb, -1, 40, cs_pen(CS_T_DIM));
      }
      dp_text(rp, unread ? cs_bold() : cs_font(), x1 - 6 - dw, y1, b, -1, dw + 1, cs_pen(unread ? CS_T_ACCENT : CS_T_DIM));
      right = marks(rp, m, x1 - 4, y2, lh);
      dp_text(rp, unread ? cs_bold() : cs_font(), tx, y2, dp_l1(m->subject[0] ? m->subject : tr("(no subject)"), a, sizeof a), -1, right - tx - 4,
              cs_pen(unread ? CS_T_ACCENT : CS_T_TEXT));
      if (lines && m->preview && m->preview[0]) {
        /* the preview broken over its lines at spaces */
        const char *p = dp_l1(m->preview, a, sizeof a);
        for (k = 0; k < lines && *p; k++) {
          struct TextExtent te;
          ULONG n = (ULONG)strlen(p), fit;
          SetFont(rp, cs_font());
          fit = TextFit(rp, (STRPTR)p, n, &te, NULL, 1, (ULONG)(x1 - tx - 8), 200);
          if (fit < n && k < lines - 1) { ULONG s = fit; while (s > 0 && p[s] != ' ') s--; if (s > 0) fit = s; }
          dp_text(rp, cs_font(), tx, y3 + k * lh, p, k == lines - 1 ? (LONG)n : (LONG)fit, x1 - tx - 8, cs_pen(CS_T_DIM));
          p += fit;
          while (*p == ' ') p++;
        }
      }
    }
    cs_fill(rp, x0 + 2, y + h - 1, x1, y + h - 1, cs_pen(CS_T_BORDER));
  }
  if (foc) {
    /* the focus: a dotted frame, as the target's list has it */
    LONG i;
    SetAPen(rp, cs_pen(CS_T_DIM));
    for (i = x0 + 1; i < x1; i += 2) { WritePixel(rp, i, y); WritePixel(rp, i, y + h - 2); }
    for (i = y; i < y + h - 1; i += 2) { WritePixel(rp, x0 + 1, i); WritePixel(rp, x1 - 1, i); }
  }
}
static void draw_rows(LData *d, Object *obj, struct RastPort *rp, LONG ytop, LONG ybot)
{
  int a, b, r;
  LONG yend;
  struct Rectangle box;
  box.MinX = (WORD)_mleft(obj); box.MaxX = (WORD)_mright(obj); box.MinY = (WORD)ytop; box.MaxY = (WORD)ybot;
  cs_buf_clip(&d->buf, &box, 1);
  ml_visible(d->v, d->top + ytop - area0(obj), ybot - ytop + 1, &a, &b);
  for (r = a; r <= b; r++) draw_row(d, obj, rp, r);
  yend = area0(obj) + ml_height(d->v) - d->top;
  if (yend <= ybot) {
    cs_fill(rp, _mleft(obj), yend > ytop ? yend : ytop, _mright(obj), ybot, cs_pen(CS_T_WHITE));
    if (!d->v->nrow && d->empty && ytop <= area0(obj) + 30) {
      LONG w = cs_textlen(rp, cs_font(), d->empty);
      cs_text_fit(rp, cs_font(), _mleft(obj) + (_mwidth(obj) - (w < _mwidth(obj) - 8 ? w : _mwidth(obj) - 8)) / 2, area0(obj) + 20, d->empty, _mwidth(obj) - 8, cs_pen(CS_T_DIM));
    }
  }
  cs_buf_clip(&d->buf, NULL, 0);
}
static void draw_all(LData *d, Object *obj)
{
  struct RastPort *rp = cs_buf_begin(&d->buf, obj);
  clamp(d, obj);
  if (d->mode == LV_SINGLE) { cs_fill(rp, _mleft(obj), _mtop(obj), _mright(obj), _mtop(obj) + headh() - 1, cs_pen(CS_T_PANEL)); header_single(d, obj, rp);
                               cs_fill(rp, _mleft(obj), _mtop(obj) + headh() - 1, _mright(obj), _mtop(obj) + headh() - 1, cs_pen(CS_T_BORDER)); }
  else header(d, obj, rp);
  draw_rows(d, obj, rp, area0(obj), _mbottom(obj));
  cs_buf_show(&d->buf, obj, _mleft(obj), _mtop(obj), _mright(obj), _mbottom(obj));
  update_scroll(d, obj);
}
static void scroll_to(LData *d, Object *obj, LONG top)
{
  LONG old = d->top;
  d->top = top;
  clamp(d, obj);
  if (d->top == old || !d->shown) return;
  /* the blitter moves what still shows (the header stays: it is outside the moved strip) */
  {
    LONG dy = d->top - old;
    if (dy > -areah(obj) / 2 && dy < areah(obj) / 2 && d->buf.ok) {
      struct RastPort *rp = cs_buf_begin(&d->buf, obj);
      ScrollRaster(rp, 0, dy, _mleft(obj), area0(obj), _mright(obj), _mbottom(obj));
      if (dy > 0) draw_rows(d, obj, rp, _mbottom(obj) - dy + 1, _mbottom(obj));
      else draw_rows(d, obj, rp, area0(obj), area0(obj) - dy - 1);
      cs_buf_show(&d->buf, obj, _mleft(obj), area0(obj), _mright(obj), _mbottom(obj));
      update_scroll(d, obj);
      return;
    }
  }
  MUI_Redraw(obj, MADF_DRAWUPDATE);
}
static void show_focus(LData *d, Object *obj)
{
  if (d->v->focus >= 0) d->top = ml_scroll_to(d->v, d->v->focus, d->top, areah(obj));
  clamp(d, obj);
}
static void changed(LData *d, Object *obj)
{
  show_focus(d, obj);
  if (d->shown) MUI_Redraw(obj, MADF_DRAWUPDATE);
  SetAttrs(obj, MUIA_MList_Changed, TRUE, TAG_DONE);
}

/* ---------------------------------------------------------------- input */
static int is_active(Object *obj) { return _win(obj) && cs_get(_win(obj), MUIA_Window_ActiveObject) == (ULONG)obj; }
static void header_click(LData *d, Object *obj, LONG mx)
{
  if (d->mode == LV_SINGLE) {
    MlCols c;
    int i;
    ml_columns((int)_mwidth(obj), tw_rp, _rp(obj), &c);
    for (i = 0; i < MLC_N; i++) if (c.w[i] && mx >= _mleft(obj) + c.x[i] && mx < _mleft(obj) + c.x[i] + c.w[i]) { SetAttrs(obj, MUIA_MList_Header, i + 1, TAG_DONE); return; }
    return;
  }
  {
    struct RastPort *rp = _rp(obj);
    LONG x = _mleft(obj) + 10, wa = cs_textlen(rp, cs_bold(), tr("All")), wu = cs_textlen(rp, cs_bold(), tr("Unread"));
    if (mx >= x && mx < x + wa + 7) SetAttrs(obj, MUIA_MList_Header, 100 + ML_FILT_ALL, TAG_DONE);
    else if (mx >= x + wa + 7 && mx < x + wa + 14 + wu + 7) SetAttrs(obj, MUIA_MList_Header, 100 + ML_FILT_UNREAD, TAG_DONE);
    else if (mx > _mright(obj) - 22) SetAttrs(obj, MUIA_MList_Header, 200, TAG_DONE);    /* the arrow: reverse */
    else if (mx > _mright(obj) - 130) SetAttrs(obj, MUIA_MList_Header, 201, TAG_DONE);   /* the arrangement: its list */
  }
}
static int key(LData *d, Object *obj, struct IntuiMessage *im)
{
  UWORD c = im->Code, q = im->Qualifier;
  int sh = (q & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0, k = -1;
  LONG page = areah(obj) / (d->v->h_msg > 0 ? d->v->h_msg : 20);
  if (q & (IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)) return 0;
  if (c == 0x7A || c == 0x7B) { scroll_to(d, obj, d->top + (c == 0x7A ? -3 : 3) * (fh() + 4)); return 1; }   /* the wheel */
  if (!is_active(obj)) return 0;
  switch (c) {
  case 0x4C: k = ML_KEY_UP; break;
  case 0x4D: k = ML_KEY_DOWN; break;
  case 0x4F: k = ML_KEY_LEFT; break;
  case 0x4E: k = ML_KEY_RIGHT; break;
  case 0x48: k = ML_KEY_PGUP; break;
  case 0x49: k = ML_KEY_PGDN; break;
  case 0x70: k = ML_KEY_HOME; break;
  case 0x71: k = ML_KEY_END; break;
  case 0x44: case 0x43: if (ml_row_msg(d->v, d->v->focus)) SetAttrs(obj, MUIA_MList_Open, TRUE, TAG_DONE); return 1;
  case 0x46: DoMethod(_app(obj), MUIM_Application_ReturnID, ID_DELETE); return 1;
  }
  if (k < 0) return 0;
  if (sh && (k == ML_KEY_UP || k == ML_KEY_DOWN) && d->v->anchor < 0) d->v->anchor = d->v->focus;
  ml_key(d->v, k, (int)page, sh && (k != ML_KEY_LEFT && k != ML_KEY_RIGHT));
  changed(d, obj);
  return 1;
}

CS_DISPATCHER(ldispatch)
{
  LData *d;
  switch (msg->MethodID) {
  case OM_NEW: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;
    if (!(obj = (Object *)cs_new_nofill(cl, obj, msg))) return 0;
    d = INST_DATA(cl, obj);
    memset(d, 0, sizeof *d);
    d->v = (MlView *)GetTagData(MUIA_MList_View, 0, tags);
    d->vs = (Object *)GetTagData(MUIA_MList_Scroll, 0, tags);
    d->mode = (int)GetTagData(MUIA_MList_Mode, LV_COMPACT, tags);
    d->lastrow = -1;
    CS_EHN(d, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY);
    return (ULONG)obj;
  }
  case OM_SET: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList, *t;
    d = INST_DATA(cl, obj);
    if ((t = FindTagItem(MUIA_MList_Header, tags))) d->header = (int)t->ti_Data;
    if ((t = FindTagItem(MUIA_MList_Top, tags))) scroll_to(d, obj, (LONG)t->ti_Data);
    if ((t = FindTagItem(MUIA_MList_Mode, tags)) && (int)t->ti_Data != d->mode) { d->mode = (int)t->ti_Data; heights(d); ml_rows(d->v); if (d->shown) { show_focus(d, obj); MUI_Redraw(obj, MADF_DRAWUPDATE); } }
    if ((t = FindTagItem(MUIA_MList_Empty, tags))) { d->empty = (const char *)t->ti_Data; if (d->shown && !d->v->nrow) MUI_Redraw(obj, MADF_DRAWUPDATE); }
    break;
  }
  case OM_GET:
    if (((struct opGet *)msg)->opg_AttrID == MUIA_MList_Header) { *((struct opGet *)msg)->opg_Storage = (ULONG)((LData *)INST_DATA(cl, obj))->header; return TRUE; }
    if (((struct opGet *)msg)->opg_AttrID == MUIA_MList_Changed || ((struct opGet *)msg)->opg_AttrID == MUIA_MList_Open) { *((struct opGet *)msg)->opg_Storage = TRUE; return TRUE; }
    break;
  case MUIM_AskMinMax:
    DoSuperMethodA(cl, obj, msg);
    CS_MINMAX(msg, 120, 260, MUI_MAXMAX, 60, 200, MUI_MAXMAX);
    return 0;
  case MUIM_Setup:
    if (!DoSuperMethodA(cl, obj, msg)) return FALSE;
    d = INST_DATA(cl, obj);
    cs_theme_setup(obj);
    cs_theme_handler(obj, &d->ehn);
    cs_ctx_attach(obj);
    heights(d);
    ml_rows(d->v);
    return TRUE;
  case MUIM_Cleanup:
    d = INST_DATA(cl, obj);
    cs_buf_free(&d->buf);
    cs_theme_cleanup(obj);
    break;
  case MUIM_Show: ((LData *)INST_DATA(cl, obj))->shown = 1; break;
  case MUIM_Hide: d = INST_DATA(cl, obj); d->shown = 0; cs_buf_free(&d->buf); break;
  /* the view draws its whole area off screen and shows it in one blit; its own redraws ask for
     MADF_DRAWUPDATE, which MUI doesn't clear to the background first (MADF_DRAWOBJECT does, and
     at each hover or scroll that showed as a flash) */
  case MUIM_Draw:
    DoSuperMethodA(cl, obj, msg);
    if (((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE)) draw_all(INST_DATA(cl, obj), obj);
    return 0;
  case MUIM_MList_Refresh:
    d = INST_DATA(cl, obj);
    heights(d);
    ml_rows(d->v);
    if (d->shown) { show_focus(d, obj); MUI_Redraw(obj, MADF_DRAWUPDATE); }
    return 0;
  case MUIM_MList_Redraw:
    d = INST_DATA(cl, obj);
    if (d->shown) MUI_Redraw(obj, MADF_DRAWUPDATE);
    return 0;
  case MUIM_ContextMenuBuild: {
    struct MUIP_ContextMenuBuild *m = (struct MUIP_ContextMenuBuild *)msg;
    int r;
    d = INST_DATA(cl, obj);
    if (d->shown && m->my >= area0(obj)) {
      r = ml_row_at(d->v, m->my - area0(obj) + d->top);
      if (r >= 0 && !ml_is_selected(d->v, r)) { ml_select(d->v, r, ML_SEL_ONLY); changed(d, obj); }
    }
    return (ULONG)cs_ctx_menu("Message", dc_ctx_message, dc_nctx_message);
  }
  case MUIM_ContextMenuChoice:
    cs_ctx_choice(((struct MUIP_ContextMenuChoice *)msg)->item);
    return 0;
  case MUIM_HandleEvent: {
    struct IntuiMessage *im = ((struct MUIP_HandleEvent *)msg)->imsg;
    d = INST_DATA(cl, obj);
    if (!im || !d->shown) return 0;
    if (im->Class == IDCMP_RAWKEY) {
      if ((im->Code == 0x7A || im->Code == 0x7B) && !CS_INSIDE(obj, im)) return 0;
      return key(d, obj, im) ? MUI_EventHandlerRC_Eat : 0;
    }
    if (im->Class == IDCMP_MOUSEBUTTONS) {
      if (im->Code == SELECTDOWN && CS_INSIDE(obj, im)) {
        int r, sh = (im->Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0, ct = (im->Qualifier & IEQUALIFIER_CONTROL) != 0;
        set(_win(obj), MUIA_Window_ActiveObject, (ULONG)obj);
        if (im->MouseY < area0(obj)) { header_click(d, obj, im->MouseX); return MUI_EventHandlerRC_Eat; }
        r = ml_row_at(d->v, im->MouseY - area0(obj) + d->top);
        if (r < 0) return MUI_EventHandlerRC_Eat;
        /* the triangle of a heading or a conversation, or a heading's whole row */
        if (d->v->row[r].kind == ML_GROUP || ((d->v->row[r].flags & ML_F_CONV) && im->MouseX < _mleft(obj) + 17 && d->mode != LV_SINGLE) ||
            ((d->v->row[r].flags & ML_F_CONV) && d->mode == LV_SINGLE && im->MouseX < _mleft(obj) + 16)) {
          if (d->v->row[r].kind == ML_GROUP && (sh || ct)) { ml_select(d->v, r, ML_SEL_ONLY); changed(d, obj); return MUI_EventHandlerRC_Eat; }
          ml_toggle(d->v, r);
          if (d->v->row[r].kind != ML_GROUP) ml_select(d->v, r, ML_SEL_ONLY);
          changed(d, obj);
          return MUI_EventHandlerRC_Eat;
        }
        if (!sh && !ct && r == d->lastrow && DoubleClick(d->lastsec, d->lastmic, im->Seconds, im->Micros)) {
          d->lastrow = -1;
          SetAttrs(obj, MUIA_MList_Open, TRUE, TAG_DONE);
          return MUI_EventHandlerRC_Eat;
        }
        d->lastsec = im->Seconds; d->lastmic = im->Micros; d->lastrow = r;
        ml_select(d->v, r, sh ? ML_SEL_RANGE : ct ? ML_SEL_TOGGLE : ML_SEL_ONLY);
        d->dragging = !sh && !ct;
        changed(d, obj);
        return MUI_EventHandlerRC_Eat;
      }
      if (im->Code == SELECTUP && d->dragging) { d->dragging = 0; return MUI_EventHandlerRC_Eat; }
      return 0;
    }
    if (im->Class == IDCMP_MOUSEMOVE && d->dragging) {
      /* dragging down the list selects a range, as in the target */
      int r = ml_row_at(d->v, im->MouseY - area0(obj) + d->top);
      if (im->MouseY > _mbottom(obj)) scroll_to(d, obj, d->top + d->v->h_child);
      else if (im->MouseY < area0(obj)) scroll_to(d, obj, d->top - d->v->h_child);
      if (r >= 0 && r != d->v->focus) { ml_select(d->v, r, ML_SEL_RANGE); changed(d, obj); }
      return MUI_EventHandlerRC_Eat;
    }
    return 0;
  }
  }
  return DoSuperMethodA(cl, obj, msg);
}
struct MUI_CustomClass *mlist_class(void)
{
  if (!lcls) lcls = MUI_CreateCustomClass(NULL, (STRPTR)MUIC_Area, NULL, sizeof(LData), (APTR)ldispatch);
  return lcls;
}
void mlist_class_free(void) { if (lcls) { MUI_DeleteCustomClass(lcls); lcls = NULL; } }
