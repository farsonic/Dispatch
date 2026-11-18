/*
 * mlist.h - the message list as the window shows it, without drawing: the messages of a folder
 * (or of several, for a search) filtered, sorted, gathered into conversations and into Outlook's
 * groups (Today, Yesterday, Monday ... Older; by sender, size ...), turned into rows (group
 * headings, messages, the conversations' other messages when one is expanded), with each row's
 * place in pixels, the selection, and keyboard movement. The MUI class (mlistmui.c) only draws the
 * rows that show and passes clicks and keys here, so a folder of 10,000s of messages costs one
 * sort and one pass, and scrolling costs a binary search. Portable C99: tests/uitest.c tests it.
 *
 * The columns of the one-line ("single line") arrangement and the dates and sizes as the list
 * writes them are here too, so their fit at 640 pixels is tested natively.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_MLIST_H
#define DISPATCH_MLIST_H

#include "../core/model.h"
#include "../core/thread.h"

/* quick filters (Home > Filter Email, the list's All/Unread tabs) */
enum { ML_FILT_ALL, ML_FILT_UNREAD, ML_FILT_FLAGGED, ML_FILT_ATTACH, ML_FILT_IMPORTANT, ML_FILT_TOME, ML_FILT_CATEGORIZED, ML_FILT_COUNT };

/* rows */
enum { ML_GROUP, ML_MSG, ML_CHILD };
#define ML_F_CONV      1     /* a message row that heads a conversation of more than one */
#define ML_F_EXPANDED  2     /* (a conversation's head, a group) open */
#define ML_F_LASTCHILD 4
typedef struct MlRow {
  unsigned char kind;        /* ML_ */
  unsigned char flags;       /* ML_F_ */
  unsigned short depth;      /* ML_CHILD: how deep it answers (for the indent) */
  int ref;                   /* ML_GROUP: index into groups; else an index into item */
} MlRow;

typedef struct MlGroup {
  DnGroup g;
  int first, count, unread;  /* its rows start at row first; messages (conversations count once) */
  int collapsed;
} MlGroup;

/* a folder's messages handed to the list (search results come from several) */
typedef struct MlSource { DnMsg *msg; int n; u32 folder; } MlSource;
#define ML_MAXSRC 64

typedef struct MlView {
  /* what the list shows: set these, then ml_build() */
  int sort, descending, pinned_first;      /* DN_SORT_; descending is what a date sort usually is */
  int grouped;                             /* headings by the sort's groups */
  int convs;                               /* Show as Conversations */
  int filter;                              /* ML_FILT_ */
  const char *me;                          /* the owner's address(es), ", "-separated, for ML_FILT_TOME */
  int (*keep)(void *ctx, const DnMsg *m, u32 folder);   /* more filtering (the search box), NULL none */
  void *keep_ctx;
  DnTime now; int tzoff, week_start;       /* for the date groups; snoozed messages until then are hidden */
  int h_msg, h_child, h_group;             /* row heights in pixels */
  /* the sources */
  MlSource src[ML_MAXSRC]; int nsrc;
  /* made by ml_build */
  DnMsg **item; int nitem, capitem;        /* the messages kept, sorted */
  int *conv;                               /* per item: its conversation (-1: none) when convs */
  int *cfirst, *cn, ncv;                   /* conversation c's items: cmember[cfirst[c] .. + cn[c]-1], head first */
  int *cmember;
  int *cunread;                            /* per conversation: unread messages in it */
  MlGroup *group; int ngroup, capgroup;
  MlRow *row; int nrow, caprow;
  long *y;                                 /* row r's top; y[nrow] the whole height */
  unsigned char *sel;                      /* per item: selected */
  int focus, anchor;                       /* rows (-1 none) */
  /* conversations open, by their root's hash; groups closed, by kind and argument */
  DnHash *open; int nopen, capopen;
  DnGroup closed[32]; int nclosed;
} MlView;

void ml_init(MlView *v);
void ml_free(MlView *v);
void ml_clear_sources(MlView *v);
int  ml_add_source(MlView *v, DnMsg *msg, int n, u32 folder);   /* 0 if ML_MAXSRC are given already */
/* filter, sort, conversations, groups, rows: DN_OK or DN_ENOMEM. The selection (by message) and the
   focus are kept where those messages still show */
int  ml_build(MlView *v);
int  ml_rows(MlView *v);                   /* only the rows again (a group or conversation opened) */

u32  ml_folder_of(const MlView *v, const DnMsg *m);   /* the folder a message of the sources is in */
DnMsg *ml_row_msg(const MlView *v, int r); /* the message on row r (NULL for a heading) */
int  ml_row_of_msg(const MlView *v, const DnMsg *m);   /* -1 if it doesn't show */

/* places */
long ml_height(const MlView *v);
long ml_row_y(const MlView *v, int r);
int  ml_row_h(const MlView *v, int r);
int  ml_row_at(const MlView *v, long y);   /* -1 past the end */
void ml_visible(const MlView *v, long top, long h, int *first, int *last);   /* rows touching top..top+h-1 */
long ml_scroll_to(const MlView *v, int r, long top, long h);                 /* a new top that shows row r */

/* opening and closing */
int  ml_toggle(MlView *v, int r);          /* a heading or a conversation's head: 1 if something changed */
void ml_expand_all(MlView *v, int open);   /* every group opened (or closed) */
int  ml_is_open_conv(const MlView *v, int c);

/* the selection */
enum { ML_SEL_ONLY, ML_SEL_TOGGLE, ML_SEL_RANGE, ML_SEL_ADDRANGE };
void ml_select(MlView *v, int r, int how);  /* a heading selects its messages */
void ml_select_all(MlView *v);
void ml_select_none(MlView *v);
int  ml_selected(const MlView *v, DnMsg **out, int max);   /* in row order; how many (all if out is NULL) */
int  ml_is_selected(const MlView *v, int r);
/* keys: up, down, page up/down (page rows), home, end, left (close/go to the head), right (open) */
enum { ML_KEY_UP, ML_KEY_DOWN, ML_KEY_PGUP, ML_KEY_PGDN, ML_KEY_HOME, ML_KEY_END, ML_KEY_LEFT, ML_KEY_RIGHT };
int  ml_key(MlView *v, int key, int page, int extend);    /* the new focus row */

/* the one-line arrangement's columns from width pixels: x and width of each (w 0: left out) */
enum { MLC_IMP, MLC_ICON, MLC_ATTACH, MLC_FROM, MLC_SUBJECT, MLC_DATE, MLC_SIZE, MLC_CATS, MLC_FLAG, MLC_N };
typedef struct MlCols { int x[MLC_N], w[MLC_N]; } MlCols;
void ml_columns(int width, long (*textw)(void *ctx, const char *s), void *ctx, MlCols *c);
const char *ml_column_title(int col);      /* English: "From", "Subject" ... ("" for the icon columns) */
int  ml_column_sort(int col);              /* the DN_SORT_ a click on its title asks for, -1 none */

/* the received time as the list shows it: "10:42" today, "Mon 10:42" this week, else the date in
   the language's order ("18/11/2026", "18.11.2026"). Weekdays through tr(). buf >= 32 */
void ml_format_date(DnTime t, DnTime now, int tzoff, int week_start, char *buf);
void ml_format_full_date(DnTime t, int tzoff, char *buf);   /* "Wed 18/11/2026 10:42" (reading pane) */
void ml_format_size(u32 bytes, char *buf); /* "980 B", "12 KB", "1.2 MB" (buf >= 16) */

#endif
