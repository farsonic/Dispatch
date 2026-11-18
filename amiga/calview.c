/*
 * calview.c - the calendar view's geometry (calview.h).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include "calview.h"

static void add_box(CvGeom *g, int ev, int x0, int y0, int x1, int y1, int col, int band, int cb, int ca)
{
  CvBox *b;
  if (g->nbox >= CV_MAXBOX || x1 < x0 || y1 < y0) return;
  b = &g->box[g->nbox++];
  b->ev = ev; b->r.x0 = x0; b->r.y0 = y0; b->r.x1 = x1; b->r.y1 = y1;
  b->col = col; b->band = band; b->cont_before = cb; b->cont_after = ca;
}
void cv_days(CvGeom *g, const DnLayout *l, int nev, const long *days, int ndays, int view, CvRect area, int lineh, int timew, int first_hour)
{
  int i, w, cw, rows, top, h;
  memset(g, 0, sizeof *g);
  if (ndays < 1) ndays = 1;
  if (ndays > 42) ndays = 42;
  g->view = view; g->area = area; g->ndays = g->cols = ndays; g->rows = 1; g->lineh = lineh; g->timew = timew;
  memcpy(g->days, days, (size_t)ndays * sizeof *days);
  g->head = lineh + 4;
  w = area.x1 - area.x0 + 1 - timew;
  cw = w / ndays;
  if (cw < 4) cw = 4;
  rows = l && l->band_rows > 0 ? l->band_rows : 1;
  if (rows > 4) rows = 4;
  g->band.x0 = area.x0 + timew; g->band.x1 = area.x0 + timew + cw * ndays - 1;
  g->band.y0 = area.y0 + g->head; g->band.y1 = g->band.y0 + rows * (lineh + 3) + 3;
  top = g->band.y1 + 2;
  g->hours.x0 = g->band.x0; g->hours.x1 = g->band.x1; g->hours.y0 = top; g->hours.y1 = area.y1;
  g->hourh = 2 * lineh + 4;
  h = area.y1 - top + 1;
  g->hours_shown = h / g->hourh;
  if (g->hours_shown < 1) g->hours_shown = 1;
  if (g->hours_shown > 24) { g->hours_shown = 24; g->hourh = h / 24; }
  if (first_hour < 0) first_hour = 0;
  if (first_hour + g->hours_shown > 24) first_hour = 24 - g->hours_shown;
  g->first_hour = first_hour;
  for (i = 0; i < ndays; i++) { g->cell[i].x0 = g->hours.x0 + i * cw; g->cell[i].x1 = g->hours.x0 + (i + 1) * cw - 1; g->cell[i].y0 = top; g->cell[i].y1 = area.y1; }
  if (!l) return;
  for (i = 0; i < l->nband; i++) {
    const DnBandBox *b = &l->band[i];
    int y;
    if (b->inst >= nev || b->row >= rows || b->first < 0 || b->last >= ndays) continue;
    y = g->band.y0 + 2 + b->row * (lineh + 3);
    add_box(g, b->inst, g->cell[b->first].x0 + 1, y, g->cell[b->last].x1 - 1, y + lineh, b->first, 1, b->cont_before, b->cont_after);
  }
  for (i = 0; i < l->nbox; i++) {
    const DnDayBox *b = &l->box[i];
    int x0, x1, y0, y1, lo = g->first_hour * 60, hi = (g->first_hour + g->hours_shown) * 60, lanew;
    if (b->inst >= nev || b->col < 0 || b->col >= ndays || b->nlanes < 1) continue;
    if (b->bottom <= lo || b->top >= hi) continue;
    lanew = (g->cell[b->col].x1 - g->cell[b->col].x0 + 1) / b->nlanes;
    x0 = g->cell[b->col].x0 + b->lane * lanew + 1;
    x1 = x0 + lanew - 3;
    y0 = top + ((b->top > lo ? b->top : lo) - lo) * g->hourh / 60;
    y1 = top + ((b->bottom < hi ? b->bottom : hi) - lo) * g->hourh / 60 - 1;
    if (y1 < y0 + lineh) y1 = y0 + lineh;
    if (y1 > area.y1) y1 = area.y1;
    add_box(g, b->inst, x0, y0, x1, y1, b->col, 0, b->cont_before || b->top < lo, b->cont_after || b->bottom > hi);
  }
}
int cv_month_lanes(CvRect area, int weeks, int lineh)
{
  int head = lineh + 4, ch = weeks > 0 ? (area.y1 - area.y0 + 1 - head) / weeks : 0;
  int lanes = (ch - (lineh + 3) - (lineh + 1)) / (lineh + 2);
  return lanes < 1 ? 1 : lanes;
}
void cv_month(CvGeom *g, const DnLayout *l, int nev, const long *days, int ndays, CvRect area, int lineh)
{
  int i, cw, ch, weeks = (ndays + 6) / 7, lanes;
  memset(g, 0, sizeof *g);
  if (ndays > 42) ndays = 42;
  if (weeks < 1) weeks = 1;
  g->view = DN_VIEW_MONTH; g->area = area; g->ndays = ndays; g->cols = 7; g->rows = weeks; g->lineh = lineh;
  memcpy(g->days, days, (size_t)ndays * sizeof *days);
  g->head = lineh + 4;
  cw = (area.x1 - area.x0 + 1) / 7;
  ch = (area.y1 - area.y0 + 1 - g->head) / weeks;
  for (i = 0; i < ndays; i++) {
    g->cell[i].x0 = area.x0 + (i % 7) * cw; g->cell[i].x1 = g->cell[i].x0 + cw - 1;
    g->cell[i].y0 = area.y0 + g->head + (i / 7) * ch; g->cell[i].y1 = g->cell[i].y0 + ch - 1;
  }
  if (!l) return;
  lanes = cv_month_lanes(area, weeks, lineh);
  for (i = 0; i < 42; i++) g->more[i] = l->more[i];
  for (i = 0; i < l->nband; i++) {
    const DnBandBox *b = &l->band[i];
    int c0 = b->week * 7 + b->first, c1 = b->week * 7 + b->last, y;
    if (b->inst >= nev || b->row >= lanes || c0 < 0 || c1 >= ndays) continue;
    y = g->cell[c0].y0 + lineh + 3 + b->row * (lineh + 2);
    add_box(g, b->inst, g->cell[c0].x0 + 2, y, g->cell[c1].x1 - 2, y + lineh, c0, 1, b->cont_before, b->cont_after);
  }
}
static int in(const CvRect *r, int x, int y) { return x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1; }
int cv_hit(const CvGeom *g, int x, int y, int *col, int *minute)
{
  int i;
  *col = -1; *minute = -1;
  for (i = 0; i < g->ndays; i++) {
    CvRect r = g->cell[i];
    if (g->view != DN_VIEW_MONTH) r.y0 = g->band.y0;
    if (in(&r, x, y)) { *col = i; break; }
  }
  if (g->view != DN_VIEW_MONTH && *col >= 0 && in(&g->hours, x, y)) {
    int m = g->first_hour * 60 + (y - g->hours.y0) * 60 / (g->hourh > 0 ? g->hourh : 1);
    m -= m % 30;
    *minute = m < 0 ? 0 : m > 1410 ? 1410 : m;
  }
  for (i = g->nbox - 1; i >= 0; i--) if (in(&g->box[i].r, x, y)) { if (*col < 0) *col = g->box[i].col; return g->box[i].ev; }
  return -1;
}
int cv_scroll_to(const CvGeom *g, int minute)
{
  int h = minute / 60;
  if (h >= g->first_hour && h < g->first_hour + g->hours_shown) return g->first_hour;
  h = h < g->first_hour ? h : h - g->hours_shown + 1;
  if (h < 0) h = 0;
  if (h + g->hours_shown > 24) h = 24 - g->hours_shown;
  return h;
}
