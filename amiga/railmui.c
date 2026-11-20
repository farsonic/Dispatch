/*
 * railmui.c - the rail down the window's left edge: Mail, Calendar, People and Tasks, as Outlook's
 * module bar. Each is its icon (and, on a screen wide enough, its name in the small font under it),
 * the one shown lit with an accent edge; Mail carries the Inboxes' unread count. A click shows that
 * module (MUIA_Rail_Active); the bubble names it with its shortcut (Amiga-1 to 4).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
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
#include "cs_lang.h"

typedef struct { CS_CLASS_HEAD; int active, hot, wide, upcell; ULONG unread; } RData;   /* upcell: the cell MADF_DRAWUPDATE draws (-1: all) */
static struct MUI_CustomClass *rcls;
static const int icons[4] = { IC_MAIL, IC_CALENDAR, IC_PEOPLE, IC_TASKS };
static const char *const names[4] = { "Mail", "Calendar", "People", "Tasks" };
static const ULONG cmds[4] = { ID_GO_MAIL, ID_GO_CAL, ID_GO_PEOPLE, ID_GO_TASKS };

static LONG cellh(RData *d) { return d->wide ? 26 + cs_small()->tf_YSize + 4 : 32; }
/* cell i (Mail, Calendar, People, Tasks) with its own background, so a hover change draws only the
   two cells it concerns (MADF_DRAWUPDATE with upcell): clearing the whole rail at each mouse move
   made it flash */
static void draw_cell(RData *d, Object *obj, int i)
{
  struct RastPort *rp = _rp(obj);
  LONG x0 = _mleft(obj), x1 = _mright(obj), h = cellh(d), y = _mtop(obj) + 4 + i * h, cx = (x0 + x1) / 2;
  cs_fill(rp, x0, y, x1 - 1, y + h - 1, cs_pen(CS_T_TABSTRIP));
  {
    if (i == d->active) { cs_fill(rp, x0, y, x1 - 1, y + h - 3, cs_pen(CS_T_CHECKED)); cs_fill(rp, x0, y + 2, x0 + 2, y + h - 5, cs_pen(CS_T_ACCENT)); }
    else if (i == d->hot) cs_fill(rp, x0, y, x1 - 1, y + h - 3, cs_pen(CS_T_HOVER));
    cs_icon(rp, icons[i], cx - 10, y + 4, 20, 0);
    if (d->wide) {
      const char *n = tr(names[i]);
      LONG w = cs_textlen(rp, cs_small(), n);
      cs_text_fit(rp, cs_small(), cx - (w < x1 - x0 - 4 ? w : x1 - x0 - 4) / 2, y + 26, names[i], x1 - x0 - 4, cs_pen(i == d->active ? CS_T_ACCENT : CS_T_TEXT));
    }
    if (i == 0 && d->unread) {
      char b[12];
      LONG w;
      snprintf(b, sizeof b, d->unread > 999 ? "999+" : "%lu", (unsigned long)d->unread);
      w = dp_textlen(rp, cs_small(), b) + 4;
      cs_fill(rp, cx + 12 - w / 2, y + 1, cx + 12 - w / 2 + w - 1, y + cs_small()->tf_YSize + 2, cs_pen(CS_T_ACCENT));
      dp_text(rp, cs_small(), cx + 12 - w / 2 + 2, y + 2, b, -1, w, cs_pen(CS_T_ONACCENT));
    }
  }
}
static void draw_all(RData *d, Object *obj)
{
  struct RastPort *rp = _rp(obj);
  LONG x0 = _mleft(obj), x1 = _mright(obj);
  int i;
  cs_fill(rp, x0, _mtop(obj), x1, _mbottom(obj), cs_pen(CS_T_TABSTRIP));
  cs_fill(rp, x1, _mtop(obj), x1, _mbottom(obj), cs_pen(CS_T_BORDER));
  for (i = 0; i < 4; i++) draw_cell(d, obj, i);
}
static int cell_at(RData *d, Object *obj, LONG my) { LONG i = (my - _mtop(obj) - 4) / cellh(d); return my < _mtop(obj) + 4 || i > 3 ? -1 : (int)i; }

