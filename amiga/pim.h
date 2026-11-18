/*
 * pim.h - what the Calendar, People and Tasks modules, their editors and the composer's address
 * completion ask of the calendar, contacts and tasks core (core/calendar.c, contacts.c, tasks.c,
 * itip.c), implemented by pim_core.c. The interface calls nothing else of the pim core, apart
 * from calendar.h's views (dn_view_days, dn_view_step) and layouts (DnLayout, which pim_layout_*
 * fill from the last pim_events). tests/pim_stub.c is an empty stand-in for the tests of the
 * interface's other parts; tests/pimuitest.c tests pim_core.c itself.
 * Strings are UTF-8 and stay valid until the next call of the same function. A form's strings
 * are its own (char arrays); "day" values are days since 1970 in the user's zone, PIM_NODAY none.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_PIM_H
#define DISPATCH_PIM_H

#include "../core/store.h"
#include "../core/compose.h"
#include "../core/calendar.h"

#define PIM_NODAY (-100000L)

/* ---- the calendar */
typedef struct PimEvent {
  u32 id, calendar;
  DnTime start, end;         /* end is exclusive; an all-day event runs from midnight to midnight (local) */
  int allday;
  const char *title, *location;
  u32 rgb;                   /* its calendar's colour, 0 the accent */
  int busy;                  /* PIM_BUSY_ */
  int recurring;             /* one of a series (start names the occurrence) */
  int meeting;               /* it has attendees */
  int organizer;             /* a meeting I organize (or an appointment); 0: someone else's meeting */
  int response;              /* my answer to someone else's meeting: DN_PS_ (needs action, accepted ...) */
  int cancelled, readonly, isprivate, reminder;
} PimEvent;
enum { PIM_BUSY_FREE, PIM_BUSY_TENTATIVE, PIM_BUSY_BUSY, PIM_BUSY_OOF, PIM_BUSY_ELSEWHERE };
/* the events (occurrences of recurring ones too) of the visible calendars (cal 0) or of calendar
   cal alone that overlap from..to, in order of start */
int  pim_events(DnStore *s, DnTime from, DnTime to, PimEvent *out, int max);
int  pim_events_cal(DnStore *s, u32 cal, DnTime from, DnTime to, PimEvent *out, int max);
/* the layouts of the last pim_events (its indices are the events'): day views and month */
int  pim_layout_days(const long *days, int ndays, DnLayout *out);
int  pim_layout_month(const long *days, int weeks, int lanes, DnLayout *out);
int  pim_event_add(DnStore *s, const PimEvent *e, u32 *id);
int  pim_event_delete(DnStore *s, u32 id);
int  pim_calendars(DnStore *s, const char **names, u32 *ids, int max);

/* ---- an appointment or meeting as its window shows it */
enum { PIM_RECUR_NONE, PIM_RECUR_DAILY, PIM_RECUR_WEEKDAYS, PIM_RECUR_WEEKLY, PIM_RECUR_MONTHLY, PIM_RECUR_MONTHLY_NTH,
       PIM_RECUR_YEARLY, PIM_RECUR_OTHER, PIM_RECUR_N };
typedef struct PimRecur {
  int kind;                  /* PIM_RECUR_ (OTHER: a rule the window can't show, kept as it is) */
  int interval;              /* every n days, weeks, months, years (1) */
  long count;                /* ends after n times, 0 not */
  long until;                /* ends on that day, PIM_NODAY not */
  u32 weekdays;              /* WEEKLY: bit 0 Sunday ... (0: the start's) */
  char rule[160];            /* the RRULE as it is (OTHER) */
} PimRecur;
typedef struct PimEventForm {
  u32 id, calendar;          /* id 0: a new one */
  DnTime occ;                /* one occurrence of a series being changed: its start; 0 the series or a single one */
  char title[160], location[160], categories[200], notes[1000];
  char attendees[1000];      /* "Ada <ada@example.org>; bob@example.net" (UTF-8) */
  char zone[48];             /* the time zone its times are given in: "" the computer's, else an IANA name */
  DnTime start, end;         /* instants; all day: the first day's and the day after the last's midnight (local) */
  int allday;
  PimRecur recur;
  int busy;                  /* PIM_BUSY_ */
  int reminder;              /* minutes before the start, -1 none */
  int isprivate, importance; /* DN_IMP_ */
  int organizer;             /* 1: mine (I may change it, invite, cancel); 0: someone else's meeting */
  int response;              /* (someone else's meeting) my answer, DN_PS_ */
  int readonly;              /* its calendar is opened from a file or subscribed: copy it to change it */
  int recurring;             /* (read) the item is a series */
  int sent;                  /* (read) its invitations went out (SEQUENCE > 0 or attendees answered) */
} PimEventForm;
/* a new one: from start an hour (all day: that whole day), the default calendar, 15 minutes' reminder */
void pim_event_form(PimEventForm *f, DnTime start, int allday);
/* an event into f: occ the occurrence's start (0: the series); series 1: the series even when
   occ is given (Edit Series) */
