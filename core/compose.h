/*
 * compose.h - messages going out: a DnCompose (who, subject, text, HTML, attachments, the ids of
 * what it answers) made into RFC 5322/MIME bytes ready for SMTP or the Sent folder, and replies
 * and forwards made from a message.
 *
 * What is written: CRLF line ends; headers folded at 78 columns, non-ASCII in RFC 2047 encoded
 * words (Q or B, whichever is shorter, never splitting a character); text as UTF-8 (US-ASCII
 * when it is), format=flowed, quoted-printable when it has to be; HTML with a plain-text
 * alternative; attachments in base64 with RFC 2231 file names (and an encoded-word name= for
 * older programs); pictures the HTML shows by cid: in multipart/related.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_COMPOSE_H
#define DN_COMPOSE_H

#include "header.h"
#include "model.h"

typedef struct DnAttach {
  char *name;                 /* the file name it is sent with (UTF-8) */
  char *type;                 /* "application/pdf"; NULL: from the name's extension */
  char *data; size_t n;       /* its bytes (owned) */
  char *cid;                  /* a Content-ID for a picture the HTML shows, or NULL */
} DnAttach;

typedef struct DnCompose {
  DnAddr from;                /* name and addr (owned) */
  DnAddrList to, cc, bcc, reply_to;
  char *subject;              /* UTF-8 */
  char *text;                 /* the body as plain text, one line per paragraph (UTF-8); NULL: made from html */
  char *html;                 /* an HTML body, or NULL */
  DnAttach *att; int natt;
  char *in_reply_to;          /* the Message-ID answered, without <> */
  char *references;           /* "<a@x> <b@y>" */
  int importance;             /* DN_IMP_ */
  int read_receipt;           /* ask for one (Disposition-Notification-To) */
  int flowed;                 /* send the text format=flowed (1 by default) */
  DnTime date; int tzoff;     /* when; 0: the caller must set it before building */
  char *message_id;           /* without <>; NULL: made when built (and kept here) */
  const char *mailer;         /* User-Agent, NULL: none */
  DnKV extra;                 /* more header fields, as they are ("X-Something" = "value", ASCII) */
  char *calendar;             /* an iCalendar text sent as a text/calendar alternative to the body (iMIP, RFC 6047), or NULL */
  char *calendar_method;      /* its METHOD ("REQUEST", "REPLY", "CANCEL" ...) */
} DnCompose;

void dn_compose_init(DnCompose *c);
void dn_compose_free(DnCompose *c);
int  dn_compose_attach(DnCompose *c, const char *name, const char *type, const void *data, size_t n, const char *cid);
int  dn_compose_set(char **field, const char *value);       /* replace a string field (copied) */
/* the message as bytes; keep_bcc: write Bcc too (drafts and the Sent copy keep it, SMTP doesn't) */
int  dn_compose_build(DnCompose *c, int keep_bcc, DnBuf *out);

/* one header field, folded, with encoded words where the value needs them */
int  dn_header_write(DnBuf *out, const char *name, const char *utf8);
/* an address list as a header value: names quoted or encoded as needed */
int  dn_addrs_write(DnBuf *out, const char *name, const DnAddrList *l);
/* the MIME type for a file name ("photo.JPG" -> "image/jpeg"), "application/octet-stream" if unknown */
const char *dn_mime_type_for(const char *name);

/* (round 4) a mailto: address (RFC 6068) into c: to, cc, bcc, subject, body (percent-escapes as
   UTF-8); other header fields it names are left out (no From, no In-Reply-To ...). DN_EINVAL if
   it isn't one */
int  dn_mailto_parse(const char *url, DnCompose *c);

/* ---- replies and forwards from the message raw (n bytes) */
enum { DN_REPLY, DN_REPLY_ALL, DN_FORWARD, DN_FORWARD_ATTACH };
enum { DN_QUOTE_PREFIX,       /* "On <date>, <name> wrote:" and the original with "> " */
       DN_QUOTE_HEADER };     /* Outlook's: a rule, From/Sent/To/Cc/Subject, the original as it was */
/* fills c (which should be just initialised, with from set): recipients (Reply: Reply-To or From;
   Reply All: and To and Cc, without the addresses in me and without repeats), the subject with one
   "RE: " or "FW: ", In-Reply-To and References, the text with the original quoted below an empty
   first line, and for a forward the original's attachments (or the whole message as an .eml) */
int  dn_compose_respond(DnCompose *c, const char *raw, size_t n, int mode, int quote, const DnAddrList *me, int tzoff);

#endif
