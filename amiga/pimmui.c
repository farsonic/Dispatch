/*
 * pimmui.c - the Calendar, People and Tasks modules' main view, one class with a mode each, fed by
 * pim.h's calls (the pim branch's core; pim_stub.c until it is merged, which has nothing to show):
 *   - Calendar: the month as a grid of weeks (from the Locale's first day of the week), today lit,
 *     each day's events by start time; Day, Work Week and Week as columns of days with their events.
 *   - People: the contacts by name with their address, phone and company.
 *   - Tasks: the tasks with a box to tick, due date, importance; the filter from Home > Filter Tasks.
 * Where there is nothing, it says what the module will hold and how to add to it.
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
#include "pim.h"
#include "cs_theme.h"
#include "cs_classes.h"
#include "cs_common.h"
#include "cs_lang.h"
#include "../core/datetime.h"
#include "../core/calendar.h"

typedef struct { CS_CLASS_HEAD; int mode, view; long day; DnStore *s; } VData;
static struct MUI_CustomClass *vcls;
static const char *const wdn[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
const char *const dp_month_names[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September",
                                         "October", "November", "December" };
#define MAXEV 200
static PimEvent ev[MAXEV];

static LONG fh(void) { return cs_font()->tf_YSize; }
static void title(struct RastPort *rp, Object *obj, const char *s)
{
  cs_fill(rp, _mleft(obj), _mtop(obj), _mright(obj), _mtop(obj) + fh() + 9, cs_pen(CS_T_PANEL));
  dp_text(rp, cs_bold(), _mleft(obj) + 8, _mtop(obj) + 4, s, -1, _mwidth(obj) - 16, cs_pen(CS_T_TEXT));
  cs_fill(rp, _mleft(obj), _mtop(obj) + fh() + 9, _mright(obj), _mtop(obj) + fh() + 9, cs_pen(CS_T_BORDER));
}
static void empty(struct RastPort *rp, Object *obj, LONG y, const char *a, const char *b)
{
  LONG w = cs_textlen(rp, cs_bold(), a), cx = _mleft(obj) + _mwidth(obj) / 2;
  cs_text_fit(rp, cs_bold(), cx - (w < _mwidth(obj) - 8 ? w : _mwidth(obj) - 8) / 2, y, a, _mwidth(obj) - 8, cs_pen(CS_T_DIM));
  w = cs_textlen(rp, cs_font(), b);
  cs_text_fit(rp, cs_font(), cx - (w < _mwidth(obj) - 8 ? w : _mwidth(obj) - 8) / 2, y + fh() + 6, b, _mwidth(obj) - 8, cs_pen(CS_T_DIM));
}
static long today(void) { extern DnTime dp_now(void); extern int dp_tzoff(void); return dn_local_day(dp_now(), dp_tzoff()); }
static void calendar(VData *d, Object *obj, struct RastPort *rp)
{
  extern int dp_tzoff(void), dp_week_start(void);
  int y, m, dd, ws = dp_week_start(), tz = dp_tzoff(), n, i, c, r, cols, rows;
  long first, start, t0 = today();
  char b[96];
  LONG top = _mtop(obj) + fh() + 10, cw, ch;
  long days[42];
  int nd;
  dn_civil_from_days(d->day, &y, &m, &dd);
  /* the days the view shows, from the core (calendar.c dn_view_days: Locale's first day, Monday to Friday at work) */
  nd = dn_view_days(d->view, d->day, ws, 0x3E, days);
  if (nd <= 0) { days[0] = d->day; nd = 1; }
  start = days[0];
  if (d->view == 3) {
    snprintf(b, sizeof b, "%s %d", tr(dp_month_names[m - 1]), y);
    cols = 7; rows = (nd + 6) / 7;
  } else {
    int y2, m2, d2, y3, m3, d3;
    dn_civil_from_days(days[0], &y2, &m2, &d2);
    dn_civil_from_days(days[nd - 1], &y3, &m3, &d3);
    if (nd == 1) snprintf(b, sizeof b, "%s %d %s %d", tr(wdn[(days[0] + 4) % 7]), d2, tr(dp_month_names[m2 - 1]), y2);
    else snprintf(b, sizeof b, "%d %s - %d %s %d", d2, tr(dp_month_names[m2 - 1]), d3, tr(dp_month_names[m3 - 1]), y3);
    cols = nd; rows = 1;
  }
  first = start;
  title(rp, obj, b);
  cs_fill(rp, _mleft(obj), top, _mright(obj), _mbottom(obj), cs_pen(CS_T_WHITE));
  n = pim_events(d->s, (DnTime)(days[0] * 86400L - tz * 60L), (DnTime)((days[nd - 1] + 1) * 86400L - tz * 60L), ev, MAXEV);
  cw = _mwidth(obj) / cols;
  /* the weekdays' names along the top */
  for (c = 0; c < cols; c++) cs_text_fit(rp, cs_small(), _mleft(obj) + c * cw + 4, top + 2, wdn[(days[c] + 4) % 7], cw - 6, cs_pen(CS_T_DIM));
  top += cs_small()->tf_YSize + 4;
  ch = (_mbottom(obj) - top) / rows;
  for (r = 0; r < rows; r++)
    for (c = 0; c < cols; c++) {
      long day = r * cols + c < nd ? days[r * cols + c] : start + r * 7 + c;
      LONG x0 = _mleft(obj) + c * cw, y0 = top + r * ch, ly;
      int yy, mm, dday;
      dn_civil_from_days(day, &yy, &mm, &dday);
      if (day == t0) cs_fill(rp, x0 + 1, y0 + 1, x0 + cw - 2, y0 + fh() + 3, cs_pen(CS_T_CHECKED));
      cs_rect(rp, x0, y0, x0 + cw - 1, y0 + ch - 1, cs_pen(CS_T_BORDER));
      snprintf(b, sizeof b, "%d", dday);
      dp_text(rp, day == t0 ? cs_bold() : cs_font(), x0 + 4, y0 + 2, b, -1, cw - 6, cs_pen(rows > 1 && mm != m ? CS_T_DISABLED : day == t0 ? CS_T_ACCENT : CS_T_TEXT));
      ly = y0 + fh() + 5;
      for (i = 0; i < n && ly + fh() < y0 + ch; i++) {
        long es = dn_local_day(ev[i].start, tz), ee = dn_local_day(ev[i].end ? ev[i].end - 1 : ev[i].start, tz);
        char t[80], a[80];
        DnTm tm;
        if (day < es || day > ee) continue;
        dn_time_split(ev[i].start, tz, &tm);
        if (ev[i].allday) snprintf(t, sizeof t, "%s", dp_l1(ev[i].title, a, sizeof a));
        else snprintf(t, sizeof t, "%02d:%02d %s", tm.hour, tm.min, dp_l1(ev[i].title, a, sizeof a));
        cs_fill(rp, x0 + 2, ly, x0 + 4, ly + fh(), ev[i].rgb ? dp_cat_pen(ev[i].rgb) : cs_pen(CS_T_ACCENT));
        dp_text(rp, cs_font(), x0 + 7, ly, t, -1, cw - 10, cs_pen(CS_T_TEXT));
        ly += fh() + 2;
      }
    }
  if (!n && pim_calendars(d->s, NULL, NULL, 0) == 0)
    empty(rp, obj, _mtop(obj) + _mheight(obj) / 2 - fh(), "No calendar yet", "Calendars come with iCalendar support; File > Import will bring in .ics files.");
}
static void people(VData *d, Object *obj, struct RastPort *rp)
{
  static PimContact pc[200];
  int n = pim_contacts(d->s, NULL, pc, 200), i;
  LONG y = _mtop(obj) + fh() + 14, lh = 2 * fh() + 10;
  char a[120], b[120];
  title(rp, obj, tr("Contacts"));
  cs_fill(rp, _mleft(obj), _mtop(obj) + fh() + 10, _mright(obj), _mbottom(obj), cs_pen(CS_T_WHITE));
  for (i = 0; i < n && y + lh < _mbottom(obj); i++, y += lh) {
    cs_fill(rp, _mleft(obj) + 8, y + 2, _mleft(obj) + 8 + 2 * fh(), y + 2 + 2 * fh(), cs_pen(CS_T_CHECKED));
    snprintf(b, sizeof b, "%c", pc[i].name && pc[i].name[0] ? pc[i].name[0] : '?');
    dp_text(rp, cs_bold(), _mleft(obj) + 8 + fh() - 3, y + fh() / 2 + 2, b, 1, fh(), cs_pen(CS_T_ACCENT));
    dp_text(rp, cs_bold(), _mleft(obj) + 16 + 2 * fh(), y + 2, dp_l1(pc[i].name, a, sizeof a), -1, _mwidth(obj) - 2 * fh() - 24, cs_pen(CS_T_TEXT));
    snprintf(b, sizeof b, "%s  %s", pc[i].email ? pc[i].email : "", pc[i].phone ? pc[i].phone : "");
    dp_text(rp, cs_font(), _mleft(obj) + 16 + 2 * fh(), y + fh() + 4, dp_l1(b, a, sizeof a), -1, _mwidth(obj) - 2 * fh() - 24, cs_pen(CS_T_DIM));
    cs_fill(rp, _mleft(obj) + 4, y + lh - 2, _mright(obj) - 4, y + lh - 2, cs_pen(CS_T_BORDER));
  }
  if (!n) empty(rp, obj, _mtop(obj) + _mheight(obj) / 2 - fh(), "No contacts yet", "Contacts come with vCard support; senders can be added from a message.");
}
static void tasks(VData *d, Object *obj, struct RastPort *rp)
{
  extern int dp_tzoff(void);
  static PimTask pt[200];
  int n = pim_tasks(d->s, d->view, pt, 200), i;
  LONG y = _mtop(obj) + fh() + 14, lh = fh() + 10;
  char a[120], b[40];
  static const char *const filt[] = { "Active", "All Tasks", "Completed", "Due Today", "Overdue" };
  snprintf(a, sizeof a, "%s: %s", tr("Tasks"), tr(filt[d->view >= 0 && d->view < 5 ? d->view : 0]));
  title(rp, obj, a);
  cs_fill(rp, _mleft(obj), _mtop(obj) + fh() + 10, _mright(obj), _mbottom(obj), cs_pen(CS_T_WHITE));
  for (i = 0; i < n && y + lh < _mbottom(obj); i++, y += lh) {
    LONG bx = _mleft(obj) + 8, by = y + (lh - 11) / 2;
    cs_fill(rp, bx, by, bx + 10, by + 10, cs_pen(pt[i].done ? CS_T_ACCENT : CS_T_WHITE));
    cs_rect(rp, bx, by, bx + 10, by + 10, cs_pen(CS_T_INPUTBORDER));
    if (pt[i].done) cs_icon_pen(rp, CS_IC_TICK, bx, by, 11, cs_pen(CS_T_ONACCENT));
    if (pt[i].importance == DN_IMP_HIGH) cs_icon(rp, IC_HIGH, bx + 14, by, 12, 0);
    b[0] = 0;
    if (pt[i].due) { DnTm tm; dn_time_split(pt[i].due, dp_tzoff(), &tm); snprintf(b, sizeof b, "%02d/%02d/%04d", tm.day, tm.month, tm.year); }
    dp_text(rp, cs_font(), _mright(obj) - 8 - dp_textlen(rp, cs_font(), b), y + 5, b, -1, 100, cs_pen(CS_T_DIM));
    dp_text(rp, pt[i].done ? cs_font() : cs_bold(), bx + 28, y + 5, dp_l1(pt[i].title, a, sizeof a), -1, _mwidth(obj) - 140, cs_pen(pt[i].done ? CS_T_DIM : CS_T_TEXT));
    cs_fill(rp, _mleft(obj) + 4, y + lh - 1, _mright(obj) - 4, y + lh - 1, cs_pen(CS_T_BORDER));
  }
  if (!n) empty(rp, obj, _mtop(obj) + _mheight(obj) / 2 - fh(), "No tasks yet", "A flagged message is a task to follow up: Home > Follow Up.");
}