int  pim_event_get(DnStore *s, u32 id, DnTime occ, int series, PimEventForm *f);
/* f saved (a new one added, or the series changed, or with f->occ set that occurrence only);
   *id its id (the occurrence's exception has an id of its own) */
int  pim_event_save(DnStore *s, PimEventForm *f, u32 *id);
/* deleted: occ 0 the whole series (or the event), else that occurrence only */
int  pim_event_remove(DnStore *s, u32 id, DnTime occ);
/* Move: the event (occ: that occurrence) to start at start, as long as before */
int  pim_event_move(DnStore *s, u32 id, DnTime occ, DnTime start);
/* Copy to My Calendar: into calendar to (0: the first writable one); *nid */
int  pim_event_copy(DnStore *s, u32 id, u32 to, u32 *nid);
/* the event as an .ics (Save as iCalendar, Forward's attachment) */
int  pim_event_ics(DnStore *s, u32 id, DnBuf *out);
/* the text of a recurrence ("Every week on Monday, Wednesday, until 2026-12-31"; English, the
   front end translating the words through tr()) */
void pim_recur_text(const PimRecur *r, DnTime start, char *out, int cap);   /* (Latin-1: for showing) */
/* a zone by name for the editor's list: the count, and the i-th's name */
int  pim_zone_count(void);
const char *pim_zone_name(int i);
int  pim_zone_find(const char *name);       /* its index, -1 */
/* a wall clock (day, minutes since midnight) in zone name ("": the computer's) as an instant, and back */
DnTime pim_zone_time(const char *name, long day, int minutes);
void pim_zone_split(const char *name, DnTime t, long *day, int *minutes);

/* ---- meetings: mail about one (into c, initialised by the caller; from = the account's) */
enum { PIM_MAIL_INVITE, PIM_MAIL_CANCEL, PIM_MAIL_FORWARD, PIM_MAIL_CONTACT, PIM_MAIL_ORGANIZER };
/* INVITE: the meeting's invitation (REQUEST) to its attendees, made ORGANIZER = me (the account's
   address), SEQUENCE kept up; CANCEL: its cancellation (and it is marked cancelled); FORWARD: a
   message with the .ics attached; CONTACT: an empty message to the attendees (Contact Attendees);
   ORGANIZER: to the organizer of someone else's meeting (Respond with Email) */
int  pim_event_mail(DnStore *s, u32 account, u32 id, int what, DnCompose *c);
int  pim_mail_send(DnStore *s, u32 account, DnCompose *c);   /* an invitation or reply into the Outbox */
typedef struct PimAttendee { char name[100], addr[120]; int role, response; } PimAttendee;   /* DN_ROLE_, DN_PS_ */
int  pim_event_attendees(DnStore *s, u32 id, PimAttendee *out, int max);   /* Tracking */
/* answering someone else's meeting in the calendar: 0 accept, 1 tentative, 2 decline, 3 propose
   new_start..new_end (with a tentative answer, METHOD:COUNTER); the reply goes to the Outbox (a
   local account: only the calendar changes) */
int  pim_event_respond(DnStore *s, u32 account, u32 id, int answer, DnTime new_start, DnTime new_end, const char *comment, char *err, int cap);
/* Find a Time: starts from day on for days days where a meeting of f's length is free for me and
   the attendees whose free/busy time is known (VFREEBUSY items in any calendar); who gets the
   names of the people whose time was known ("" none). How many (at most max) */
/* VFREEBUSY items of a file kept (an attendee's newest replacing what was known); how many */
int  pim_freebusy_add(DnStore *s, const char *ics, size_t n);
int  pim_find_time(DnStore *s, const PimEventForm *f, long day, int days, DnTime *out, int max, char *who, int cap);

