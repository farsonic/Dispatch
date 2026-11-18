/*
 * pim.h - what the Calendar, People and Tasks modules and the composer's address completion ask
 * of the calendar, contacts and tasks core. The pim branch's core (core/calendar.c, contacts.c,
 * tasks.c) implements these; until it is merged, pim_stub.c answers with nothing for the calendar
 * and tasks, and completes addresses from the people the open folders' mail came from and went to.
 * The interface calls nothing else, so joining the two is a matter of replacing pim_stub.c.
 * Strings are UTF-8 and stay valid until the next call of the same function.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_PIM_H
#define DISPATCH_PIM_H

#include "../core/store.h"
#include "../core/compose.h"

/* ---- the calendar */
typedef struct PimEvent {
  u32 id, calendar;
  DnTime start, end;         /* end is exclusive; an all-day event runs from midnight to midnight (local) */
  int allday;
  const char *title, *location;
  u32 rgb;                   /* its category's or calendar's colour, 0 the accent */
  int busy;                  /* 0 free, 1 tentative, 2 busy, 3 out of office */
  int recurring;
} PimEvent;
/* the events (occurrences of recurring ones too) that overlap from..to, in order of start */
int  pim_events(DnStore *s, DnTime from, DnTime to, PimEvent *out, int max);
int  pim_event_add(DnStore *s, const PimEvent *e, u32 *id);       /* DN_ENOTFOUND: no calendar core yet */
int  pim_event_delete(DnStore *s, u32 id);
int  pim_calendars(DnStore *s, const char **names, u32 *ids, int max);

/* ---- contacts */
typedef struct PimContact {
  u32 id;
  const char *name, *email, *phone, *company;
  int favorite;
} PimContact;
/* contacts whose name or address contains filter (case and accents ignored; NULL or "": all), by name */
int  pim_contacts(DnStore *s, const char *filter, PimContact *out, int max);
int  pim_contact_add(DnStore *s, const char *name, const char *email, u32 *id);
int  pim_contact_delete(DnStore *s, u32 id);

/* ---- tasks */
enum { PIM_TASKS_ACTIVE, PIM_TASKS_ALL, PIM_TASKS_COMPLETED, PIM_TASKS_TODAY, PIM_TASKS_OVERDUE };
typedef struct PimTask {
  u32 id;
  const char *title;
  DnTime due;                /* 0: no date */
  int done, importance;      /* DN_IMP_ */
  u32 folder, msg;           /* the flagged message it came from, 0 none */
} PimTask;
int  pim_tasks(DnStore *s, int filter, PimTask *out, int max);
int  pim_task_add(DnStore *s, const char *title, DnTime due, u32 *id);
int  pim_task_done(DnStore *s, u32 id, int done);
int  pim_task_delete(DnStore *s, u32 id);

/* ---- what the core needs to be told: the user's zone (minutes east of UTC; the Amiga knows only
   the offset), and the end (everything saved and freed) */
void pim_set_zone(int minutes);
void pim_close(void);

/* ---- reminders due between from and to (the Reminders Window), and dismissing them all up to then */
typedef struct PimReminder { const char *title; DnTime when, start; } PimReminder;
int  pim_reminders(DnStore *s, DnTime from, DnTime to, PimReminder *out, int max);
void pim_reminders_dismiss(DnStore *s, DnTime upto);

/* ---- a meeting invitation in a message: what it is, and answering it (Accept 0, Tentative 1,
   Decline 2: the answer mailed to the organizer through the account's Outbox, the meeting put in
   (or taken out of) the calendar) */
typedef struct PimInvite { int method; char title[160]; DnTime start, end; char organizer[160]; int me; } PimInvite;
int  pim_invite(DnStore *s, const char *raw, size_t n, PimInvite *out);   /* DN_ENOTFOUND: no invitation */
int  pim_invite_respond(DnStore *s, u32 account, const char *raw, size_t n, int answer, char *err, int cap);

/* ---- a flagged message as a task (Add to Tasks) */
int  pim_task_from_message(DnStore *s, DnFolder *f, u32 msg);

/* ---- after sending: the people written to counted, for completion */
void pim_note_sent(DnStore *s, const DnCompose *c);
/* Check Names: text (a name or part of one) to addresses; DN_OK one person (or list), DN_ENOTFOUND
   none, DN_EINVAL several */
int  pim_resolve(DnStore *s, const char *text, DnAddrList *out);

/* ---- address completion (To, Cc, Bcc as one types): "Name <address>" lines (UTF-8) for prefix,
   the people one writes to most first; how many (at most max, each < 128 bytes) */
int  pim_complete(DnStore *s, const char *prefix, char (*out)[128], int max);
/* the stub's source: messages it may learn addresses from (the interface hands over each folder it
   loads); the pim core keeps its own list instead and ignores this */
void pim_learn_folder(DnStore *s, const DnFolder *f);

#endif
