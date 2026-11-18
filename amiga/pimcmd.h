/*
 * pimcmd.h - the Calendar, People and Tasks commands (pimcmd.c), called by main.c's dp_command and
 * state() before their own; the reminders' timer (an input handler on the application).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_PIMCMD_H
#define DISPATCH_PIMCMD_H

#include "cs_amiga.h"

int  pc_command(ULONG id, LONG value);      /* 1 if it was one of these */
int  pc_state(ULONG id, int *en, int *ck);  /* 1 if it is one of these (en, ck set) */
void pc_init(void);                         /* after the window opened: the timer */
void pc_exit(void);
void pc_tick(void);
void pc_refresh_all(void);                   /* (round 4) the calendar, people and tasks shown again (after CalDAV/CardDAV) */                         /* reminders that came due shown */

#endif
