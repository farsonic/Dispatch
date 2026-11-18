/*
 * thread.h - conversations and the message list's order: messages joined into conversations by
 * Message-ID, In-Reply-To and References (a reply missing those joins by its subject when it
 * starts with RE:/FW: and the rest matches), sorting by any column, and Outlook's groups (Today,
 * Yesterday, the days of this week, Last Week, Two Weeks Ago, Three Weeks Ago, Last Month, Older;
 * by sender, importance, flag, size, attachments ...).
 *
 * Group labels are English (dn_group_label); the front end shows them through tr().
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_THREAD_H
#define DN_THREAD_H

#include "model.h"

typedef struct DnConv {
  int first, n;               /* its messages: order[first .. first+n-1], oldest first */
  DnTime latest;              /* when the newest of them came */
  int unread, flagged, attach;
} DnConv;

typedef struct DnThreads {
  int *conv;                  /* per message (as given): its conversation */
  int *depth;                 /* per message: how deep it answers within its conversation (0 for the first) */
  int *order;                 /* message indexes, conversation by conversation */
  DnConv *c; int nconv;       /* newest conversation first */
} DnThreads;

/* msgs[0..n-1] (from one folder or several); subject_merge: join replies without references by subject */
int  dn_thread(DnMsg *const *msgs, int n, int subject_merge, DnThreads *out);
void dn_threads_free(DnThreads *t);

/* ---- sorting */
enum { DN_SORT_DATE, DN_SORT_SENT, DN_SORT_FROM, DN_SORT_TO, DN_SORT_SUBJECT, DN_SORT_SIZE, DN_SORT_IMPORTANCE,
       DN_SORT_FLAG, DN_SORT_CATEGORY, DN_SORT_ATTACH, DN_SORT_READ, DN_SORT_COUNT };
/* v sorted by key (received date for DN_SORT_DATE); ties by date then id; pinned ones first if asked */
void dn_sort(DnMsg **v, int n, int key, int descending, int pinned_first);

/* ---- groups */
enum { DN_GRP_NONE, DN_GRP_PINNED, DN_GRP_FUTURE, DN_GRP_TODAY, DN_GRP_YESTERDAY, DN_GRP_WEEKDAY, DN_GRP_LAST_WEEK,
       DN_GRP_TWO_WEEKS, DN_GRP_THREE_WEEKS, DN_GRP_LAST_MONTH, DN_GRP_OLDER,
       DN_GRP_TEXT,           /* sender, recipient or subject: label is the text */
       DN_GRP_HIGH, DN_GRP_NORMAL, DN_GRP_LOW, DN_GRP_FLAGGED, DN_GRP_COMPLETED, DN_GRP_NOFLAG,
       DN_GRP_TINY, DN_GRP_SMALL, DN_GRP_MEDIUM, DN_GRP_LARGE, DN_GRP_VERYLARGE, DN_GRP_HUGE,
       DN_GRP_WITH_ATTACH, DN_GRP_NO_ATTACH, DN_GRP_READ, DN_GRP_UNREAD, DN_GRP_CATEGORY, DN_GRP_NOCATEGORY };
typedef struct DnGroup { int kind; int arg; const char *text; } DnGroup;   /* arg: weekday 0-6, category index */
/* the group m falls in when the list is sorted by key; now and tzoff for the date groups */
void dn_group_of(const DnMsg *m, int key, int pinned_first, DnTime now, int tzoff, int week_start, DnGroup *g);
int  dn_group_same(const DnGroup *a, const DnGroup *b);
const char *dn_group_label(const DnGroup *g);   /* "Today", "Two Weeks Ago", "Monday", a sender ... (English) */

#endif
