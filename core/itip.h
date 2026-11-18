/*
 * itip.h - meeting invitations in mail (iTIP, RFC 5546, carried as iMIP, RFC 6047): finding the
 * calendar a message carries, answering it (Accept, Tentative, Decline, Propose New Time) with a
 * reply built through core/compose, sending invitations and cancellations as the organizer, and
 * what an invitation, a reply or a cancellation does to the calendar.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_ITIP_H
#define DN_ITIP_H

#include "calendar.h"
#include "compose.h"

enum { DN_ITIP_NONE, DN_ITIP_PUBLISH, DN_ITIP_REQUEST, DN_ITIP_REPLY, DN_ITIP_ADD, DN_ITIP_CANCEL,
       DN_ITIP_REFRESH, DN_ITIP_COUNTER, DN_ITIP_DECLINECOUNTER };
int  dn_itip_method(const char *name);           /* DN_ITIP_ for "REQUEST" ..., NONE if unknown */
const char *dn_itip_method_name(int m);

/* the iCalendar text of a message: its text/calendar part, else an .ics or application/ics
   attachment; DN_ENOTFOUND if none */
int  dn_itip_find(const char *raw, size_t n, DnBuf *ics);

typedef struct DnInvite {
  int method;                 /* DN_ITIP_ (the calendar's METHOD) */
  DnIcal cal;                 /* what it holds */
  DnItem *ev;                 /* the meeting: its first VEVENT (or VTODO), the series rather than an exception */
  int me;                     /* my place among ev's attendees (me[] given to dn_invite_read), -1 if not there */
} DnInvite;
/* a message's invitation (or reply, cancellation ...); DN_ENOTFOUND if it carries none */
int  dn_invite_read(const char *raw, size_t n, const char *const *me, int nme, DnInvite *out);
void dn_invite_free(DnInvite *inv);

/* my answer to ev as iCalendar: METHOD:REPLY with only my ATTENDEE (PARTSTAT accepted, tentative
   or declined), or with new_start/new_end METHOD:COUNTER (Propose New Time) */
int  dn_itip_reply(const DnItem *ev, const char *me_addr, const char *me_name, int partstat, const char *comment,
                   const DnCalTime *new_start, const DnCalTime *new_end, DnTime now, DnBuf *ics);
/* the reply as a message to the organizer, from me: c (initialised, from set) gets To, the subject
   (prefix + the meeting's: "Accepted: Budget review", the prefix in the user's language from the
   front end), the comment as its text, the calendar as text/calendar; method=REPLY (COUNTER) */
int  dn_itip_reply_mail(DnCompose *c, const DnItem *ev, int partstat, const char *comment,
                        const DnCalTime *new_start, const DnCalTime *new_end, const char *prefix, DnTime now, int tzoff);

/* a reply, invitation or cancellation made above, into the account's Outbox (smtp.h dn_outbox_add),
   where dn_smtp_queue_outbox sends it like any other message; *id its id there */
int  dn_itip_send(DnStore *st, u32 account, DnCompose *c, u32 *id);

/* the organizer's side: ev (with ORGANIZER = me and its ATTENDEEs) as an invitation (REQUEST) or a
   cancellation (CANCEL, which makes STATUS:CANCELLED and SEQUENCE one more) to all attendees */
int  dn_itip_request_mail(DnCompose *c, DnItem *ev, int method, const char *prefix, const char *text, DnTime now, int tzoff);

/* what a message does to the calendar. REQUEST: the meeting added (or updated, if its SEQUENCE is
   not older) to cal with my PARTSTAT as answered (NEEDS-ACTION shows it tentative until answered),
   removed when declined. REPLY: the attendee's answer noted in the organizer's copy (found in any
   calendar). CANCEL: the meeting (or that occurrence) marked cancelled. *what says what happened:
   DN_ITIP_ADD (added), DN_ITIP_REQUEST (updated), DN_ITIP_REPLY, DN_ITIP_CANCEL, DN_ITIP_NONE
   (nothing to do: older, not found). Returns DN_OK or an error */
int  dn_itip_apply(DnCalSet *set, DnCal *cal, DnInvite *inv, const char *const *me, int nme, int partstat, DnTime now, int *what);

#endif
