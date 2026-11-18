/*
 * datetime.h - dates for mail: RFC 5322 dates read (leniently, with the obsolete forms and the
 * mistakes mail programs make) and written, calendar arithmetic, days for grouping and search.
 * Times are DnTime (seconds since 1970 UTC); a zone is an offset in minutes east of UTC (the
 * Amiga's Locale prefs give the local one: loc_GMTOffset, negated).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_DATETIME_H
#define DN_DATETIME_H

#include "dn.h"

typedef struct DnTm {
  int year, month, day;          /* 1970-2105, 1-12, 1-31 */
  int hour, min, sec;
  int wday;                      /* 0 Sunday ... 6 Saturday */
  int yday;                      /* 0-365 */
} DnTm;

long   dn_days_from_civil(int y, int m, int d);           /* days since 1970-01-01 (negative before) */
void   dn_civil_from_days(long days, int *y, int *m, int *d);
int    dn_days_in_month(int y, int m);
/* a local date and time in zone tzoff to a DnTime (0 if before 1970 or past 2105) */
DnTime dn_time_make(int y, int mo, int d, int h, int mi, int s, int tzoff);
void   dn_time_split(DnTime t, int tzoff, DnTm *tm);      /* t as local time in zone tzoff */
long   dn_local_day(DnTime t, int tzoff);                 /* the day t falls on there (days since 1970) */

/* an RFC 5322 date ("Tue, 18 Nov 2026 10:30:00 +0100"; also obsolete zones, 2- and 3-digit
   years, no seconds, no weekday, comments, asctime's "Tue Nov 18 10:30:00 2026"); DN_OK with *t
   and *tzoff (may be NULL), or DN_EFORMAT */
int  dn_date_parse(const char *s, DnTime *t, int *tzoff);
/* RFC 5322 form, as above, into buf (at least 32 bytes) */
void dn_date_format(DnTime t, int tzoff, char *buf);
/* ISO 8601: "2026-11-18T09:30:00Z" (written in UTC) and read with a Z, an offset or none (UTC) */
void dn_date_iso(DnTime t, char *buf);
int  dn_date_iso_parse(const char *s, DnTime *t);
/* a day as people type one in search: "2026-10-01", "2026/10/01" or "10/1/2026" (month first, as
   Outlook reads it); days since 1970, or -100000 if it isn't a date */
long dn_day_parse(const char *s, size_t n);

#endif
