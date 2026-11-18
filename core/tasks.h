/*
 * tasks.h - Tasks (to-dos), Notes and the Journal, kept as VTODO and VJOURNAL items in the
 * collections of calendar.h (task lists, notes, journal).
 *
 * To-dos have start and due dates, importance, a percentage and completion, recurrence (marking a
 * recurring to-do complete keeps a completed copy and moves the series to its next date, as
 * Outlook does), reminders, categories, and may stand for a flagged message (MailCraft's link:
 * X-DISPATCH-MESSAGE holds the Message-ID; completing the to-do completes the message's flag).
 * The Follow Up dates (Today, Tomorrow, This Week, Next Week, No Date, Custom) are Outlook's.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_TASKS_H
#define DN_TASKS_H

#include "calendar.h"

/* ---- to-dos */
DnItem *dn_task_new(DnCalSet *set, DnCal *list, const char *title, DnTime now);   /* list NULL: the default */
enum { DN_FOLLOW_TODAY, DN_FOLLOW_TOMORROW, DN_FOLLOW_THIS_WEEK, DN_FOLLOW_NEXT_WEEK, DN_FOLLOW_NO_DATE, DN_FOLLOW_CUSTOM };
/* start and due dates as Outlook's Follow Up sets them (days in the view zone; custom: the days
   given, -100000 for none). Today/Tomorrow: both that day. This Week: due the last workday of this
   week, start two days from today but not after it. Next Week: the first and last workdays of next week */
int  dn_task_follow_up(DnCalSet *set, DnCal *c, DnItem *t, int when, long custom_start, long custom_due,
                       DnTime now, int week_start, u32 workdays);
/* complete: STATUS COMPLETED, 100%, COMPLETED now. A recurring one: a completed copy is made
   (returned in *done if done is given) and the series moves to its next date (ends if none) */
int  dn_task_complete(DnCalSet *set, DnCal *c, DnItem *t, DnTime now, DnItem **done);
int  dn_task_uncomplete(DnCalSet *set, DnCal *c, DnItem *t, DnTime now);
int  dn_task_done(const DnItem *t);
/* the due instant (the end of its due day for a date), 0 if no due date */
DnTime dn_task_due(const DnItem *t, const DnZone *view);

/* Outlook's groups of the To-Do list */
enum { DN_TG_OVERDUE, DN_TG_TODAY, DN_TG_TOMORROW, DN_TG_THIS_WEEK, DN_TG_NEXT_WEEK, DN_TG_LATER, DN_TG_NODATE, DN_TG_COMPLETED };
int  dn_task_group(const DnItem *t, DnTime now, const DnZone *view, int week_start);
const char *dn_task_group_label(int g);       /* English ("Overdue" ...): the front end translates */

/* Filter Tasks */
enum { DN_TF_ACTIVE, DN_TF_ALL, DN_TF_COMPLETED, DN_TF_OVERDUE, DN_TF_TODAY, DN_TF_NEXT7, DN_TF_NODATE, DN_TF_HIGH, DN_TF_FLAGGED };
/* the to-dos of list (NULL: every task list) that the filter lets through, sorted: due date (none
   last), high importance first, then title */
int  dn_tasks_list(const DnCalSet *set, const DnCal *list, int filter, DnTime now, DnHit **out, int *n);

/* Send Status Report: the text of one (English labels; the front end translates them) */
int  dn_task_status_report(const DnItem *t, const DnZone *view, DnBuf *out);
const char *dn_task_status_label(const DnItem *t);   /* "Not Started", "In Progress", "Completed", "Waiting on someone else", "Deferred" */

/* ---- flagged messages: Add to Tasks makes a to-do from a message (its subject, the message's
   due date or today, the message flagged and its due set); the to-do finds its message again by
   Message-ID; completing or reopening the to-do does the same to the message's flag */
int  dn_task_from_message(DnCalSet *set, DnCal *list, DnStore *s, DnFolder *f, u32 msg, DnTime now, DnItem **out);
int  dn_task_message(DnStore *s, const DnItem *t, DnFolder **f, u32 *msg);   /* DN_ENOTFOUND */
int  dn_task_sync_message(DnStore *s, const DnItem *t);   /* the message's MF_COMPLETE as the to-do is */
/* the to-do standing for a message (by its Message-ID), NULL if none */
DnItem *dn_task_for_message(const DnCalSet *set, const char *msgid, DnCal **in);

/* ---- notes (VJOURNAL in a notes collection): the text, its first line as SUMMARY, a colour */
DnItem *dn_note_new(DnCalSet *set, DnCal *c, const char *text, const char *color, DnTime now);
int  dn_note_set_text(DnCalSet *set, DnCal *c, DnItem *note, const char *text, DnTime now);
int  dn_notes_list(const DnCalSet *set, DnHit **out, int *n);   /* newest change first */

/* ---- the journal (VJOURNAL in a journal collection): what was done, when, for how long, with whom */
DnItem *dn_journal_new(DnCalSet *set, DnCal *c, const char *subject, const char *activity, DnTime start,
                       long minutes, const char *text, DnTime now);
int  dn_journal_list(const DnCalSet *set, DnTime from, DnTime to, DnHit **out, int *n);   /* by start */

#endif
