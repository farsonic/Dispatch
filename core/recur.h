/*
 * recur.h - wall-clock times, time zones and recurrence rules for the calendar and tasks.
 *
 * A DnWall is a time as a clock on the wall shows it: a day (days since 1970-01-01, negative
 * before) and the seconds into it. It carries no zone: an iCalendar time with a TZID, a floating
 * time and a date are all walls, turned into instants (DnTime, UTC) through a DnZone when needed.
 *
 * Zones: the Amiga has no time zone database, so Dispatch carries one (core/tzdata.c, made by
 * tools/mktz.py from Python's zoneinfo): for every IANA zone and link its standard and daylight
 * offsets and the current rules for changing between them ("the last Sunday of March at 02:00"),
 * plus Windows' names for zones (what Outlook writes as TZID). Only the rules in force now are
 * kept, so a time years before a zone's rules last changed can be an hour out; a VTIMEZONE in a
 * file is read into a DnZone of its own (its latest observances). Times the clocks skip (the hour
 * they go forward) are read with the offset before the change, times they show twice with the
 * first, as RFC 5545 3.3.5 says.
 *
 * Recurrence (RFC 5545 3.3.10): every part of RRULE (FREQ from SECONDLY to YEARLY, INTERVAL,
 * COUNT, UNTIL, BYSECOND/MINUTE/HOUR, BYDAY with ordinals, BYMONTHDAY, BYYEARDAY, BYWEEKNO,
 * BYMONTH, BYSETPOS, WKST), expanded as python-dateutil does (tests/recur_cases.h holds its
 * answers): a period at a time (a year, month, week, day ...), its days filtered by the BY parts,
 * times from BYHOUR/BYMINUTE/BYSECOND (else the start's), BYSETPOS over the period's set. Bounded:
 * a rule that can never match (February 30th) stops after the year 2200 or a work budget.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_RECUR_H
#define DN_RECUR_H

#include "dn.h"

typedef signed char s8;

typedef struct DnWall { long day; s32 sec; } DnWall;   /* sec 0..86399 once normalised */

int    dn_wall_cmp(DnWall a, DnWall b);
DnWall dn_wall_make(int y, int mo, int d, int h, int mi, int s);
DnWall dn_wall_add(DnWall w, long secs);               /* normalised */
long   dn_wall_diff(DnWall a, DnWall b);               /* a - b in seconds (fits for 60 years) */
int    dn_wday(long day);                              /* 0 Sunday ... 6 Saturday */

/* ---- time zones */
typedef struct DnZoneRule {
  s8 month;                   /* 1-12; 0: no change (no daylight time) */
  s8 wday;                    /* 0 Sunday ... 6 */
  s8 mday;                    /* the first wday on or after this day of the month; -1: the last wday */
  s32 at;                     /* when, in seconds of the wall clock before the change */
} DnZoneRule;
typedef struct DnZone {
  const char *name;           /* IANA name ("Europe/Berlin"), or a VTIMEZONE's TZID */
  s16 std, dst;               /* offsets in minutes east of UTC (dst == std: none) */
  DnZoneRule to_dst, to_std;
} DnZone;

/* (tzdata.c) */
typedef struct DnTzAlias { const char *name; int zone; } DnTzAlias;

const DnZone *dn_zone_utc(void);
/* a built-in zone by name, case ignored: IANA names and links ("Asia/Calcutta"), Windows' names
   ("W. Europe Standard Time"), the IANA name at the end of a longer TZID
   ("/mozilla.org/20050126_1/Europe/Berlin"), "UTC"/"GMT"/"Z"; NULL if none */
const DnZone *dn_zone_find(const char *name);
int  dn_zone_count(void);                         /* the built-in zones, for a list to choose from */
const DnZone *dn_zone_at(int i);                  /* in name order; links included */
int  dn_zone_has_dst(const DnZone *z);
int  dn_zone_offset(const DnZone *z, DnTime t);   /* minutes east at instant t */
DnTime dn_zone_to_utc(const DnZone *z, DnWall w); /* 0 if out of DnTime's range */
DnWall dn_zone_wall(const DnZone *z, DnTime t);
/* the day a rule changes the clocks in year y */
long dn_zone_rule_day(const DnZoneRule *r, int y);
/* a fixed-offset zone made into z (name kept as given, e.g. "UTC+05:30") */
void dn_zone_fixed(DnZone *z, const char *name, int minutes);
/* a zone a file defines (a VTIMEZONE), kept for as long as the program runs so that the events
   using it can point at it: the built-in zone when one of that name has the same rules, else a
   copy (the same copy for the same name and rules). At most 256 copies; past that, or when
   memory runs out, the built-in zone of that name or one with the same offsets. Never NULL */
