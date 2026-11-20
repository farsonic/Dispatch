/*
 * fpanemui.c - the folder pane as an MUI class: Favorites, then each account's folders as a tree
 * (fpane.c makes the rows), each row its triangle, its folder's icon, its name and its count (unread
 * in the accent colour; Drafts and Outbox their total), the folder shown lit with an accent edge.
 * A click on a triangle opens or closes it; elsewhere it shows the folder (MUIA_FPane_Folder).
 * The right mouse button gives the Folder commands. Draws only the rows that show.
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

typedef struct { CS_CLASS_HEAD; FpView *v; Object *vs; LONG top; u32 sel; int hot; CsBuffer buf; } PData;
static struct MUI_CustomClass *pcls;

static LONG rowh(void) { return cs_font()->tf_YSize + (prefs.density ? 4 : 7); }
static LONG vis(Object *obj) { LONG n = _mheight(obj) / rowh(); return n > 0 ? n : 1; }
static void clamp(PData *d, Object *obj)
{
  if (d->top > d->v->nrow - vis(obj)) d->top = d->v->nrow - vis(obj);
  if (d->top < 0) d->top = 0;
}
static int kind_icon(int k)
{
  switch (k) {
  case FK_INBOX: return IC_INBOX; case FK_DRAFTS: return IC_DRAFT; case FK_SENT: return IC_SENT; case FK_DELETED: return IC_TRASH;
  case FK_JUNK: return IC_JUNK; case FK_ARCHIVE: return IC_ARCHIVE; case FK_OUTBOX: return IC_OUTBOX; case FK_SEARCH: return IC_SEARCHFOLDER;
  }
  return IC_FOLDER;
}
static void draw_row(PData *d, Object *obj, struct RastPort *rp, int r)
{
  LONG x0 = _mleft(obj), x1 = _mright(obj), y = _mtop(obj) + (r - d->top) * rowh(), h = rowh(), fh = cs_font()->tf_YSize;
  const FpRow *row;
  char t[100], c[16];
  int lit;
  cs_fill(rp, x0, y, x1, y + h - 1, cs_pen(CS_T_PANEL));
  if (r < 0 || r >= d->v->nrow) return;
  row = &d->v->row[r];
  lit = (row->kind == FP_FOLDER || row->kind == FP_FAV) && row->id == d->sel;
  if (lit) { cs_fill(rp, x0, y, x1, y + h - 1, cs_pen(CS_T_CHECKED)); cs_fill(rp, x0, y + 2, x0 + 2, y + h - 3, cs_pen(CS_T_ACCENT)); }
  else if (r == d->hot) cs_fill(rp, x0, y, x1, y + h - 1, cs_pen(CS_T_NAVHOVER));
  if (row->kind == FP_FAVHEAD || row->kind == FP_ACCOUNT) {
    const char *name = row->kind == FP_FAVHEAD ? tr("Favorites") : NULL;
    dp_triangle(rp, x0 + 5, y + (h - 7) / 2, row->open, cs_pen(CS_T_DIM));
    if (name) cs_text_fit(rp, cs_bold(), x0 + 16, y + (h - fh) / 2, name, x1 - x0 - 18, cs_pen(CS_T_TEXT));
    else {
      DnAccount *a = dn_account_get(ui.store, row->id);
      const char *n = a ? (a->kind == DN_ACC_LOCAL && (!a->name || !a->name[0] || !strcmp(a->name, "On This Computer")) ? tr("On This Computer") : dp_l1(a->address && a->address[0] ? a->address : a->name, t, sizeof t)) : "?";
      dp_text(rp, cs_bold(), x0 + 16, y + (h - fh) / 2, n, -1, x1 - x0 - 18, cs_pen(CS_T_TEXT));
    }
    return;
  }
  {
    DnFolder *f = dn_folder_get(ui.store, row->id);
    LONG x = x0 + 4 + row->depth * 10, cw = 0;
    u32 n;
    if (!f) return;
    if (row->kids) dp_triangle(rp, x, y + (h - 7) / 2, row->open, cs_pen(CS_T_DIM));
    x += 9;
    cs_icon(rp, kind_icon(f->kind), x, y + (h - 14) / 2, 14, 0);
    x += 18;
    n = fp_count(f);
    if (n) {
      struct TextFont *tf = f->kind == FK_DRAFTS || f->kind == FK_OUTBOX ? cs_font() : cs_bold();
      snprintf(c, sizeof c, n > 99999 ? "99999+" : "%lu", (unsigned long)n);
      cw = dp_textlen(rp, tf, c);
      dp_text(rp, tf, x1 - 4 - cw, y + (h - fh) / 2, c, -1, cw + 1, cs_pen(f->kind == FK_DRAFTS || f->kind == FK_OUTBOX ? CS_T_DIM : CS_T_ACCENT));
    }
    fp_folder_title(f, t, sizeof t);
    dp_text(rp, f->unread && f->kind != FK_DRAFTS && f->kind != FK_OUTBOX ? cs_bold() : cs_font(), x, y + (h - fh) / 2, t, -1, x1 - x - cw - 10, cs_pen(CS_T_TEXT));
  }
}
static void draw_all(PData *d, Object *obj)
{
  struct RastPort *rp;
  LONG n, r;
  rp = cs_buf_begin(&d->buf, obj);
  n = vis(obj) + 1;
  clamp(d, obj);
  for (r = 0; r < n; r++) draw_row(d, obj, rp, (int)(d->top + r));
  cs_buf_show(&d->buf, obj, _mleft(obj), _mtop(obj), _mright(obj), _mbottom(obj));
  if (d->vs) SetAttrs(d->vs, MUIA_NoNotify, TRUE, MUIA_Prop_Entries, d->v->nrow, MUIA_Prop_Visible, vis(obj), MUIA_Prop_First, d->top, TAG_DONE);
}
static int row_at(PData *d, Object *obj, LONG my) { LONG r = d->top + (my - _mtop(obj)) / rowh(); return my < _mtop(obj) || r >= d->v->nrow ? -1 : (int)r; }

CS_DISPATCHER(pdispatch)
{
  PData *d;
  switch (msg->MethodID) {
  case OM_NEW: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;
    if (!(obj = (Object *)cs_new_nofill(cl, obj, msg))) return 0;
    d = INST_DATA(cl, obj);
    memset(d, 0, sizeof *d);
    d->v = (FpView *)GetTagData(MUIA_FPane_View, 0, tags);
    d->vs = (Object *)GetTagData(MUIA_FPane_Scroll, 0, tags);
    d->hot = -1;
    CS_EHN(d, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY);
    return (ULONG)obj;
  }
  case OM_SET: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList, *t;
    d = INST_DATA(cl, obj);
    if ((t = FindTagItem(MUIA_FPane_Top, tags)) && (LONG)t->ti_Data != d->top) { d->top = (LONG)t->ti_Data; if (d->shown) MUI_Redraw(obj, MADF_DRAWUPDATE); }
    if ((t = FindTagItem(MUIA_FPane_Folder, tags))) {
      int r;
      d->sel = (u32)t->ti_Data;
      if (d->shown) {
        r = fp_row_of_folder(d->v, d->sel);
        if (r >= 0 && (r < d->top || r >= d->top + vis(obj))) d->top = r - vis(obj) / 2;
        MUI_Redraw(obj, MADF_DRAWUPDATE);
      }
    }
    break;
  }
  case OM_GET:
    if (((struct opGet *)msg)->opg_AttrID == MUIA_FPane_Folder) { *((struct opGet *)msg)->opg_Storage = ((PData *)INST_DATA(cl, obj))->sel; return TRUE; }
    break;
  case MUIM_AskMinMax:
    DoSuperMethodA(cl, obj, msg);
    CS_MINMAX(msg, 90, 140, MUI_MAXMAX, 40, 200, MUI_MAXMAX);
    return 0;
  case MUIM_Setup:
    if (!DoSuperMethodA(cl, obj, msg)) return FALSE;
    d = INST_DATA(cl, obj);
    cs_theme_setup(obj);
    cs_theme_handler(obj, &d->ehn);
    cs_ctx_attach(obj);
    d->v->rowh = (int)rowh();
    return TRUE;
  case MUIM_Cleanup: d = INST_DATA(cl, obj); cs_buf_free(&d->buf); cs_theme_cleanup(obj); break;
  case MUIM_Show: ((PData *)INST_DATA(cl, obj))->shown = 1; break;
  case MUIM_Hide: d = INST_DATA(cl, obj); d->shown = 0; cs_buf_free(&d->buf); break;
  /* the view draws its whole area off screen and shows it in one blit; its own redraws ask for
     MADF_DRAWUPDATE, which MUI doesn't clear to the background first (MADF_DRAWOBJECT does, and
     at each hover or scroll that showed as a flash) */
  case MUIM_Draw:
    DoSuperMethodA(cl, obj, msg);
    if (((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE)) draw_all(INST_DATA(cl, obj), obj);
    return 0;
  case MUIM_FPane_Refresh:
    d = INST_DATA(cl, obj);
    d->v->rowh = (int)rowh();
    if (d->shown) MUI_Redraw(obj, MADF_DRAWUPDATE);
    return 0;
  case MUIM_ContextMenuBuild: {
    struct MUIP_ContextMenuBuild *m = (struct MUIP_ContextMenuBuild *)msg;
    int r;
    d = INST_DATA(cl, obj);
    r = row_at(d, obj, m->my);
    if (r >= 0 && (d->v->row[r].kind == FP_FOLDER || d->v->row[r].kind == FP_FAV) && d->v->row[r].id != d->sel) SetAttrs(obj, MUIA_FPane_Folder, d->v->row[r].id, TAG_DONE);
    return (ULONG)cs_ctx_menu("Folder", dc_ctx_folder, dc_nctx_folder);
  }
  case MUIM_ContextMenuChoice: cs_ctx_choice(((struct MUIP_ContextMenuChoice *)msg)->item); return 0;
  case MUIM_HandleEvent: {
    struct IntuiMessage *im = ((struct MUIP_HandleEvent *)msg)->imsg;
    int r;
    d = INST_DATA(cl, obj);
    if (!im || !d->shown) return 0;
    if (im->Class == IDCMP_RAWKEY) {
      if ((im->Code == 0x7A || im->Code == 0x7B) && CS_INSIDE(obj, im)) { d->top += im->Code == 0x7A ? -3 : 3; clamp(d, obj); MUI_Redraw(obj, MADF_DRAWUPDATE); return MUI_EventHandlerRC_Eat; }
      return 0;
    }
    if (im->Class == IDCMP_MOUSEMOVE) {
      r = CS_INSIDE(obj, im) ? row_at(d, obj, im->MouseY) : -1;
      if (r != d->hot) { d->hot = r; MUI_Redraw(obj, MADF_DRAWUPDATE); }
      return 0;
    }
    if (im->Class == IDCMP_MOUSEBUTTONS && im->Code == SELECTDOWN && CS_INSIDE(obj, im)) {
      const FpRow *row;
      r = row_at(d, obj, im->MouseY);
      if (r < 0) return MUI_EventHandlerRC_Eat;
      row = &d->v->row[r];
      if (row->kind == FP_FAVHEAD || row->kind == FP_ACCOUNT || (row->kids && im->MouseX < _mleft(obj) + 4 + row->depth * 10 + 9)) {
        fp_toggle(d->v, ui.store, r);
        clamp(d, obj);
        MUI_Redraw(obj, MADF_DRAWUPDATE);
        return MUI_EventHandlerRC_Eat;
      }
      if (row->id != d->sel) SetAttrs(obj, MUIA_FPane_Folder, row->id, TAG_DONE);
      return MUI_EventHandlerRC_Eat;
    }
    return 0;
  }
  }
  return DoSuperMethodA(cl, obj, msg);
}
struct MUI_CustomClass *fpane_class(void)
{
  if (!pcls) pcls = MUI_CreateCustomClass(NULL, (STRPTR)MUIC_Area, NULL, sizeof(PData), (APTR)pdispatch);
  return pcls;
}
void fpane_class_free(void) { if (pcls) { MUI_DeleteCustomClass(pcls); pcls = NULL; } }
