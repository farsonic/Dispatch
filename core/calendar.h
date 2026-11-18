/*
 * calendar.h - calendars, task lists, notes and journal kept in the store's drawer, and what the
 * Calendar module shows: the times events happen (recurrence expanded, exceptions applied), the
 * day/work week/week/month layouts (events side by side when they overlap), free/busy time,
 * reminders and search.
 *
 * On disk: each collection is one iCalendar file in the store's drawer, "cal<id>.ics", written
 * whole (to cal<id>.new, the one before kept as cal<id>.old, then renamed; read from .ics, else
 * .new, else .old), with its settings in a "[calendar <id>]" section of store.txt: name, kind
 * (events, tasks, notes, journal), color, visible, readonly, source. Why not the store's
 * index-and-data layout: a calendar holds hundreds to a few thousand items, not tens of
 * thousands of messages, each a few hundred bytes; a whole file is read in one go (a year of a
 * busy calendar is about 300 KB) and kept in memory, as the views need all of it anyway to
 * expand recurrences; and a plain .ics is what other programs read, so the files can be copied,
 * mailed, repaired by hand and synchronised as they are.
 *
 * Times: an event's own times are as its file has them (calendar.h shows them in the zone the
 * calendar is shown in, DnCalSet.view); instances are instants (DnTime), all-day ones from the
 * view zone's midnights.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_CALENDAR_H
#define DN_CALENDAR_H

#include "ical.h"
#include "store.h"

enum { DN_CAL_EVENTS, DN_CAL_TASKS, DN_CAL_NOTES, DN_CAL_JOURNAL, DN_CAL_KINDS };

typedef struct DnCal {
  u32 id;                     /* its [calendar id] section and file */
  int kind;                   /* DN_CAL_ */
  char *name;
  u32 rgb;                    /* its colour */
  int visible;                /* shown (overlay of several calendars) */
  int readonly;               /* opened from a file or a subscription: not changed here */
  DnItem **item; int n, cap;
  u32 nextid;
  int dirty;                  /* its file needs writing */
} DnCal;

typedef struct DnCalSet {
  DnStore *store;
  DnCal **cal; int ncal;
  const DnZone *view;         /* the zone the calendar is shown in (default UTC: set it) */
} DnCalSet;

/* ---- the collections */
/* read every [calendar N] of the store; a store without one of a kind gets one ("Calendar",
   "Tasks", "Notes", "Journal": English, the front end translates by kind) */
int  dn_cals_open(DnStore *s, DnCalSet *set);
int  dn_cals_save(DnCalSet *set);                 /* the files of those changed (and store.txt) */
void dn_cals_close(DnCalSet *set);                /* saves, frees */
DnCal *dn_cal_add(DnCalSet *set, int kind, const char *name);
int  dn_cal_remove(DnCalSet *set, u32 id);        /* with its file */
int  dn_cal_rename(DnCalSet *set, DnCal *c, const char *name);
int  dn_cal_set_color(DnCalSet *set, DnCal *c, u32 rgb);
int  dn_cal_set_visible(DnCalSet *set, DnCal *c, int visible);
DnCal *dn_cal_get(const DnCalSet *set, u32 id);
DnCal *dn_cal_default(const DnCalSet *set, int kind);    /* the first of that kind */
int  dn_cal_save(DnCalSet *set, DnCal *c);
const char *dn_cal_kind_title(int kind);          /* "Calendar", "Tasks", "Notes", "Journal" */

/* ---- items in a collection. dn_cal_put takes it (also when it fails: then it is freed): gives
   it an id, a UID if it has none, DTSTAMP/CREATED/LAST-MODIFIED from now */