const DnZone *dn_zone_intern(const DnZone *z);
int  dn_zone_same(const DnZone *a, const DnZone *b);   /* same offsets and rules */
void dn_zones_release(void);                           /* frees the copies (at the end) */

/* ---- recurrence rules */
enum { DN_FREQ_NONE, DN_FREQ_SECONDLY, DN_FREQ_MINUTELY, DN_FREQ_HOURLY, DN_FREQ_DAILY,
       DN_FREQ_WEEKLY, DN_FREQ_MONTHLY, DN_FREQ_YEARLY };
#define DN_RR_MAXLIST 64
typedef struct DnByDay { s8 nth; s8 wday; } DnByDay;     /* nth 0: every one; -1 the last ... */
typedef struct DnRRule {
  int freq;                   /* DN_FREQ_ */
  int interval;               /* >= 1 */
  long count;                 /* 0: no COUNT */
  int has_until;
  DnWall until;               /* as written (UTC's wall when until_utc) */
  int until_utc, until_date;  /* UNTIL was a UTC time / a date */
  int wkst;                   /* week start, 0 Sunday ... (Monday by default) */
  u32 bysecond[2];            /* bits 0-60 */
  u32 byminute[2];            /* bits 0-59 */
  u32 byhour;                 /* bits 0-23 */
  u32 bymonth;                /* bits 1-12 */
  u32 bymday_pos, bymday_neg; /* BYMONTHDAY: bit d for d / for -d (1-31) */
  s16 byyday[DN_RR_MAXLIST]; int nbyyday;   /* -366..366 */
  s8  byweekno[DN_RR_MAXLIST]; int nbyweekno; /* -53..53 */
  DnByDay byday[DN_RR_MAXLIST]; int nbyday;
  s16 bysetpos[DN_RR_MAXLIST]; int nbysetpos;
} DnRRule;

/* iCalendar's basic forms "20261118", "20261118T093000", "20261118T093000Z" (also with - and :,
   and without seconds); *flags gets DN_WP_DATE and/or DN_WP_UTC. DN_EFORMAT if it isn't one */
enum { DN_WP_DATE = 1, DN_WP_UTC = 2 };
int  dn_wall_parse(const char *s, DnWall *w, int *flags);
void dn_wall_format(DnWall w, int flags, char *buf);   /* buf: at least 20 bytes */

void dn_rrule_init(DnRRule *r);
/* "FREQ=MONTHLY;BYDAY=-1FR" (an "RRULE:" in front is allowed); DN_EFORMAT for a rule without a
   FREQ or with a value out of range; unknown parts are ignored */
int  dn_rrule_parse(const char *s, DnRRule *r);
int  dn_rrule_format(const DnRRule *r, DnBuf *out);   /* the RRULE value (no "RRULE:") */
const char *dn_wday_code(int wday);                    /* "SU" ... */

/* stepping through the times a rule gives, in order, from start (which is the first only if it
   matches the rule, as dateutil has it; calendar.c adds it to an event's set) */
typedef struct DnRecur {
  DnRRule rr;                 /* the rule with the parts dateutil fills from the start */
  DnWall start;
  const DnZone *zone;         /* for a UTC UNTIL beside a zoned start; NULL: walls are UTC */
  long day;                   /* current period: its first day (DAILY ... YEARLY) */
  DnWall cur;                 /* or its time (HOURLY, MINUTELY, SECONDLY) */
  int py, pm;                 /* its year and month (MONTHLY, YEARLY) */
  DnWall min; int has_min;    /* nothing before this is given (dn_recur_skip) */
  DnWall *set; int nset, iset, capset;
  long *days; int ndays, capdays;
  long left;                  /* COUNT left; -1 none */
  long budget;                /* periods left to look at */
  int done;
  int err;                    /* DN_ENOMEM / DN_ELIMIT when it stopped for that */
} DnRecur;
void dn_recur_init(DnRecur *it, const DnRRule *r, DnWall start, const DnZone *zone);
/* DN_OK with *w the next time; DN_ENOTFOUND when there are no more */
int  dn_recur_next(DnRecur *it, DnWall *w);
/* move ahead so that the next time given is the first at or after from (whole periods are
   jumped when there is no COUNT; with one they are stepped through) */
void dn_recur_skip(DnRecur *it, DnWall from);
void dn_recur_free(DnRecur *it);

#endif
