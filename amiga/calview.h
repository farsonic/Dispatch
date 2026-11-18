/*
 * calview.h - where the calendar view's parts go (pimmui.c draws them): the days' cells or
 * columns, the hours, the all-day band, every event's box from the core's layout (calendar.h
 * dn_layout_days / dn_layout_month, through pim.h's pim_layout_*), and what a click hits. Plain
 * arithmetic with no AmigaOS calls, so tests/pimuitest.c checks it natively.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_CALVIEW_H
#define DISPATCH_CALVIEW_H

#include "../core/calendar.h"

typedef struct CvRect { int x0, y0, x1, y1; } CvRect;      /* inclusive */
typedef struct CvBox {
  int ev;                     /* the event's index (pim_events') */
  CvRect r;
  int col;                    /* its day (the first, for a bar) */
  int band;                   /* a bar (all-day band or month cell) rather than a box in the hours */
  int cont_before, cont_after;
} CvBox;
#define CV_MAXBOX 400
typedef struct CvGeom {
  int view;                   /* DN_VIEW_ */
  CvRect area;
  int ndays, cols, rows;
  long days[42];
  int lineh;                  /* a line of text and its gap */
  int head;                   /* the days' names along the top */
  CvRect band;                /* day views: the all-day band */
  CvRect hours;               /* day views: the hours' part (columns, without the hour labels) */
  int timew;                  /* day views: the hour labels' width */
  int hourh, first_hour, hours_shown;
  CvRect cell[42];            /* each day: its column (under the band) or its month cell */
  CvBox box[CV_MAXBOX]; int nbox;
  int more[42];               /* month: events a cell has no room for */
} CvGeom;

/* day, work week, week: the columns, the band (as many rows as the layout needs, one at least),
   hours from first_hour (moved back so that the day's end shows when it would be past it) */
void cv_days(CvGeom *g, const DnLayout *l, int nev, const long *days, int ndays, int view, CvRect area, int lineh, int timew, int first_hour);
/* how many events a month cell of the area has room for */
int  cv_month_lanes(CvRect area, int weeks, int lineh);
void cv_month(CvGeom *g, const DnLayout *l, int nev, const long *days, int ndays, CvRect area, int lineh);
/* what is at x, y: an event's index, or -1; *col its day (-1 none), *minute (day views, in the
   hours: from midnight, on the half hour) or -1 */
int  cv_hit(const CvGeom *g, int x, int y, int *col, int *minute);
/* the hour the view should start at to show minute m (keeping first if it does) */
int  cv_scroll_to(const CvGeom *g, int minute);

#endif