int  dn_cal_put(DnCalSet *set, DnCal *c, DnItem *it, DnTime now, u32 *id);
DnItem *dn_cal_item(const DnCal *c, u32 id);
DnItem *dn_cal_find(const DnCal *c, const char *uid, const DnCalTime *rid);   /* rid NULL: the series/single item */
int  dn_cal_changed(DnCalSet *set, DnCal *c, DnItem *it, DnTime now);          /* after editing it in place */
int  dn_cal_delete(DnCalSet *set, DnCal *c, u32 id);       /* and its exceptions */
int  dn_cal_move(DnCalSet *set, DnCal *from, u32 id, DnCal *to, u32 *newid);
int  dn_cal_copy(DnCalSet *set, DnCal *from, u32 id, DnCal *to, DnTime now, u32 *newid);   /* a new UID */
/* one occurrence of a series (occ: its RECURRENCE-ID value, as DnInst.rid has it): deleted (an
   EXDATE, and its exception if there was one), or changed (a copy with RECURRENCE-ID, returned
   for editing), or the series cut there (it ends before occ; *rest gets a new series from occ) */
int  dn_cal_delete_occurrence(DnCalSet *set, DnCal *c, DnItem *master, DnCalTime occ, DnTime now);
DnItem *dn_cal_change_occurrence(DnCalSet *set, DnCal *c, DnItem *master, DnCalTime occ, DnTime now);
int  dn_cal_split(DnCalSet *set, DnCal *c, DnItem *master, DnCalTime occ, DnTime now, DnItem **rest);

/* ---- .ics in and out. Import: items with a UID already there replace it when their SEQUENCE
   (then LAST-MODIFIED) is not older; *added and *updated say how many */
int  dn_cal_import(DnCalSet *set, DnCal *c, const char *ics, size_t n, DnTime now, int *added, int *updated);
/* a new collection from a file (Open Calendar): read-only unless writable */
DnCal *dn_cal_open_file(DnCalSet *set, const char *name, const char *ics, size_t n, int writable);
/* the collection as iCalendar; with from < to only the items with an instance in [from, to) */
int  dn_cal_export(const DnCalSet *set, const DnCal *c, DnTime from, DnTime to, DnBuf *out);

/* ---- instances */
typedef struct DnInst {
  DnItem *item;               /* the series (or single item), or the exception that replaces this occurrence */
  DnCal *cal;
  DnTime start, end;          /* end > start, except for an event of no length */
  DnCalTime rid;              /* this occurrence's RECURRENCE-ID value (for Delete Occurrence ...) */
  long day0, day1;            /* the days it covers in the view zone (first, last) */
  int all_day;
  int recurring;              /* one of a series */
} DnInst;
typedef struct DnInstList { DnInst *v; int n, cap; int truncated; } DnInstList;
void dn_insts_free(DnInstList *l);
/* the instances overlapping [from, to) of the visible collections of kind DN_CAL_EVENTS (or of c
   alone), sorted by start (all-day first), at most 20,000 */
int  dn_cal_instances(const DnCalSet *set, const DnCal *c, DnTime from, DnTime to, DnInstList *out);
/* one item's instances (exceptions given among items[0..nitems) by UID) */
int  dn_item_instances(DnItem *it, DnCal *cal, DnItem *const *items, int nitems, const DnZone *view,
                       DnTime from, DnTime to, DnInstList *out);
/* the next occurrence starting at or after t (for a recurring to-do's next due date); DN_ENOTFOUND */
int  dn_item_next(const DnItem *it, const DnZone *view, DnTime t, DnCalTime *occ);

/* ---- views: which days, and where things go on them */
enum { DN_VIEW_DAY, DN_VIEW_WORKWEEK, DN_VIEW_WEEK, DN_VIEW_MONTH };
/* the days a view of anchor shows (week_start 0 Sunday, 1 Monday; workdays bit 0 Sunday ...):
   into days (room for 42), returns how many */
int  dn_view_days(int view, long anchor, int week_start, u32 workdays, long *days);
long dn_view_step(int view, long anchor, int dir);     /* Back (-1) / Forward (+1) */
DnTime dn_day_start(long day, const DnZone *view);      /* the instant a day begins */

