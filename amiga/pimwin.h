/*
 * pimwin.h - the Calendar, People and Tasks windows (pimwin.c): the appointment and meeting window
 * with its Recurrence, Find a Time, Time Zones and Categorize dialogs, Tracking, the contact and
 * contact group window, the task window, the Reminders window, the Address Book (also the
 * composer's), the calendars' list (Show Calendar), and small choosers. Each is a modal dialog in
 * the family's pattern (cs_dialog.c) that fits 640x480; what they show and change are pim.h's forms.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_PIMWIN_H
#define DISPATCH_PIMWIN_H

#include "pim.h"

/* what the appointment window was closed with */
enum { PW_CANCEL, PW_SAVE, PW_SEND, PW_DELETE, PW_ACCEPT, PW_TENTATIVE, PW_DECLINE, PW_PROPOSE, PW_EMAIL };
int  pw_event(PimEventForm *f);                  /* f changed in place unless PW_CANCEL */
int  pw_recurrence(PimRecur *r, DnTime start);   /* 1 if changed */
int  pw_find_time(PimEventForm *f);              /* 1: f's times set to the one picked */
int  pw_zone(char *zone, int cap);               /* 1: a zone picked ("" the computer's) */
int  pw_categories(char *cats, int cap);         /* 1 if changed */
void pw_tracking(u32 id);
int  pw_contact(PimContactForm *f);              /* 1: saved (f changed); also groups */
int  pw_task(PimTaskForm *f);                    /* 1: saved */
/* the reminders due (events, tasks, messages): 1 if something was done to them, 2 if one is to be
   opened (pw_reminder_opened) */
int  pw_reminders(void);
const PimReminder *pw_reminder_opened(void);
/* the Address Book: people picked into To, Cc and Bcc (Latin-1 "a; b" lines, changed in place); 1 if OK */
int  pw_address_book(char *to, char *cc, char *bcc, int cap);
void pw_calendars(void);
void pw_notes(void);                              /* (round 4) Go > Notes: the notes, new, changed, deleted */                         /* Show Calendar: which calendars show, add, delete */
u32  pw_pick_calendar(const char *title, int writable);   /* 0 cancelled */
int  pw_pick_event(const char *title, PimEvent *e, int n); /* the index chosen, -1 */

#endif