/* ---- the calendars */
typedef struct PimCal { u32 id; const char *name; u32 rgb; int visible, readonly, kind; const char *source; } PimCal;
int  pim_calendar_list(DnStore *s, int kind, PimCal *out, int max);   /* kind DN_CAL_ */
int  pim_calendar_add(DnStore *s, const char *name, u32 *id);
int  pim_calendar_remove(DnStore *s, u32 id);        /* DN_EINVAL: the last one of events */
int  pim_calendar_show(DnStore *s, u32 id, int visible);
/* Open Calendar (source NULL) or Internet Calendars (source: its https address): a read-only calendar */
int  pim_calendar_open(DnStore *s, const char *name, const char *ics, size_t n, const char *source, u32 *id);
int  pim_calendar_refresh(DnStore *s, u32 id, const char *ics, size_t n);    /* a subscription's new copy */
/* Save Calendar, Email Calendar: calendar id (0 the default) as iCalendar, from < to: only then */
int  pim_calendar_export(DnStore *s, u32 id, DnTime from, DnTime to, DnBuf *out);
int  pim_calendar_import(DnStore *s, u32 id, const char *ics, size_t n, int *added, int *updated);
/* Search Calendar: events holding every word of q (their next or last occurrence's time) */
int  pim_calendar_search(DnStore *s, const char *q, PimEvent *out, int max);
/* is it an https address Dispatch may fetch (host and path into the buffers)? */
int  pim_url_split(const char *url, char *host, int hcap, char *path, int pcap);

/* ---- contacts */
typedef struct PimContact {
  u32 id;
  const char *name, *email, *phone, *company;
  int favorite, group;
} PimContact;
/* contacts whose name or address contains filter (case and accents ignored; NULL or "": all):
   the favourites first, then by name */
int  pim_contacts(DnStore *s, const char *filter, PimContact *out, int max);
int  pim_contact_add(DnStore *s, const char *name, const char *email, u32 *id);
int  pim_contact_delete(DnStore *s, u32 id);
typedef struct PimContactForm {
  u32 id;                    /* 0 a new one */
  int group;                 /* a contact group (list): name and members only */
  char name[120], company[120], jobtitle[120], email[3][120], phone[4][48];   /* phones: work, home, mobile, fax */
  char address[240], web[160], notes[1000], categories[200];
  char members[1000];        /* a group's: "Name <addr>; addr ..." */
  int favorite;
  long birthday;             /* a day, PIM_NODAY none */
} PimContactForm;
void pim_contact_form(PimContactForm *f, int group);
int  pim_contact_get(DnStore *s, u32 id, PimContactForm *f);
int  pim_contact_save(DnStore *s, PimContactForm *f, u32 *id);
int  pim_contact_favorite(DnStore *s, u32 id, int on);
int  pim_contact_vcard(DnStore *s, u32 id, DnBuf *out);         /* Forward Contact (vCard 3.0) */
int  pim_contact_addresses(DnStore *s, u32 id, DnAddrList *out); /* a group expanded */
/* Merge Duplicates: pairs of contacts sharing an address or a name (keep[i], drop[i]); merged */
int  pim_duplicates(DnStore *s, u32 *keep, u32 *drop, int max);
int  pim_contact_merge(DnStore *s, u32 keep, u32 drop);
int  pim_contacts_export(DnStore *s, DnBuf *out);               /* every address book, vCard 3.0 */
int  pim_contacts_import(DnStore *s, const char *vcf, size_t n, int *added, int *updated);

/* ---- tasks */
enum { PIM_TASKS_ACTIVE, PIM_TASKS_ALL, PIM_TASKS_COMPLETED, PIM_TASKS_TODAY, PIM_TASKS_OVERDUE };
typedef struct PimTask {
  u32 id;
  const char *title;
  DnTime due;                /* 0: no date */
  int done, importance;      /* DN_IMP_ */
  u32 folder, msg;           /* the flagged message it came from, 0 none */
  int recurring, group;      /* a series; its Outlook group (DN_TG_) */
  DnTime remind;             /* (round 4) its reminder (shown in the list), 0 none */
} PimTask;
int  pim_tasks(DnStore *s, int filter, PimTask *out, int max);
int  pim_task_add(DnStore *s, const char *title, DnTime due, u32 *id);
int  pim_task_done(DnStore *s, u32 id, int done);
int  pim_task_delete(DnStore *s, u32 id);
enum { PIM_TS_NOT_STARTED, PIM_TS_IN_PROGRESS, PIM_TS_COMPLETED, PIM_TS_DEFERRED };
typedef struct PimTaskForm {
  u32 id;
  char title[160], notes[1000], categories[200];
  long start, due;           /* days, PIM_NODAY none */
  int status, percent, importance;   /* PIM_TS_, 0-100, DN_IMP_ */
  DnTime remind;             /* a reminder then, 0 none */
  PimRecur recur;
  int frommsg;               /* (read) it stands for a flagged message */
} PimTaskForm;
void pim_task_form(PimTaskForm *f);
int  pim_task_get(DnStore *s, u32 id, PimTaskForm *f);
int  pim_task_save(DnStore *s, PimTaskForm *f, u32 *id);
/* Follow Up: DN_FOLLOW_ (custom: due that day) */
int  pim_task_follow(DnStore *s, u32 id, int when, long custom_due);
/* Send Status Report: c's subject and text (the report, its labels in the user's language) */
int  pim_task_report(DnStore *s, u32 id, DnCompose *c);
int  pim_task_message(DnStore *s, u32 id, u32 *folder, u32 *msg);   /* the flagged message it stands for */