CS_DISPATCHER(rdispatch)
{
  RData *d;
  switch (msg->MethodID) {
  case OM_NEW:
    if (!(obj = (Object *)cs_new_nofill(cl, obj, msg))) return 0;
    d = INST_DATA(cl, obj);
    memset(d, 0, sizeof *d);
    d->hot = d->upcell = -1;
    CS_EHN(d, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE);
    return (ULONG)obj;
  case OM_SET: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList, *t;
    d = INST_DATA(cl, obj);
    if ((t = FindTagItem(MUIA_Rail_Active, tags))) { d->active = (int)t->ti_Data; if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT); }
    if ((t = FindTagItem(MUIA_Rail_Unread, tags)) && t->ti_Data != d->unread) { d->unread = t->ti_Data; if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT); }
    break;
  }
  case OM_GET:
    if (((struct opGet *)msg)->opg_AttrID == MUIA_Rail_Active) { *((struct opGet *)msg)->opg_Storage = (ULONG)((RData *)INST_DATA(cl, obj))->active; return TRUE; }
    break;
  case MUIM_AskMinMax: {
    LONG w;
    d = INST_DATA(cl, obj);
    /* the names under the icons where the screen has room for them */
    d->wide = _screen(obj) && _screen(obj)->Width >= 800;
    w = d->wide ? 56 : 32;
    DoSuperMethodA(cl, obj, msg);
    CS_MINMAX(msg, w, w, w, 4 * cellh(d) + 8, 4 * cellh(d) + 8, MUI_MAXMAX);
    return 0;
  }
  CS_CLASS_COMMON(RData);
  case MUIM_Draw:
    DoSuperMethodA(cl, obj, msg);
    d = INST_DATA(cl, obj);
    if ((((struct MUIP_Draw *)msg)->flags & MADF_DRAWUPDATE) && d->upcell >= 0) draw_cell(d, obj, d->upcell);
    else if (((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE)) draw_all(d, obj);
    return 0;
  case MUIM_CreateShortHelp: {
    struct MUIP_CreateShortHelp *m = (struct MUIP_CreateShortHelp *)msg;
    const CsCommand *c;
    char b[64];
    int i;
    d = INST_DATA(cl, obj);
    i = cell_at(d, obj, m->my);
    if (i < 0 || !(c = cs_cmd_find(cmds[i]))) return 0;
    snprintf(b, sizeof b, "%s (Amiga-%s)", tr(names[i]), c->key);
    return (ULONG)cs_bubble(b, tr(c->help));
  }
  case MUIM_DeleteShortHelp: return 0;
  case MUIM_HandleEvent: {
    struct IntuiMessage *im = ((struct MUIP_HandleEvent *)msg)->imsg;
    int i;
    d = INST_DATA(cl, obj);
    if (!im || !d->shown) return 0;
    i = CS_INSIDE(obj, im) ? cell_at(d, obj, im->MouseY) : -1;
    if (im->Class == IDCMP_MOUSEMOVE) {
      if (i != d->hot) {
        int old = d->hot;
        d->hot = i;
        if (old >= 0) { d->upcell = old; MUI_Redraw(obj, MADF_DRAWUPDATE); }
        if (i >= 0) { d->upcell = i; MUI_Redraw(obj, MADF_DRAWUPDATE); }
        d->upcell = -1;
      }
      return 0;
    }
    if (im->Class == IDCMP_MOUSEBUTTONS && im->Code == SELECTDOWN && i >= 0) {
      SetAttrs(obj, MUIA_Rail_Active, i, TAG_DONE);
      return MUI_EventHandlerRC_Eat;
    }
    return 0;
  }
  }
  return DoSuperMethodA(cl, obj, msg);
}
struct MUI_CustomClass *rail_class(void)
{
  if (!rcls) rcls = MUI_CreateCustomClass(NULL, (STRPTR)MUIC_Area, NULL, sizeof(RData), (APTR)rdispatch);
  return rcls;
}
void rail_class_free(void) { if (rcls) { MUI_DeleteCustomClass(rcls); rcls = NULL; } }