#define DN_LAYOUT_MIN 30      /* minutes an event of no or little length takes up in a day view */
typedef struct DnDayBox {
  int inst;                   /* index into the instances */
  int col;                    /* which day (index into days) */
  int top, bottom;            /* minutes from that day's midnight, 0-1440 */
  int lane, nlanes;           /* side by side with what it overlaps: its lane of nlanes */
  int cont_before, cont_after;   /* it goes on from the day before / into the next */
} DnDayBox;
typedef struct DnBandBox {
  int inst;
  int week;                   /* (month view) which week row */
  int first, last;            /* columns it covers */
  int row;                    /* its row in the band (all-day band, or a month cell's lane) */
  int cont_before, cont_after;
} DnBandBox;
typedef struct DnLayout {
  DnDayBox *box; int nbox;
  DnBandBox *band; int nband;
  int band_rows;              /* rows the all-day band needs */
  int more[42];               /* (month view) what a cell can't show for want of lanes */
} DnLayout;
void dn_layout_free(DnLayout *l);
/* day, work week and week views: all-day events and those of 24 hours or more go in the band
   at the top, the rest into the day columns, an event past midnight in each day it touches */
int  dn_layout_days(const DnInstList *in, const long *days, int ndays, const DnZone *view, DnLayout *out);
/* month view: days[0..7*weeks) as from dn_view_days; every instance is a bar in the cells it covers,
   lanes from the top; those past max_lanes counted in more[] */
int  dn_layout_month(const DnInstList *in, const long *days, int weeks, int max_lanes, DnLayout *out);

/* ---- free/busy */
typedef struct DnBusyList { DnPeriod *v; int n; } DnBusyList;
void dn_busy_free(DnBusyList *b);
/* my busy time in [from, to): events not free, not cancelled, not declined (me: my addresses),
   merged; where kinds overlap the stronger one wins (out of office > busy > elsewhere > tentative) */
int  dn_cal_freebusy(const DnCalSet *set, DnTime from, DnTime to, const char *const *me, int nme, DnBusyList *out);
/* a VFREEBUSY item for it */
DnItem *dn_freebusy_item(const DnBusyList *b, DnTime from, DnTime to, const char *org, const char *attendee, DnTime now);
/* Find a Time: starts in [from, to) where a meeting of len seconds is free for everyone in
   lists[0..n) (tentative counts as free when tentative_ok), on workdays between day_start and
   day_end (minutes) in zone view, on step-minute marks; returns how many (at most max) */
int  dn_find_times(const DnBusyList *lists, int n, DnTime from, DnTime to, long len, int tentative_ok,
                   u32 workdays, int day_start, int day_end, int step, const DnZone *view, DnTime *out, int max);

/* ---- reminders */
typedef struct DnReminder {
  DnItem *item; DnCal *cal;
  DnTime when;                /* when it goes off */
  DnTime start;               /* the occurrence (or the to-do's due time) it is for */
  int alarm;                  /* which of the item's alarms */
} DnReminder;
typedef struct DnReminderList { DnReminder *v; int n; } DnReminderList;
void dn_reminders_free(DnReminderList *l);
/* the reminders going off in (after, until] of every collection, not dismissed; sorted by when */
int  dn_cal_reminders(const DnCalSet *set, DnTime after, DnTime until, DnReminderList *out);
int  dn_cal_dismiss(DnCalSet *set, DnCal *c, DnItem *it, DnTime upto);   /* all its alarms up to then */
int  dn_cal_snooze(DnCalSet *set, DnCal *c, DnItem *it, DnTime until);   /* goes off again then */

/* ---- search: items of collections of the kinds in mask (bit DN_CAL_) whose summary, location,
   description, people or categories hold every word of q (case and accents ignored) */
typedef struct DnHit { DnCal *cal; DnItem *item; } DnHit;
int  dn_cal_search(const DnCalSet *set, u32 kinds, const char *q, DnHit **out, int *n);

/* ---- files of the pim modules (calendar.c, contacts.c): written whole and safely */
int  dn_pim_file_read(const DnStore *s, const char *base, const char *ext, char **data, size_t *n);
int  dn_pim_file_write(const DnStore *s, const char *base, const char *ext, const char *data, size_t n);
int  dn_pim_file_remove(const DnStore *s, const char *base, const char *ext);
/* a new UID: random hex @ the host part given (or dispatch.invalid) */
char *dn_pim_uid(const char *domain);
/* every word of q (folded) found in the folded text hay */
int  dn_pim_match(const char *const *words, int nwords, const char *hay);
int  dn_pim_words(const char *q, char ***words, int *n);   /* q folded and split */

#endif