/* ---- (round 4) notes: the Notes window (Go > Notes) */
typedef struct PimNote { u32 id; const char *title, *text; DnTime modified; } PimNote;
int  pim_notes(DnStore *s, PimNote *out, int max);               /* newest change first */
int  pim_note_save(DnStore *s, u32 id, const char *text, u32 *out);   /* id 0: a new one */
int  pim_note_delete(DnStore *s, u32 id);

/* ---- what the core needs to be told: the user's zone (minutes east of UTC; the Amiga knows only
   the offset), and the end (everything saved and freed) */
void pim_set_zone(int minutes);
void pim_close(void);
/* (round 4) the calendars and address books themselves, for CalDAV/CardDAV (proto_ui.c): 0 if
   they can't be opened; the views are shown again afterwards (pc_refresh_all) */
struct DnPeople;
int  pim_dav_sets(DnStore *s, DnCalSet **cals, struct DnPeople **ppl);
/* is this calendar (book 0) or address book (book 1), by its collection id, kept in step with a server? */
int  pim_dav_synced(DnStore *s, int book, u32 id);

/* ---- reminders: of events and tasks (the core's alarms) and of flagged messages with a reminder
   (MF_REMINDER at their due time) */
enum { PIM_REM_EVENT, PIM_REM_TASK, PIM_REM_MAIL };
typedef struct PimReminder {
  const char *title; DnTime when, start;
  int kind;                  /* PIM_REM_ */
  u32 id, cal;               /* the event or task and its calendar */
  u32 folder, msg;           /* the message */
  const char *location;
} PimReminder;
/* due in (from, to] (events and tasks, not dismissed), by when */
int  pim_reminders(DnStore *s, DnTime from, DnTime to, PimReminder *out, int max);
/* the messages of the folders loaded whose reminder is due by to */
int  pim_mail_reminders(DnStore *s, DnTime to, PimReminder *out, int max);
void pim_reminders_dismiss(DnStore *s, DnTime upto);
/* one dismissed (events and tasks: up to now) or snoozed until then; a message's is the caller's
   to change (mailcmd's journal), these return DN_EINVAL for one */
int  pim_reminder_dismiss(DnStore *s, const PimReminder *r, DnTime now);
int  pim_reminder_snooze(DnStore *s, const PimReminder *r, DnTime until);

/* ---- a meeting invitation in a message: what it is, and answering it (Accept 0, Tentative 1,
   Decline 2, Propose New Time 3 (new_start..new_end): the answer mailed to the organizer through
   the account's Outbox, the meeting put in (or taken out of) the calendar) */
typedef struct PimInvite {
  int method; char title[160]; DnTime start, end; char organizer[160]; int me; char org_addr[160], location[160];
  int incal;                 /* (a request) the meeting is in the calendar already */
  int partstat;              /* a request: my answer in the calendar's copy; a reply: the answer it carries (DN_PS_) */
  char attendee[160];        /* a reply: who answered */
} PimInvite;
int  pim_invite(DnStore *s, const char *raw, size_t n, PimInvite *out);   /* DN_ENOTFOUND: no invitation */
int  pim_invite_respond(DnStore *s, u32 account, const char *raw, size_t n, int answer, char *err, int cap);
int  pim_invite_respond_ex(DnStore *s, u32 account, const char *raw, size_t n, int answer, DnTime new_start, DnTime new_end,
                           const char *comment, char *err, int cap);
/* a REPLY or CANCEL in a message applied to the calendar (the organizer's copy); *what DN_ITIP_ */
int  pim_invite_apply(DnStore *s, const char *raw, size_t n, int *what);
/* Reply with Meeting: a new meeting form with the message's subject and its people as attendees */
int  pim_meeting_from_message(DnStore *s, const char *raw, size_t n, PimEventForm *f);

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
