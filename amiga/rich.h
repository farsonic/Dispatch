/*
 * rich.h - the composer's rich text (HTML messages): the faces, sizes, colours and highlights the
 * Format commands offer, an EText with attributes (etext.h's TA_ bits, list paragraphs) written as
 * clean HTML and as its text/plain alternative, and HTML read back into one (drafts, the message
 * being answered). Portable C99, no AmigaOS calls: tests/uitest.c tests it natively.
 *
 * The HTML is small and plain: a <div> a paragraph (<div><br></div> for an empty one), <ul>/<ol>
 * with <li> for bullets and numbering, <b> <i> <u>, one <span style> for face, size, colour and
 * highlight, <a href> round web addresses typed, <img src="cid:..."> for pictures put in (sent in
 * a multipart/related with the picture, core/compose.c). Nothing else: no classes, no style sheet.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_RICH_H
#define DISPATCH_RICH_H

#include "etext.h"
#include "../core/html.h"

#define RICH_NFACES 4
#define RICH_NSIZES 12
#define RICH_NCOLORS 13
#define RICH_NHILITES 8
/* index 1.. as TA_FACE/TA_SIZE/TA_COLOR/TA_HILITE keep them (0: the default) */
extern const char *const rich_face_names[RICH_NFACES + 1];   /* "Arial", ... (shown as they are), NULL-ended */
extern const char *const rich_face_fonts[RICH_NFACES];       /* the Amiga font drawn for each: "QuillSans" ... */
extern const char *const rich_face_css[RICH_NFACES];         /* what the HTML says */
extern const int rich_sizes[RICH_NSIZES];                    /* points: 8 ... 36 */
extern const char *const rich_size_names[RICH_NSIZES + 1];   /* "8" ... "36", NULL-ended */
extern const unsigned long rich_colors[RICH_NCOLORS];        /* 0xRRGGBB */
extern const char *const rich_color_names[RICH_NCOLORS + 2]; /* "Automatic", then the colours (English, translated when shown), NULL-ended */
extern const unsigned long rich_hilites[RICH_NHILITES];
extern const char *const rich_hilite_names[RICH_NHILITES + 2];   /* "No Color", then the colours, NULL-ended */
#define RICH_DEFAULT_PT 11                                   /* what an attribute's size 0 means */

/* a picture put in the message: pics[i] for TA_MK_PIC(i), with the Content-ID it is sent with */
typedef struct RichPic { const char *name, *cid; const char *data; unsigned long n; } RichPic;   /* (round 4) its bytes, for drawing it */

/* any formatting at all (attributes, lists, pictures)? */
int  rich_has_format(const EText *t);
/* the text as HTML (UTF-8), malloc'd (dn_alloc); NULL without memory */
char *rich_html(const EText *t, const RichPic *pics, int npics);
/* (round 4) an HTML reply: the lines above qline (where Outlook's rule is) as rich_html writes
   them, then the header lines below the rule and the original message's HTML (inner, UTF-8: what
   was inside its <body>, from dn_html_body_inner) */
char *rich_html_reply(const EText *t, const RichPic *pics, int npics, long qline, const char *inner);
/* the text/plain alternative (UTF-8): "* " before bullets, "1. " before numbers, [name] for pictures */
char *rich_plain(const EText *t, const RichPic *pics, int npics);
/* a document (dn_html_parse's) into t (replaced; undo cleared): paragraphs, list items, bold,
   italic, underline, monospace, big and small, colours and backgrounds to the nearest offered */
int  rich_from_doc(EText *t, const DnDoc *d);
/* the nearest of the palette's colours to rgb (1..n), for colours that came in a message */
int  rich_nearest(const unsigned long *pal, int n, unsigned long rgb);
/* the attributes' font: the Amiga font's name for face, bold and italic ("QuillSerifBI.font"), and
   its height in pixels for size index (0: base) */
void rich_font_name(unsigned int attr, int mono_default, char *out, int cap);
int  rich_pixels(unsigned int attr, int base);

/* Insert > Business Card: the owner's card as vCard 3.0 (UTF-8 fields; NULL or "" left out) */
int  rich_card(const char *name, const char *email, const char *phone, const char *company, DnBuf *out);
/* Insert > Calendar: the free times of the working days from the day of from (local midnight is
   from's day at tzoff), days long, between work_from and work_to (minutes after midnight), around
   the busy times given (start, end pairs; all-day ones from midnight to midnight), at least 30
   minutes each; a line a day ("Monday 23 November: 09:00 - 10:30, 14:00 - 17:00"), the words
   through tr(), Latin-1 */
int  rich_free_text(const DnTime *busy, int nbusy, DnTime from, int days, int tzoff, int work_from, int work_to, DnBuf *out);

#endif
