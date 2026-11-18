/*
 * ical.h - iCalendar (RFC 5545) and the content lines it shares with vCard.
 *
 * Content lines: unfolded (CRLF, LF or CR, then a space or tab), "group.NAME;PARAM=v,"q":value",
 * parameters with quoted values and RFC 6868's ^ escapes, vCard 2.1's bare parameters (TEL;WORK)
 * and its quoted-printable values continued by "=" at the end of a line. A text becomes a tree of
 * components (BEGIN/END). Hostile text is bounded: a logical line of 8 MB at most, 200,000 lines,
 * nesting 12 deep; an END that closes nothing is ignored, one that closes an outer component
 * closes the ones inside it too.
 *
 * Items: VEVENT, VTODO, VJOURNAL (and VFREEBUSY) as DnItem, with their VALARMs; VTIMEZONEs become
 * zones (recur.h dn_zone_intern), a TZID nobody defines is looked up among the built-in zones and
 * else read as floating. What an item has that DnItem doesn't model (X- properties, IANA ones it
 * doesn't know, components inside it other than VALARM) is kept as text and written back, so an
 * event read and written again loses nothing another program put in it.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_ICAL_H
#define DN_ICAL_H

#include "dn.h"
#include "recur.h"

/* ---- content lines */
typedef struct DnIcParam { char *name; char *value; } DnIcParam;    /* name upper case; value unquoted (several joined by ",") */
typedef struct DnIcProp {
  char *group;                /* "item1" of "item1.EMAIL", else NULL */
  char *name;                 /* upper case */
  DnIcParam *param; int nparam;
  char *value;                /* as written (escapes kept); 2.1 quoted-printable decoded and made UTF-8 */
} DnIcProp;
typedef struct DnIcComp {
  char *name;                 /* upper case; "" for the root */
  DnIcProp *prop; int nprop, capprop;
  struct DnIcComp **sub; int nsub, capsub;
} DnIcComp;

/* the components of text s (n bytes) under a root named "" */
int  dn_ic_parse(const char *s, size_t n, DnIcComp **root);
void dn_ic_free(DnIcComp *c);
const DnIcProp *dn_ic_prop(const DnIcComp *c, const char *name, int nth);
const char *dn_ic_param(const DnIcProp *p, const char *name);
/* a parameter with several values (TYPE=WORK,VOICE or TYPE=work;TYPE=voice) has value v */
int  dn_ic_param_has(const DnIcProp *p, const char *name, const char *v);
/* a TEXT value unescaped (\n \N \, \; \\) into a new string */
char *dn_ic_text(const char *v);
/* a structured value (N, ADR, CATEGORIES ...) split on an unescaped sep, each part unescaped;
   *out an array of n new strings (free with dn_ic_strings_free) */
int  dn_ic_split(const char *v, int sep, char ***out, int *n);
void dn_ic_strings_free(char **s, int n);

/* writing: a content line, folded at 75 octets (never inside a character), CRLF */
int  dn_ic_put(DnBuf *out, const char *name, const char *value);
int  dn_ic_put_text(DnBuf *out, const char *name, const char *text);   /* text escaped */
void dn_ic_escape(DnBuf *out, const char *text);
void dn_ic_paramval(DnBuf *out, const char *v);    /* quoted when it has : ; , (" made ') */
/* a property back as text (for what is kept as it came) */
int  dn_ic_prop_write(DnBuf *out, const DnIcProp *p);
int  dn_ic_comp_write(DnBuf *out, const DnIcComp *c);

/* ---- times as iCalendar has them */
enum { DN_CT_NONE, DN_CT_DATE, DN_CT_FLOAT, DN_CT_UTC, DN_CT_ZONED };
typedef struct DnCalTime {
  DnWall w;                   /* as written (for UTC the UTC wall) */
  int kind;                   /* DN_CT_ */
  const DnZone *zone;         /* DN_CT_ZONED: built-in or interned, never freed */
} DnCalTime;
/* the instant: a date or floating time is read in the zone the calendar is shown in (view) */
DnTime dn_ct_time(const DnCalTime *t, const DnZone *view);
/* the wall clock of t in zone view */
DnWall dn_ct_wall(const DnCalTime *t, const DnZone *view);
DnCalTime dn_ct_date(long day);
DnCalTime dn_ct_utc(DnTime t);
DnCalTime dn_ct_zoned(DnWall w, const DnZone *z);      /* z NULL or UTC: floating / UTC */
/* "P1DT2H", "-PT15M", "P2W": seconds; DN_EFORMAT */
int  dn_ic_duration(const char *s, long *secs);
void dn_ic_duration_format(long secs, char *buf);      /* buf: 32 bytes */

/* ---- items */
enum { DN_ITEM_EVENT, DN_ITEM_TODO, DN_ITEM_JOURNAL, DN_ITEM_FREEBUSY };
enum { DN_ST_NONE, DN_ST_TENTATIVE, DN_ST_CONFIRMED, DN_ST_CANCELLED, DN_ST_NEEDS_ACTION,
       DN_ST_COMPLETED, DN_ST_IN_PROCESS, DN_ST_DRAFT, DN_ST_FINAL };