CS_DISPATCHER(vdispatch)
{
  VData *d;
  switch (msg->MethodID) {
  case OM_NEW: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList;
    if (!(obj = (Object *)DoSuperMethodA(cl, obj, msg))) return 0;
    d = INST_DATA(cl, obj);
    memset(d, 0, sizeof *d);
    d->mode = (int)GetTagData(MUIA_Pim_Mode, 1, tags);
    d->s = (DnStore *)GetTagData(MUIA_Pim_Store, 0, tags);
    d->view = d->mode == 1 ? 3 : 0;
    d->day = -1;
    return (ULONG)obj;
  }
  case OM_SET: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList, *t;
    d = INST_DATA(cl, obj);
    if ((t = FindTagItem(MUIA_Pim_View, tags))) d->view = (int)t->ti_Data;
    if ((t = FindTagItem(MUIA_Pim_Day, tags))) d->day = (long)t->ti_Data;
    if (d->shown && (FindTagItem(MUIA_Pim_View, tags) || FindTagItem(MUIA_Pim_Day, tags))) MUI_Redraw(obj, MADF_DRAWOBJECT);
    break;
  }
  case OM_GET: {
    struct opGet *g = (struct opGet *)msg;
    d = INST_DATA(cl, obj);
    if (g->opg_AttrID == MUIA_Pim_View) { *g->opg_Storage = (ULONG)d->view; return TRUE; }
    if (g->opg_AttrID == MUIA_Pim_Day) { *g->opg_Storage = (ULONG)(d->day < 0 ? today() : d->day); return TRUE; }
    break;
  }
  case MUIM_AskMinMax:
    CS_LOG("minmax: %s", "pim");
    DoSuperMethodA(cl, obj, msg);
    CS_MINMAX(msg, 200, 400, MUI_MAXMAX, 120, 300, MUI_MAXMAX);
    return 0;
  CS_CLASS_COMMON(VData);
  case MUIM_Draw:
    CS_LOG("draw: %s", "pim");
    DoSuperMethodA(cl, obj, msg);
    d = INST_DATA(cl, obj);
    if (!(((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE))) return 0;
    if (d->day < 0) d->day = today();
    if (d->mode == 1) calendar(d, obj, _rp(obj));
    else if (d->mode == 2) people(d, obj, _rp(obj));
    else tasks(d, obj, _rp(obj));
    return 0;
  case MUIM_Pim_Refresh:
    d = INST_DATA(cl, obj);
    if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT);
    return 0;
  }
  return DoSuperMethodA(cl, obj, msg);
}
struct MUI_CustomClass *pim_class(void)
{
  if (!vcls) vcls = MUI_CreateCustomClass(NULL, (STRPTR)MUIC_Area, NULL, sizeof(VData), (APTR)vdispatch);
  return vcls;
}
void pim_class_free(void) { if (vcls) { MUI_DeleteCustomClass(vcls); vcls = NULL; } }
