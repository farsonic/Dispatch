/*
 * mime.h - a message's MIME structure (RFC 2045-2049): the tree of parts with their types,
 * character sets, transfer encodings, file names and Content-IDs; the text and HTML bodies a
 * reader shows; the attachments. Parts are slices of the raw message (it must stay in memory
 * while the DnMime is used); decoding happens when a part is asked for.
 *
 * Hostile input is expected: nesting stops at DN_MIME_DEPTH, the tree at DN_MIME_PARTS parts,
 * and a multipart without its boundary is read as one text part. Never fails but for memory.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_MIME_H
#define DN_MIME_H

#include "dn.h"
#include "header.h"

#define DN_MIME_DEPTH 24
#define DN_MIME_PARTS 1000

typedef struct DnPart {
  int parent;                 /* index of the multipart (or message/rfc822) holding it; -1 for the top */
  int depth;
  size_t hoff, hlen;          /* its header block in the raw message */
  size_t boff, blen;          /* its body, still transfer-encoded */
  char *type;                 /* "text/plain", lower case (the default if none was given) */
  char *charset;              /* as given, or NULL */
  char *name;                 /* file name: Content-Disposition's filename, else Content-Type's name; UTF-8 or NULL */
  char *cid;                  /* Content-ID without <>, or NULL */
  char *disposition;          /* "inline", "attachment" or NULL */
  int cte;                    /* CTE_ (transfer.h) */
  int flowed, delsp;          /* text/plain; format=flowed (and delsp=yes) */
  int nchild;                 /* parts directly inside it */
} DnPart;

typedef struct DnMime {
  const char *raw;
  size_t n;
  DnFields top;               /* the message's own header fields */
  DnPart *p;                  /* p[0] is the message's top part */
  int np;
  int text, html;             /* the bodies to show: part indexes, -1 if none */
  int truncated;              /* a limit was reached: some parts were not read */
} DnMime;

int  dn_mime_parse(const char *raw, size_t n, DnMime *out);
void dn_mime_free(DnMime *m);

int  dn_part_bytes(const DnMime *m, int i, DnBuf *out);  /* the part's content, transfer encoding undone */
/* a text part as UTF-8: decoded from its charset (none: UTF-8 if valid, else Windows-1252; us-ascii
   holding valid UTF-8: UTF-8), line ends made LF, format=flowed joined into paragraphs */
int  dn_part_text(const DnMime *m, int i, DnBuf *out);
int  dn_part_is_multipart(const DnMime *m, int i);
int  dn_part_in(const DnMime *m, int i, const char *type);   /* i is inside a part of that type */

/* the attachments (parts a reader lists rather than shows as the body), in order; a nested message
   counts as one. *inline set for pictures the HTML body shows by cid. Returns how many (at most max) */
int  dn_mime_attachments(const DnMime *m, int *idx, int *inl, int max);
/* a part by its Content-ID (for cid: pictures in HTML), -1 if none */
int  dn_mime_by_cid(const DnMime *m, const char *cid);
/* the name to save a part as: its own, else one made from its type ("attachment.pdf", a nested
   message's subject + ".eml"); new string */
char *dn_part_filename(const DnMime *m, int i);
/* (round 4) any name from mail made safe to save as, the way dn_part_filename makes a part's; new string */
char *dn_part_filename_of(const char *name);

/* the parts of a mail's headers a list shows, decoded: see DnSummary in summary.h */

#endif