/* how an event shows in free/busy time (Outlook's Show As) */
enum { DN_BUSY_BUSY, DN_BUSY_FREE, DN_BUSY_TENTATIVE, DN_BUSY_OOF, DN_BUSY_ELSEWHERE };
enum { DN_CLASS_PUBLIC, DN_CLASS_PRIVATE, DN_CLASS_CONFIDENTIAL };
enum { DN_PS_NEEDS_ACTION, DN_PS_ACCEPTED, DN_PS_DECLINED, DN_PS_TENTATIVE, DN_PS_DELEGATED,
       DN_PS_COMPLETED, DN_PS_IN_PROCESS };
enum { DN_ROLE_REQ, DN_ROLE_OPT, DN_ROLE_CHAIR, DN_ROLE_NON };
enum { DN_ALARM_DISPLAY, DN_ALARM_AUDIO, DN_ALARM_EMAIL };

typedef struct DnAttendee {
  char *addr, *name;          /* the address without "mailto:"; name "" if none */
  int role, partstat, rsvp;   /* DN_ROLE_, DN_PS_, RSVP=TRUE */
  int resource;               /* CUTYPE=RESOURCE or ROOM */
} DnAttendee;
typedef struct DnAlarm {
  int action;                 /* DN_ALARM_ */
  long offset;                /* seconds from the start (or end), negative before */
  int related_end;
  DnTime at;                  /* an absolute trigger, else 0 */
  char *text;                 /* DESCRIPTION, or NULL */
  DnTime ack;                 /* ACKNOWLEDGED (RFC 9074), 0 none */
} DnAlarm;
typedef struct DnPeriod { DnTime start, end; int type; } DnPeriod;   /* type DN_BUSY_ */

typedef struct DnItem {
  u32 id;                     /* in its collection (calendar.h) */
  int kind;                   /* DN_ITEM_ */
  char *uid;
  DnCalTime rid;              /* RECURRENCE-ID: one occurrence of a series changed; kind NONE otherwise */
  int rid_future;             /* RANGE=THISANDFUTURE */
  long seq;                   /* SEQUENCE */
  char *summary, *location, *description, *url;
  DnCalTime start;            /* DTSTART */
  DnCalTime end;              /* DTEND (DURATION read as one); for a to-do its DUE */
  DnTime completed;           /* a to-do's COMPLETED, 0 none */
  int percent;                /* PERCENT-COMPLETE */
  int status;                 /* DN_ST_ */
  int busy;                   /* DN_BUSY_ (TRANSP and X-MICROSOFT-CDO-BUSYSTATUS) */
  int cls;                    /* DN_CLASS_ */
  int priority;               /* 0 none, 1 highest ... 9 lowest */
  char **cat; int ncat;       /* CATEGORIES */
  char *org_addr, *org_name;  /* ORGANIZER */
  DnAttendee *att; int natt;
  DnRRule *rrule;             /* NULL: none */
  DnCalTime *rdate; int nrdate;
  DnCalTime *exdate; int nexdate;
  DnAlarm *alarm; int nalarm;
  DnPeriod *fb; int nfb;      /* VFREEBUSY's FREEBUSY periods */
  DnTime created, modified, stamp;
  char *msgid;                /* X-DISPATCH-MESSAGE: the flagged message a to-do came from (Message-ID, no <>) */
  char *color;                /* X-DISPATCH-COLOR: a note's colour (blue, green, pink, yellow, white) */
  char *activity;             /* X-DISPATCH-ACTIVITY: what a journal entry records ("Phone call") */
  char *extra;                /* what isn't modelled, as content lines, written back as it came */
} DnItem;

#define DN_ITEMS_MAX 100000
DnItem *dn_item_new(int kind);
void dn_item_free(DnItem *it);
DnItem *dn_item_dup(const DnItem *it);
int  dn_item_set(char **field, const char *value);     /* copies; NULL clears */
int  dn_item_add_attendee(DnItem *it, const char *addr, const char *name, int role, int partstat, int rsvp);
DnAttendee *dn_item_attendee(DnItem *it, const char *addr);   /* case ignored; NULL if not invited */
int  dn_item_add_alarm(DnItem *it, long offset);       /* a display reminder offset seconds from the start */
int  dn_item_add_cat(DnItem *it, const char *name);    /* once */
int  dn_item_has_cat(const DnItem *it, const char *name);
int  dn_item_remove_cat(DnItem *it, const char *name);
int  dn_item_add_exdate(DnItem *it, DnCalTime t);
int  dn_item_set_rrule(DnItem *it, const DnRRule *r);  /* NULL removes it */
int  dn_item_importance(const DnItem *it);             /* DN_IMP_ (model.h) from PRIORITY */
void dn_item_set_importance(DnItem *it, int imp);
int  dn_item_all_day(const DnItem *it);                /* starts on a date */
const char *dn_status_name(int st);                    /* "CONFIRMED" ... */

/* ---- a whole iCalendar text */
typedef struct DnIcal {
  char *method;               /* METHOD upper case (REQUEST, REPLY, CANCEL, PUBLISH ...), NULL if none */
  char *name;                 /* X-WR-CALNAME */
  DnItem **item; int n;
  int skipped;                /* components that made no sense or were past the limits */
} DnIcal;
int  dn_ical_read(const char *s, size_t n, DnIcal *out);
void dn_ical_free(DnIcal *c);
/* a VCALENDAR with items[0..n), the VTIMEZONEs of the zones they use, METHOD if method */
int  dn_ical_write(DnItem *const *items, int n, const char *method, const char *name, DnBuf *out);
int  dn_item_write(const DnItem *it, DnBuf *out);      /* one component */
int  dn_zone_write(const DnZone *z, DnBuf *out);       /* one VTIMEZONE */

#endif
