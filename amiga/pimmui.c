/*
 * pimmui.c - the Calendar, People and Tasks modules' main view, one class with a mode each, fed by
 * pim.h's calls (pim_core.c on the calendar, contacts and tasks core):
 *   - Calendar: Day, Work Week and Week as columns of days with the hours down the side, the
 *     all-day band at the top, events side by side where they overlap (the core's layout, placed by
 *     calview.c); Month as a grid of weeks (from the Locale's first day of the week) with bars and
 *     "n more". Today lit, the time now as a line, work hours lighter. Several visible calendars are
 *     drawn over one another (Overlay) or side by side, each with its name. A click selects an event
 *     (or a day and time), a double click opens it (or makes one there), the right button has the
 *     appointment's or the day's menu; the wheel and the cursor keys move through the hours/days.
 *   - People: the contacts, favourites first, with the selected one's card at the right; Search
 *     People filters them.
 *   - Tasks: the tasks in Outlook's groups (Overdue, Today ...) with a box to tick, due date,
 *     importance; the filter from Home > Filter Tasks.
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
#include "calview.h"
#include "cs_theme.h"
#include "cs_classes.h"
#include "cs_common.h"
#include "cs_lang.h"
#include "cs_ctx.h"
#include "cs_util.h"
#include "../core/datetime.h"
#include "../core/calendar.h"
#include "../core/tasks.h"

typedef struct {
  CS_CLASS_HEAD;
  int mode, view, overlay, first_hour;
  long day;
  DnStore *s;
  CsBuffer buf;
  u32 sel; DnTime selstart; u32 selcal; int selminute;
  long top;                       /* people, tasks: the first row shown */
  char filter[80];
  ULONG lastsec, lastmic; u32 lastsel; long lastday; int lastmin;
} VData;
static struct MUI_CustomClass *vcls;
static const char *const wdn[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const wds[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
const char *const dp_month_names[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September",
                                         "October", "November", "December" };
#define MAXEV 200
#define NPANEL 3
static PimEvent ev[NPANEL][MAXEV];
static int nev[NPANEL], npanel;
static CvGeom geo[NPANEL];
static u32 panelcal[NPANEL];
static CvRect panelr[NPANEL];
#define MAXROW 400
static PimContact pc[MAXROW];
static PimTask pt[MAXROW];
static int nrow;
/* the rows of People and Tasks: an item (its index) or a heading (-1 - group) */
static int rowitem[MAXROW + 16], nrows;

extern DnTime dp_now(void);
extern int dp_tzoff(void), dp_week_start(void);
static LONG fh(void) { return cs_font()->tf_YSize; }
static long today(void) { return dn_local_day(dp_now(), dp_tzoff()); }
static DnTime day_start(long d) { return (DnTime)(d * 86400L - dp_tzoff() * 60L); }
static void report(Object *obj, ULONG id) { if (_app(obj)) DoMethod(_app(obj), MUIM_Application_ReturnID, id); }

static LONG title(struct RastPort *rp, Object *obj, const char *s, const char *right)
{
  LONG y1 = _mtop(obj) + fh() + 9;
  cs_fill(rp, _mleft(obj), _mtop(obj), _mright(obj), y1, cs_pen(CS_T_PANEL));
  if (right && *right) {
    LONG w = dp_textlen(rp, cs_font(), right);
    dp_text(rp, cs_font(), _mright(obj) - 8 - w, _mtop(obj) + 4, right, -1, w + 1, cs_pen(CS_T_DIM));
  }
  dp_text(rp, cs_bold(), _mleft(obj) + 8, _mtop(obj) + 4, s, -1, _mwidth(obj) - 16, cs_pen(CS_T_TEXT));
  cs_fill(rp, _mleft(obj), y1, _mright(obj), y1, cs_pen(CS_T_BORDER));
  return y1 + 1;
}
static void empty(struct RastPort *rp, Object *obj, LONG x0, LONG x1, LONG y, const char *a, const char *b)
{
  LONG w = cs_textlen(rp, cs_bold(), tr(a)), cx = (x0 + x1) / 2, mw = x1 - x0 - 8;
  cs_text_fit(rp, cs_bold(), cx - (w < mw ? w : mw) / 2, y, tr(a), mw, cs_pen(CS_T_DIM));
  w = cs_textlen(rp, cs_font(), tr(b));
  cs_text_fit(rp, cs_font(), cx - (w < mw ? w : mw) / 2, y + fh() + 6, tr(b), mw, cs_pen(CS_T_DIM));
}
static void hm(DnTime t, char *b, int cap) { DnTm tm; dn_time_split(t, dp_tzoff(), &tm); snprintf(b, (size_t)cap, "%02d:%02d", tm.hour, tm.min); }

/* ---------------------------------------------------------------- the calendar */
static void range_title(VData *d, const long *days, int nd, char *b, int cap)
{
  int y, m, dd, y2, m2, d2;
  dn_civil_from_days(d->view == DN_VIEW_MONTH ? d->day : days[0], &y, &m, &dd);
  if (d->view == DN_VIEW_MONTH) { snprintf(b, (size_t)cap, "%s %d", tr(dp_month_names[m - 1]), y); return; }
  dn_civil_from_days(days[nd - 1], &y2, &m2, &d2);
  if (nd == 1) snprintf(b, (size_t)cap, "%s %d %s %d", tr(wdn[dn_wday(days[0])]), dd, tr(dp_month_names[m - 1]), y);
  else if (m == m2) snprintf(b, (size_t)cap, "%d - %d %s %d", dd, d2, tr(dp_month_names[m - 1]), y2);
  else snprintf(b, (size_t)cap, "%d %s - %d %s %d", dd, tr(dp_month_names[m - 1]), d2, tr(dp_month_names[m2 - 1]), y2);
}
static LONG ev_pen(const PimEvent *e) { return e->rgb ? dp_cat_pen(e->rgb) : cs_pen(CS_T_ACCENT); }
/* one event's box: its calendar's colour down the left, the time and title, marks */
static void draw_box(VData *d, struct RastPort *rp, const PimEvent *e, const CvBox *b, int bar)
{
  int sel = e->id == d->sel && (!e->recurring || e->start == d->selstart);
  LONG bg = sel ? cs_pen(CS_T_ACCENT) : e->busy == PIM_BUSY_FREE || e->cancelled ? cs_pen(CS_T_WHITE) : cs_pen(CS_T_CHECKED);
  LONG fg = sel ? cs_pen(CS_T_ONACCENT) : e->cancelled ? cs_pen(CS_T_DIM) : cs_pen(CS_T_TEXT);
  LONG x = b->r.x0 + 4, w = b->r.x1 - b->r.x0 - 5, y = b->r.y0 + 1;
  char t[200], a[160], tm[8];
  cs_fill(rp, b->r.x0, b->r.y0, b->r.x1, b->r.y1, bg);
  cs_rect(rp, b->r.x0, b->r.y0, b->r.x1, b->r.y1, ev_pen(e));
  cs_fill(rp, b->r.x0, b->r.y0, b->r.x0 + 2, b->r.y1, ev_pen(e));
  if (e->busy == PIM_BUSY_TENTATIVE || (e->meeting && !e->organizer && e->response == DN_PS_NEEDS_ACTION)) {
    LONG yy;
    for (yy = b->r.y0 + 1; yy < b->r.y1; yy += 2) cs_fill(rp, b->r.x0 + 1, yy, b->r.x0 + 1, yy, bg);
  }
  if (e->recurring && w > 30) { cs_icon_pen(rp, IC_SNOOZE, b->r.x1 - 10, b->r.y0 + 1, 9, fg); w -= 11; }
  if (e->isprivate && w > 30) { cs_icon_pen(rp, IC_PIN, b->r.x1 - (e->recurring ? 21 : 10), b->r.y0 + 1, 9, fg); w -= 11; }
  dp_l1(e->title, a, sizeof a);
  if (e->allday || (bar && (b->cont_before || e->end - e->start >= 86400))) snprintf(t, sizeof t, "%s%s%s", e->cancelled ? tr("Canceled: ") : "", b->cont_before ? "< " : "", a);
  else { hm(e->start, tm, sizeof tm); snprintf(t, sizeof t, "%s %s%s", tm, e->cancelled ? tr("Canceled: ") : "", a); }
  dp_text(rp, cs_font(), x, y, t, -1, w, fg);
  if (!bar && b->r.y1 - b->r.y0 >= 2 * fh() + 2 && e->location[0]) {
    dp_l1(e->location, a, sizeof a);
    dp_text(rp, cs_small(), x, y + fh() + 1, a, -1, w, sel ? fg : cs_pen(CS_T_DIM));
  }
}
static void draw_days(VData *d, Object *obj, struct RastPort *rp, int p, const char *name)
{
  CvGeom *g = &geo[p];
  long t0 = today();
  int c, h, i;
  char b[64];
  LONG x0 = g->area.x0, x1 = g->area.x1;
  cs_fill(rp, x0, g->area.y0, x1, g->area.y1, cs_pen(CS_T_WHITE));
  /* the days' names */
  for (c = 0; c < g->ndays; c++) {
    int y, m, dd;
    LONG cx0 = g->cell[c].x0, cw = g->cell[c].x1 - g->cell[c].x0;
    dn_civil_from_days(g->days[c], &y, &m, &dd);
    if (g->days[c] == t0) cs_fill(rp, cx0, g->area.y0, g->cell[c].x1, g->area.y0 + g->head - 2, cs_pen(CS_T_CHECKED));
    if (cw > 70) snprintf(b, sizeof b, "%s %d", tr(wdn[dn_wday(g->days[c])]), dd); else snprintf(b, sizeof b, "%s %d", tr(wds[dn_wday(g->days[c])]), dd);
    dp_text(rp, g->days[c] == t0 ? cs_bold() : cs_font(), cx0 + 3, g->area.y0 + 2, b, -1, cw - 4, cs_pen(g->days[c] == t0 ? CS_T_ACCENT : CS_T_TEXT));
  }
  if (name) dp_text(rp, cs_small(), x0 + 2, g->area.y0 + 2, name, -1, g->timew - 3, cs_pen(CS_T_DIM));
  /* the band */
  cs_fill(rp, x0, g->band.y0, x1, g->band.y1, cs_pen(CS_T_PANEL));
  cs_fill(rp, x0, g->band.y1 + 1, x1, g->band.y1 + 1, cs_pen(CS_T_BORDER));
  /* the hours: work hours white, the rest shaded; lines, labels */
  for (h = 0; h < g->hours_shown; h++) {
    int hour = g->first_hour + h;
    LONG y = g->hours.y0 + h * g->hourh;
    if (y > g->area.y1) break;
    for (c = 0; c < g->ndays; c++) {
      int wd = dn_wday(g->days[c]);
      if (hour < 8 || hour >= 17 || wd == 0 || wd == 6) cs_fill(rp, g->cell[c].x0, y, g->cell[c].x1, y + g->hourh - 1 < g->area.y1 ? y + g->hourh - 1 : g->area.y1, cs_pen(CS_T_CANVAS));
    }
    cs_fill(rp, x0 + g->timew - 4, y, x1, y, cs_pen(CS_T_BORDER));
    if (y + g->hourh / 2 <= g->area.y1) { LONG xx; for (xx = x0 + g->timew; xx < x1; xx += 3) cs_fill(rp, xx, y + g->hourh / 2, xx, y + g->hourh / 2, cs_pen(CS_T_BORDER2)); }
    snprintf(b, sizeof b, "%02d:00", hour);
    dp_text(rp, cs_small(), x0 + 2, y + 1, b, -1, g->timew - 4, cs_pen(CS_T_DIM));
  }
  for (c = 0; c <= g->ndays; c++) {
    LONG x = c < g->ndays ? g->cell[c].x0 : g->cell[g->ndays - 1].x1;
    cs_fill(rp, x, g->area.y0, x, g->area.y1, cs_pen(CS_T_BORDER));
  }
  /* the selected time */
  if (!d->sel && d->selminute >= 0)
    for (c = 0; c < g->ndays; c++) if (g->days[c] == d->day && d->selminute / 60 >= g->first_hour && d->selminute / 60 < g->first_hour + g->hours_shown) {
      LONG y = g->hours.y0 + (d->selminute - g->first_hour * 60) * g->hourh / 60;
      cs_fill(rp, g->cell[c].x0 + 1, y + 1, g->cell[c].x1 - 1, y + g->hourh / 2 - 1, cs_pen(CS_T_SELECTION));
    }
  for (i = 0; i < g->nbox; i++) draw_box(d, rp, &ev[p][g->box[i].ev], &g->box[i], g->box[i].band);
  /* now */
  for (c = 0; c < g->ndays; c++) if (g->days[c] == t0) {
    DnTm tm;
    int m;
    dn_time_split(dp_now(), dp_tzoff(), &tm);
    m = tm.hour * 60 + tm.min;
    if (m >= g->first_hour * 60 && m < (g->first_hour + g->hours_shown) * 60) {
      LONG y = g->hours.y0 + (m - g->first_hour * 60) * g->hourh / 60;
      cs_fill(rp, g->cell[c].x0, y, g->cell[c].x1, y, cs_pen(CS_T_RED));
      cs_fill(rp, g->cell[c].x0, y - 2, g->cell[c].x0 + 1, y + 2, cs_pen(CS_T_RED));
    }
  }
}
static void draw_month(VData *d, Object *obj, struct RastPort *rp, int p, int month, const char *name)
{
  CvGeom *g = &geo[p];
  long t0 = today();
  int c, i;
  char b[48];
  cs_fill(rp, g->area.x0, g->area.y0, g->area.x1, g->area.y1, cs_pen(CS_T_WHITE));
  for (c = 0; c < 7; c++) {
    LONG cw = g->cell[c].x1 - g->cell[c].x0;
    dp_text(rp, cs_small(), g->cell[c].x0 + 3, g->area.y0 + 2, tr(cw > 70 ? wdn[dn_wday(g->days[c])] : wds[dn_wday(g->days[c])]), -1, cw - 4, cs_pen(CS_T_DIM));
  }
  if (name) { LONG w = dp_textlen(rp, cs_small(), name); dp_text(rp, cs_small(), g->area.x1 - 3 - w, g->area.y0 + 2, name, -1, w + 1, cs_pen(CS_T_ACCENT)); }
  for (c = 0; c < g->ndays; c++) {
    CvRect r = g->cell[c];
    int y, m, dd;
    dn_civil_from_days(g->days[c], &y, &m, &dd);
    if (m != month) cs_fill(rp, r.x0, r.y0, r.x1, r.y1, cs_pen(CS_T_CANVAS));
    if (g->days[c] == d->day && !d->sel) cs_fill(rp, r.x0 + 1, r.y0 + 1, r.x1 - 1, r.y1 - 1, cs_pen(CS_T_SELECTION));
    if (g->days[c] == t0) cs_fill(rp, r.x0 + 1, r.y0 + 1, r.x1 - 1, r.y0 + fh() + 2, cs_pen(CS_T_CHECKED));
    cs_rect(rp, r.x0, r.y0, r.x1, r.y1, cs_pen(CS_T_BORDER));
    if (dd == 1) snprintf(b, sizeof b, "%d %s", dd, tr(dp_month_names[m - 1])); else snprintf(b, sizeof b, "%d", dd);
    dp_text(rp, g->days[c] == t0 ? cs_bold() : cs_font(), r.x0 + 3, r.y0 + 2, b, -1, r.x1 - r.x0 - 4, cs_pen(m != month ? CS_T_DISABLED : g->days[c] == t0 ? CS_T_ACCENT : CS_T_TEXT));
    if (g->more[c] > 0) {
      snprintf(b, sizeof b, tr("%d more"), g->more[c]);
      dp_text(rp, cs_small(), r.x0 + 4, r.y1 - cs_small()->tf_YSize - 1, b, -1, r.x1 - r.x0 - 6, cs_pen(CS_T_ACCENT));
    }
  }
  for (i = 0; i < g->nbox; i++) draw_box(d, rp, &ev[p][g->box[i].ev], &g->box[i], 1);
}
static void calendar(VData *d, Object *obj, struct RastPort *rp)
{
  int ws = dp_week_start(), nd, p, weeks, y, m, dd, i;
  long days[42];
  char b[96], right[64];
  LONG top, w;
  PimCal cl[NPANEL + 8];
  int ncl = pim_calendar_list(d->s, DN_CAL_EVENTS, cl, NPANEL + 8), nvis = 0;
  nd = dn_view_days(d->view, d->day, ws, 0x3E, days);
  if (nd <= 0) { days[0] = d->day; nd = 1; }
  range_title(d, days, nd, b, sizeof b);
  right[0] = 0;
  {
    int k;
    for (k = 0; k < ncl; k++) if (cl[k].visible) nvis++;
    if (nvis > 1 && d->overlay) snprintf(right, sizeof right, tr("%d calendars"), nvis);
  }
  top = title(rp, obj, b, right);
  /* the panels: one (every visible calendar), or side by side */
  npanel = 1; panelcal[0] = 0;
  if (!d->overlay && nvis > 1) {
    npanel = 0;
    for (i = 0; i < ncl && npanel < NPANEL; i++) if (cl[i].visible) panelcal[npanel++] = cl[i].id;
  }
  w = _mwidth(obj) / npanel;
  dn_civil_from_days(d->day, &y, &m, &dd);
  for (p = 0; p < npanel; p++) {
    DnLayout l;
    const char *name = NULL;
    char nm[60];
    CvRect area;
    area.x0 = _mleft(obj) + p * w; area.x1 = p == npanel - 1 ? _mright(obj) : area.x0 + w - 3;
    area.y0 = top; area.y1 = _mbottom(obj);
    panelr[p] = area;
    if (npanel > 1) { for (i = 0; i < ncl; i++) if (cl[i].id == panelcal[p]) name = dp_l1(cl[i].name, nm, sizeof nm); }
    nev[p] = pim_events_cal(d->s, panelcal[p], day_start(days[0]), day_start(days[nd - 1] + 1), ev[p], MAXEV);
    memset(&l, 0, sizeof l);
    if (d->view == DN_VIEW_MONTH) {
      weeks = (nd + 6) / 7;
      pim_layout_month(days, weeks, cv_month_lanes(area, weeks, (int)fh()), &l);
      cv_month(&geo[p], &l, nev[p], days, nd, area, (int)fh());
      draw_month(d, obj, rp, p, m, name);
    } else {
      pim_layout_days(days, nd, &l);
      cv_days(&geo[p], &l, nev[p], days, nd, d->view, area, (int)fh(), (int)dp_textlen(rp, cs_small(), "00:00") + 8, d->first_hour);
      d->first_hour = geo[p].first_hour;
      draw_days(d, obj, rp, p, name);
    }
    dn_layout_free(&l);
    if (p + 1 < npanel) cs_fill(rp, area.x1 + 1, top, area.x1 + 2, _mbottom(obj), cs_pen(CS_T_BORDER2));
  }
  if (!nev[0] && npanel == 1 && !ncl)
    empty(rp, obj, _mleft(obj), _mright(obj), _mtop(obj) + _mheight(obj) / 2 - fh(), "No calendar yet", "New Appointment adds one; File > Import brings in .ics files.");
}
/* a click in the calendar: what it hit, into the selection */
static int cal_click(VData *d, LONG x, LONG y, int *newday)
{
  int p, col, minute, e;
  *newday = 0;
  for (p = 0; p < npanel; p++) {
    if (x < panelr[p].x0 || x > panelr[p].x1) continue;
    e = cv_hit(&geo[p], (int)x, (int)y, &col, &minute);
    if (e >= 0 && e < nev[p]) {
      d->sel = ev[p][e].id; d->selstart = ev[p][e].start; d->selcal = ev[p][e].calendar; d->selminute = -1;
      if (col >= 0) d->day = geo[p].days[col];
      return 1;
    }
    d->sel = 0; d->selstart = 0; d->selcal = panelcal[p];
    d->selminute = minute;
    if (col >= 0) { d->day = geo[p].days[col]; *newday = 1; }
    return 1;
  }
  return 0;
}

/* ---------------------------------------------------------------- people */
static LONG list_rowh(int mode) { return mode == 2 ? 2 * fh() + 8 : fh() + 8; }
static void people(VData *d, Object *obj, struct RastPort *rp)
{
  LONG top, lh = list_rowh(2), y, lw, i;
  char a[160], b[200];
  int k, fav = -1;
  nrow = pim_contacts(d->s, d->filter, pc, MAXROW);
  nrows = 0;
  for (k = 0; k < nrow; k++) {
    if (pc[k].favorite && fav != 1) { rowitem[nrows++] = -1; fav = 1; }
    if (!pc[k].favorite && fav == 1) { rowitem[nrows++] = -2; fav = 0; }
    rowitem[nrows++] = k;
  }
  if (d->filter[0]) snprintf(b, sizeof b, "%s: \"%s\"", tr("Contacts"), d->filter); else snprintf(b, sizeof b, "%s", tr("Contacts"));
  snprintf(a, sizeof a, tr("%d people"), nrow);
  top = title(rp, obj, b, a);
  lw = _mwidth(obj) > 420 ? _mwidth(obj) * 45 / 100 : _mwidth(obj);
  cs_fill(rp, _mleft(obj), top, _mright(obj), _mbottom(obj), cs_pen(CS_T_WHITE));
  if (d->top > nrows - 1) d->top = nrows > 0 ? nrows - 1 : 0;
  if (d->top < 0) d->top = 0;
  for (i = d->top, y = top + 2; i < nrows && y + lh <= _mbottom(obj); i++) {
    LONG x0 = _mleft(obj);
    if (rowitem[i] < 0) {
      dp_text(rp, cs_bold(), x0 + 8, y + 3, tr(rowitem[i] == -1 ? "Favorites" : "Contacts"), -1, lw - 16, cs_pen(CS_T_ACCENT));
      cs_fill(rp, x0 + 4, y + fh() + 5, x0 + lw - 6, y + fh() + 5, cs_pen(CS_T_BORDER));
      y += fh() + 8;
      continue;
    }
    k = rowitem[i];
    if (pc[k].id == d->sel) cs_fill(rp, x0 + 2, y, x0 + lw - 4, y + lh - 2, cs_pen(CS_T_SELECTION));
    cs_fill(rp, x0 + 8, y + 3, x0 + 8 + 2 * fh(), y + 3 + 2 * fh() - 2, cs_pen(pc[k].group ? CS_T_ACCENT : CS_T_CHECKED));
    if (pc[k].group) cs_icon_pen(rp, IC_GROUPS, x0 + 8 + fh() - 7, y + fh() - 4, 14, cs_pen(CS_T_ONACCENT));
    else { snprintf(b, sizeof b, "%c", dp_l1(pc[k].name, a, sizeof a)[0] ? a[0] : '?'); dp_text(rp, cs_bold(), x0 + 8 + fh() - 3, y + fh() / 2 + 3, b, 1, fh(), cs_pen(CS_T_ACCENT)); }
    dp_text(rp, cs_bold(), x0 + 16 + 2 * fh(), y + 3, dp_l1(pc[k].name, a, sizeof a), -1, lw - 2 * fh() - 26, cs_pen(CS_T_TEXT));
    if (pc[k].group) cs_strlcpy(b, tr("Contact group"), sizeof b);
    else snprintf(b, sizeof b, "%s%s%s", pc[k].email, pc[k].email[0] && pc[k].company[0] ? " - " : "", pc[k].company);
    dp_text(rp, cs_font(), x0 + 16 + 2 * fh(), y + fh() + 4, dp_l1(b, a, sizeof a), -1, lw - 2 * fh() - 26, cs_pen(CS_T_DIM));
    if (pc[k].favorite) cs_icon(rp, IC_FAVORITE, x0 + lw - 22, y + 3, 12, 0);
    y += lh;
  }
  if (!nrow) empty(rp, obj, _mleft(obj), _mleft(obj) + lw, _mtop(obj) + _mheight(obj) / 2 - fh(), d->filter[0] ? "No one found" : "No contacts yet",
                   d->filter[0] ? "Search People again with other words." : "New Contact adds one; Add Sender to Contacts takes one from a message.");
  /* the card */
  if (lw < _mwidth(obj)) {
    PimContactForm f;
    LONG cx = _mleft(obj) + lw + 12, cw = _mright(obj) - cx - 8, cy = top + 10;
    cs_fill(rp, _mleft(obj) + lw, top, _mleft(obj) + lw, _mbottom(obj), cs_pen(CS_T_BORDER));
    if (d->sel && !pim_contact_get(d->s, d->sel, &f)) {
      static const char *const ph[4] = { "Work", "Home", "Mobile", "Fax" };
      static const char *const em[3] = { "Email", "Email 2", "Email 3" };
      dp_text(rp, cs_big()->tf_YSize < 3 * fh() ? cs_big() : cs_bold(), cx, cy, dp_l1(f.name, a, sizeof a), -1, cw, cs_pen(CS_T_TEXT));
      cy += (cs_big()->tf_YSize < 3 * fh() ? cs_big()->tf_YSize : fh()) + 6;
      if (f.jobtitle[0] || f.company[0]) { snprintf(b, sizeof b, "%s%s%s", f.jobtitle, f.jobtitle[0] && f.company[0] ? ", " : "", f.company); dp_text(rp, cs_font(), cx, cy, dp_l1(b, a, sizeof a), -1, cw, cs_pen(CS_T_DIM)); cy += fh() + 8; }
      for (k = 0; k < 3; k++) if (f.email[k][0]) { dp_text(rp, cs_small(), cx, cy + 1, tr(em[k]), -1, 70, cs_pen(CS_T_DIM)); dp_text(rp, cs_font(), cx + 72, cy, dp_l1(f.email[k], a, sizeof a), -1, cw - 72, cs_pen(CS_T_ACCENT)); cy += fh() + 4; }
      for (k = 0; k < 4; k++) if (f.phone[k][0]) { dp_text(rp, cs_small(), cx, cy + 1, tr(ph[k]), -1, 70, cs_pen(CS_T_DIM)); dp_text(rp, cs_font(), cx + 72, cy, dp_l1(f.phone[k], a, sizeof a), -1, cw - 72, cs_pen(CS_T_TEXT)); cy += fh() + 4; }
      if (f.address[0]) { dp_text(rp, cs_small(), cx, cy + 1, tr("Address"), -1, 70, cs_pen(CS_T_DIM)); dp_text(rp, cs_font(), cx + 72, cy, dp_l1(f.address, a, sizeof a), -1, cw - 72, cs_pen(CS_T_TEXT)); cy += fh() + 4; }
      if (f.web[0]) { dp_text(rp, cs_small(), cx, cy + 1, tr("Web page"), -1, 70, cs_pen(CS_T_DIM)); dp_text(rp, cs_font(), cx + 72, cy, dp_l1(f.web, a, sizeof a), -1, cw - 72, cs_pen(CS_T_TEXT)); cy += fh() + 4; }
      if (f.categories[0]) { dp_text(rp, cs_small(), cx, cy + 1, tr("Categories"), -1, 70, cs_pen(CS_T_DIM)); dp_text(rp, cs_font(), cx + 72, cy, dp_l1(f.categories, a, sizeof a), -1, cw - 72, cs_pen(CS_T_TEXT)); cy += fh() + 4; }
      if (f.group && f.members[0]) { dp_text(rp, cs_small(), cx, cy + 1, tr("Members"), -1, 70, cs_pen(CS_T_DIM)); dp_text(rp, cs_font(), cx + 72, cy, dp_l1(f.members, a, sizeof a), -1, cw - 72, cs_pen(CS_T_TEXT)); cy += fh() + 4; }
      if (f.notes[0] && cy + fh() < _mbottom(obj)) { cy += 4; dp_text(rp, cs_font(), cx, cy, dp_l1(f.notes, a, sizeof a), -1, cw, cs_pen(CS_T_TEXT)); }
    } else if (nrow) empty(rp, obj, cx, _mright(obj), _mtop(obj) + _mheight(obj) / 2 - fh(), "Select a contact", "Double-click to change it.");
  }
}

/* ---------------------------------------------------------------- tasks */
static void tasks(VData *d, Object *obj, struct RastPort *rp)
{
  LONG top, lh = list_rowh(3), y, i;
  char a[160], b[40];
  int k, g = -1;
  static const char *const filt[] = { "Active", "All Tasks", "Completed", "Due Today", "Overdue" };
  nrow = pim_tasks(d->s, d->view, pt, MAXROW);
  nrows = 0;
  for (k = 0; k < nrow; k++) { if (pt[k].group != g) { g = pt[k].group; rowitem[nrows++] = -1 - g; } rowitem[nrows++] = k; }
  snprintf(a, sizeof a, "%s: %s", tr("Tasks"), tr(filt[d->view >= 0 && d->view < 5 ? d->view : 0]));
  snprintf(b, sizeof b, tr("%d tasks"), nrow);
  top = title(rp, obj, a, b);
  cs_fill(rp, _mleft(obj), top, _mright(obj), _mbottom(obj), cs_pen(CS_T_WHITE));
  if (d->top > nrows - 1) d->top = nrows > 0 ? nrows - 1 : 0;
  if (d->top < 0) d->top = 0;
  for (i = d->top, y = top + 2; i < nrows && y + lh <= _mbottom(obj); i++, y += lh) {
    LONG bx = _mleft(obj) + 8, by = y + (lh - 11) / 2;
    if (rowitem[i] < 0) {
      int gg = -1 - rowitem[i];
      dp_text(rp, cs_bold(), bx, y + 4, tr(dn_task_group_label(gg)), -1, _mwidth(obj) - 16, cs_pen(gg == DN_TG_OVERDUE ? CS_T_RED : CS_T_ACCENT));
      cs_fill(rp, _mleft(obj) + 4, y + lh - 2, _mright(obj) - 4, y + lh - 2, cs_pen(CS_T_BORDER));
      continue;
    }
    k = rowitem[i];
    if (pt[k].id == d->sel) cs_fill(rp, _mleft(obj) + 2, y, _mright(obj) - 2, y + lh - 2, cs_pen(CS_T_SELECTION));
    cs_fill(rp, bx, by, bx + 10, by + 10, cs_pen(pt[k].done ? CS_T_ACCENT : CS_T_WHITE));
    cs_rect(rp, bx, by, bx + 10, by + 10, cs_pen(CS_T_INPUTBORDER));
    if (pt[k].done) cs_icon_pen(rp, CS_IC_TICK, bx, by, 11, cs_pen(CS_T_ONACCENT));
    if (pt[k].importance == DN_IMP_HIGH) cs_icon(rp, IC_HIGH, bx + 14, by, 12, 0);
    else if (pt[k].importance == DN_IMP_LOW) cs_icon(rp, IC_LOW, bx + 14, by, 12, 0);
    b[0] = 0;
    if (pt[k].due) { DnTm tm; dn_time_split(pt[k].due - 1, dp_tzoff(), &tm); snprintf(b, sizeof b, "%s %d.%d.%04d", tr(wds[dn_wday(dn_local_day(pt[k].due - 1, dp_tzoff()))]), tm.day, tm.month, tm.year); }
    dp_text(rp, cs_font(), _mright(obj) - 8 - dp_textlen(rp, cs_font(), b), y + 4, b, -1, 120, cs_pen(pt[k].group == DN_TG_OVERDUE ? CS_T_RED : CS_T_DIM));
    if (pt[k].msg) cs_icon(rp, IC_MAIL, _mright(obj) - 140, by, 12, 0);
    if (pt[k].recurring) cs_icon(rp, IC_SNOOZE, _mright(obj) - 156, by, 12, 0);
    {
      /* (round 4) the reminder: a bell and its time, under the title when the row is tall enough, else after it */
      LONG tw = _mwidth(obj) - 210;
      if (pt[k].remind) {
        char r[60];
        DnTm tm;
        dn_time_split(pt[k].remind, dp_tzoff(), &tm);
        snprintf(r, sizeof r, "%d.%d. %02d:%02d", tm.day, tm.month, tm.hour, tm.min);
        cs_icon(rp, IC_REMINDER, _mright(obj) - 172, by, 12, 0);
        if (lh >= 2 * fh() + 6) dp_text(rp, cs_small(), bx + 30, y + 4 + fh() + 1, r, -1, tw, cs_pen(pt[k].remind <= dp_now() ? CS_T_RED : CS_T_DIM));
        else { LONG rw = dp_textlen(rp, cs_small(), r) + 8; tw -= rw; if (tw > 40) dp_text(rp, cs_small(), bx + 30 + tw + 4, y + 5, r, -1, rw, cs_pen(pt[k].remind <= dp_now() ? CS_T_RED : CS_T_DIM)); else tw += rw; }
      }
      dp_text(rp, pt[k].done ? cs_font() : cs_bold(), bx + 30, y + 4, dp_l1(pt[k].title, a, sizeof a), -1, tw, cs_pen(pt[k].done ? CS_T_DIM : CS_T_TEXT));
    }
    if (pt[k].done) cs_fill(rp, bx + 30, y + 4 + fh() / 2, bx + 30 + dp_textlen(rp, cs_font(), a), y + 4 + fh() / 2, cs_pen(CS_T_DIM));
    cs_fill(rp, _mleft(obj) + 4, y + lh - 1, _mright(obj) - 4, y + lh - 1, cs_pen(CS_T_BORDER2));
  }
  if (!nrow) empty(rp, obj, _mleft(obj), _mright(obj), _mtop(obj) + _mheight(obj) / 2 - fh(), "No tasks yet",
                   "New Task adds one; a flagged message is a task to follow up: Home > Follow Up.");
}
/* the row (index into rowitem) at y in People or Tasks, -1 none */
static int row_at(VData *d, Object *obj, LONG y)
{
  LONG yy = _mtop(obj) + fh() + 10 + 2, lh = list_rowh(d->mode), i;
  for (i = d->top; i < nrows; i++) {
    LONG h = d->mode == 2 && rowitem[i] < 0 ? fh() + 8 : lh;
    if (y >= yy && y < yy + h) return (int)i;
    yy += h;
    if (yy > _mbottom(obj)) break;
  }
  return -1;
}
static u32 row_id(VData *d, int r) { int k = r >= 0 && r < nrows ? rowitem[r] : -1; return k < 0 ? 0 : d->mode == 2 ? pc[k].id : pt[k].id; }
static int row_of(VData *d, u32 id) { int r; for (r = 0; r < nrows; r++) if (row_id(d, r) == id) return r; return -1; }
static LONG rows_visible(VData *d, Object *obj) { LONG n = (_mheight(obj) - fh() - 12) / list_rowh(d->mode); return n < 1 ? 1 : n; }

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
    d->view = d->mode == 1 ? DN_VIEW_MONTH : 0;
    d->day = -1;
    d->overlay = 1;
    d->first_hour = 8;
    d->selminute = -1;
    CS_EHN(d, IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY);
    return (ULONG)obj;
  }
  case OM_SET: {
    struct TagItem *tags = ((struct opSet *)msg)->ops_AttrList, *t;
    int redraw = 0;
    d = INST_DATA(cl, obj);
    if ((t = FindTagItem(MUIA_Pim_View, tags))) { d->view = (int)t->ti_Data; d->top = 0; redraw = 1; }
    if ((t = FindTagItem(MUIA_Pim_Day, tags))) { d->day = (long)t->ti_Data; redraw = 1; }
    if ((t = FindTagItem(MUIA_Pim_Overlay, tags))) { d->overlay = (int)t->ti_Data; redraw = 1; }
    if ((t = FindTagItem(MUIA_Pim_Filter, tags))) { cs_strlcpy(d->filter, t->ti_Data ? (const char *)t->ti_Data : "", sizeof d->filter); d->top = 0; d->sel = 0; redraw = 1; }
    if ((t = FindTagItem(MUIA_Pim_Selected, tags))) { d->sel = (u32)t->ti_Data; redraw = 1; }
    if ((t = FindTagItem(MUIA_Pim_SelStart, tags))) {
      DnTm tm;
      d->selstart = (DnTime)t->ti_Data;
      if (d->selstart && d->mode == 1) {
        d->day = dn_local_day(d->selstart, dp_tzoff());
        dn_time_split(d->selstart, dp_tzoff(), &tm);
        if (tm.hour < d->first_hour || tm.hour >= d->first_hour + 6) d->first_hour = tm.hour > 1 ? tm.hour - 1 : 0;
      }
      redraw = 1;
    }
    if (d->shown && redraw) MUI_Redraw(obj, MADF_DRAWOBJECT);
    break;
  }
  case OM_GET: {
    struct opGet *g = (struct opGet *)msg;
    d = INST_DATA(cl, obj);
    switch (g->opg_AttrID) {
    case MUIA_Pim_View: *g->opg_Storage = (ULONG)d->view; return TRUE;
    case MUIA_Pim_Day: *g->opg_Storage = (ULONG)(d->day < 0 ? today() : d->day); return TRUE;
    case MUIA_Pim_Selected: *g->opg_Storage = (ULONG)d->sel; return TRUE;
    case MUIA_Pim_SelStart: *g->opg_Storage = (ULONG)d->selstart; return TRUE;
    case MUIA_Pim_SelMinute: *g->opg_Storage = (ULONG)(LONG)d->selminute; return TRUE;
    case MUIA_Pim_SelCal: *g->opg_Storage = (ULONG)d->selcal; return TRUE;
    case MUIA_Pim_Overlay: *g->opg_Storage = (ULONG)d->overlay; return TRUE;
    }
    break;
  }
  case MUIM_AskMinMax:
    DoSuperMethodA(cl, obj, msg);
    CS_MINMAX(msg, 200, 400, MUI_MAXMAX, 120, 300, MUI_MAXMAX);
    return 0;
  case MUIM_Setup:
    if (!DoSuperMethodA(cl, obj, msg)) return FALSE;
    d = INST_DATA(cl, obj);
    cs_theme_setup(obj);
    cs_theme_handler(obj, &d->ehn);
    cs_ctx_attach(obj);
    return TRUE;
  case MUIM_Cleanup: d = INST_DATA(cl, obj); cs_buf_free(&d->buf); cs_theme_cleanup(obj); break;
  case MUIM_Show: ((VData *)INST_DATA(cl, obj))->shown = 1; break;
  case MUIM_Hide: d = INST_DATA(cl, obj); d->shown = 0; cs_buf_free(&d->buf); break;
  case MUIM_Draw: {
    struct RastPort *rp;
    DoSuperMethodA(cl, obj, msg);
    d = INST_DATA(cl, obj);
    if (!(((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE))) return 0;
    if (d->day < 0) d->day = today();
    rp = cs_buf_begin(&d->buf, obj);
    if (d->mode == 1) calendar(d, obj, rp);
    else if (d->mode == 2) people(d, obj, rp);
    else tasks(d, obj, rp);
    cs_buf_show(&d->buf, obj, _mleft(obj), _mtop(obj), _mright(obj), _mbottom(obj));
    return 0;
  }
  case MUIM_Pim_Tick:
    if (app) DoMethod(app, MUIM_Application_ReturnID, ID_TIMER);
    return 0;
  case MUIM_Pim_Refresh:
    d = INST_DATA(cl, obj);
    if (d->shown) MUI_Redraw(obj, MADF_DRAWOBJECT);
    return 0;
  case MUIM_ContextMenuBuild: {
    struct MUIP_ContextMenuBuild *m = (struct MUIP_ContextMenuBuild *)msg;
    int nd;
    d = INST_DATA(cl, obj);
    if (d->mode == 1) {
      cal_click(d, m->mx, m->my, &nd);
      MUI_Redraw(obj, MADF_DRAWOBJECT);
      report(obj, ID_PIMCHG);
      return d->sel ? (ULONG)cs_ctx_menu("Appointment", dc_ctx_appt, dc_nctx_appt) : (ULONG)cs_ctx_menu("Calendar", dc_ctx_calday, dc_nctx_calday);
    } else {
      int r = row_at(d, obj, m->my);
      u32 id = row_id(d, r);
      if (id && id != d->sel) { d->sel = id; MUI_Redraw(obj, MADF_DRAWOBJECT); report(obj, ID_PIMCHG); }
      if (!d->sel) return 0;
      return d->mode == 2 ? (ULONG)cs_ctx_menu("Contact", dc_ctx_contact, dc_nctx_contact) : (ULONG)cs_ctx_menu("Task", dc_ctx_task, dc_nctx_task);
    }
  }
  case MUIM_ContextMenuChoice: cs_ctx_choice(((struct MUIP_ContextMenuChoice *)msg)->item); return 0;
  case MUIM_HandleEvent: {
    struct IntuiMessage *im = ((struct MUIP_HandleEvent *)msg)->imsg;
    d = INST_DATA(cl, obj);
    if (!im || !d->shown) return 0;
    if (im->Class == IDCMP_RAWKEY) {
      int k = im->Code;
      if (k & 0x80) return 0;
      if ((k == 0x7A || k == 0x7B) && CS_INSIDE(obj, im)) {
        /* the wheel: hours in the day views, weeks in the month, rows in the lists */
        if (d->mode == 1 && d->view != DN_VIEW_MONTH) d->first_hour += k == 0x7A ? -2 : 2;
        else if (d->mode == 1) d->day = dn_view_step(DN_VIEW_WEEK, d->day, k == 0x7A ? -1 : 1);
        else d->top += k == 0x7A ? -3 : 3;
        if (d->first_hour < 0) d->first_hour = 0;
        MUI_Redraw(obj, MADF_DRAWOBJECT);
        return MUI_EventHandlerRC_Eat;
      }
      {
        /* the keys are the view's while no gadget (the search box) has them */
        APTR ao = _win(obj) ? (APTR)cs_get(_win(obj), MUIA_Window_ActiveObject) : NULL;
        if (!_window(obj) || _window(obj) != im->IDCMPWindow || (ao && ao != (APTR)obj)) return 0;
      }
      if (k == 0x44 || k == 0x43) { report(obj, ID_PIMOPEN); return MUI_EventHandlerRC_Eat; }       /* Return */
      if (k == 0x46) { report(obj, d->mode == 1 ? ID_APPT_DELETE : d->mode == 2 ? ID_PPL_DELETE : ID_TASK_DELETE); return MUI_EventHandlerRC_Eat; }
      if (d->mode == 1 && (k == 0x4C || k == 0x4D || k == 0x4E || k == 0x4F)) {
        long step = k == 0x4E ? 1 : k == 0x4F ? -1 : d->view == DN_VIEW_MONTH || d->view == DN_VIEW_WEEK ? (k == 0x4D ? 7 : -7) : 0;
        if (!step && d->view != DN_VIEW_MONTH) { d->first_hour += k == 0x4D ? 1 : -1; if (d->first_hour < 0) d->first_hour = 0; }
        else { d->day += step; d->sel = 0; report(obj, ID_PIMCHG); }
        MUI_Redraw(obj, MADF_DRAWOBJECT);
        return MUI_EventHandlerRC_Eat;
      }
      if (d->mode != 1 && (k == 0x4C || k == 0x4D)) {
        int r = row_of(d, d->sel), n = nrows;
        do r += k == 0x4D ? 1 : -1; while (r >= 0 && r < n && rowitem[r] < 0);
        if (r >= 0 && r < n) {
          d->sel = row_id(d, r);
          if (r < d->top) d->top = r;
          if (r >= d->top + rows_visible(d, obj)) d->top = r - rows_visible(d, obj) + 1;
          MUI_Redraw(obj, MADF_DRAWOBJECT);
          report(obj, ID_PIMCHG);
        }
        return MUI_EventHandlerRC_Eat;
      }
      return 0;
    }
    if (im->Class == IDCMP_MOUSEBUTTONS && im->Code == SELECTDOWN && CS_INSIDE(obj, im)) {
      int dbl;
      set(_win(obj), MUIA_Window_ActiveObject, (ULONG)obj);
      if (d->mode == 1) {
        int nd;
        if (!cal_click(d, im->MouseX, im->MouseY, &nd)) return MUI_EventHandlerRC_Eat;
        dbl = (d->sel ? d->sel == d->lastsel : !d->lastsel && d->day == d->lastday && d->selminute == d->lastmin) &&
              DoubleClick(d->lastsec, d->lastmic, im->Seconds, im->Micros);
      } else {
        int r = row_at(d, obj, im->MouseY);
        u32 id = row_id(d, r);
        if (!id) return MUI_EventHandlerRC_Eat;
        d->sel = id;
        dbl = id == d->lastsel && DoubleClick(d->lastsec, d->lastmic, im->Seconds, im->Micros);
        /* the task's box ticks it */
        if (d->mode == 3 && im->MouseX >= _mleft(obj) + 6 && im->MouseX <= _mleft(obj) + 20) {
          MUI_Redraw(obj, MADF_DRAWOBJECT);
          report(obj, ID_PIMCHG);
          report(obj, ID_TASK_COMPLETE);
          d->lastsec = 0;
          return MUI_EventHandlerRC_Eat;
        }
      }
      MUI_Redraw(obj, MADF_DRAWOBJECT);
      report(obj, ID_PIMCHG);
      if (dbl) { report(obj, ID_PIMOPEN); d->lastsec = d->lastmic = 0; }
      else { d->lastsec = im->Seconds; d->lastmic = im->Micros; }
      d->lastsel = d->sel; d->lastday = d->day; d->lastmin = d->selminute;
      return MUI_EventHandlerRC_Eat;
    }
    return 0;
  }
  }
  return DoSuperMethodA(cl, obj, msg);
}
struct MUI_CustomClass *pim_class(void)
{
  if (!vcls) vcls = MUI_CreateCustomClass(NULL, (STRPTR)MUIC_Area, NULL, sizeof(VData), (APTR)vdispatch);
  return vcls;
}
void pim_class_free(void) { if (vcls) { MUI_DeleteCustomClass(vcls); vcls = NULL; } }
