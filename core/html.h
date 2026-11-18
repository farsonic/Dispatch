/*
 * html.h - HTML mail made safe to show: never rendered as a browser would, but read into a
 * simple document of blocks (paragraphs, headings, list items, quotes, preformatted text, rules,
 * pictures, table cells) holding runs of styled text (bold, italic, underline, strike,
 * monospace, super/subscript, colour, background, link) that the Amiga front end lays out and
 * draws itself.
 *
 * Nothing in a message runs: scripts, styles, forms, frames, objects and event attributes are
 * dropped, javascript:/vbscript:/data: links are not links. Pictures are listed, never fetched:
 * cid: pictures are the message's own parts (mime.h dn_mime_by_cid), data: pictures are in the
 * message, and pictures on the web are counted in DnDoc.remote so the reading pane can say "some
 * pictures were not downloaded" (tracking pixels, 1-2 pixels in size, are counted but get no
 * block). Hidden text (display:none, visibility:hidden, font-size 0-2px, the "preheader" tricks)
 * is left out. Only a short list of presentational facts is read from inline style attributes
 * and old attributes (color, bgcolor, align, <font>, <center>); there is no CSS engine.
 *
 * Bounded: DN_HTML_MAX_INPUT bytes read, DN_HTML_MAX_BLOCKS blocks, DN_HTML_MAX_RUNS runs,
 * nesting DN_HTML_MAX_DEPTH; past a bound the rest is dropped and DnDoc.truncated is set. Linear
 * in the input. These ideas follow MailCraft's crates/html (see Licenses.txt).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_HTML_H
#define DN_HTML_H

#include "dn.h"

#define DN_HTML_MAX_INPUT  (2 * 1024 * 1024)
#define DN_HTML_MAX_BLOCKS 20000
#define DN_HTML_MAX_RUNS   100000
#define DN_HTML_MAX_DEPTH  256
#define DN_HTML_MAX_TABLES 2000

enum { DN_BK_PARA, DN_BK_HEADING, DN_BK_ITEM, DN_BK_PRE, DN_BK_RULE, DN_BK_IMAGE };
enum { DN_AL_LEFT, DN_AL_CENTER, DN_AL_RIGHT };
enum { DN_ST_BOLD = 1, DN_ST_ITALIC = 2, DN_ST_UNDER = 4, DN_ST_STRIKE = 8, DN_ST_MONO = 16, DN_ST_SUP = 32, DN_ST_SUB = 64, DN_ST_SMALL = 128, DN_ST_BIG = 256 };
#define DN_COLOR_SET 0x1000000u   /* a colour is 0xRRGGBB | DN_COLOR_SET; 0 means none given */

typedef struct DnRun {
  u32 off, len;        /* in DnDoc.text (UTF-8) */
  u16 style;           /* DN_ST_ */
  s16 link;            /* index into DnDoc.links, -1 none */
  u32 color, bg;
  u8 face;             /* (round 4) the font asked for: 0 none, DN_FACE_ */
  u8 pt;               /* its size in points (font-size in pt or px, <font size>), 0 none */
} DnRun;
enum { DN_FACE_NONE, DN_FACE_SANS, DN_FACE_SERIF, DN_FACE_MONO, DN_FACE_NARROW };
/* the face a CSS font-family list (or <font face>) means, by its first family */
int dn_html_face(const char *v, size_t n);

typedef struct DnBlock {
  u8  kind;            /* DN_BK_ */
  u8  level;           /* heading 1-6; list depth for an item (1 = top) */
  u8  align;           /* DN_AL_ */
  u8  quote;           /* blockquote depth (and "> " depth in plain text) */
  u16 indent;          /* list and definition nesting, in steps */
  s16 number;          /* an ordered item's number; 0 for a bullet */
  s16 table;           /* innermost table (index into DnDoc.tables) or -1 */
  u16 row, col;        /* the cell in that table, from 0 */
  u16 colspan;
  s16 image;           /* DN_BK_IMAGE: index into DnDoc.images */
  u32 run, nrun;       /* its runs: DnDoc.runs[run .. run+nrun-1]; text may hold '\n' (<br>) */
  u32 bg;              /* the block's (or its cell's) background, 0 if none */
  u8  space;           /* 1: room above it (a <p>, heading, list, quote, table or blank line starts here) */
} DnBlock;

enum { DN_IMG_CID, DN_IMG_DATA, DN_IMG_REMOTE, DN_IMG_OTHER };
typedef struct DnImage { char *src; char *alt; int width, height; int kind; int link; } DnImage;   /* link: -1 or a DnDoc.links index */
typedef struct DnTable { int parent; int depth; int rows, cols; int border; } DnTable;

typedef struct DnDoc {
  DnBuf text;
  DnBlock *blocks; int nblocks;
  DnRun *runs; int nruns;
  DnImage *images; int nimages;
  char **links; int nlinks;
  DnTable *tables; int ntables;
  int remote;          /* pictures on the web, not fetched */
  u32 bgcolor;         /* <body bgcolor> or its style, 0 if none */
  char *title;         /* <title>, or NULL */
  int truncated;
  int cap_b, cap_r, cap_i, cap_l, cap_t;   /* (allocation) */
} DnDoc;

/* HTML (UTF-8, as dn_part_text gives it) into a document; DN_OK or DN_ENOMEM */
int  dn_html_parse(const char *html, size_t n, DnDoc **out);
/* plain text into the same kind of document: paragraphs by line, "> " quoting as quote depth,
   web and mail addresses as links */
int  dn_text_doc(const char *text, size_t n, DnDoc **out);
void dn_doc_free(DnDoc *d);
/* the document as plain text: quoted lines with "> ", items with "- " or "1. ", a table's cells
   split by tabs, a rule as a line of dashes, pictures as [alt]; new string */
char *dn_doc_text(const DnDoc *d);
char *dn_html_to_text(const char *html, size_t n);     /* parse + dn_doc_text */
/* (round 4) what is inside a message's <body> (all of it if it has none), for quoting it in an
   HTML reply: <script>, <style>, <head>, <title>, <object>, <iframe> and comments left out; bounded
   by DN_HTML_MAX_INPUT */
int  dn_html_body_inner(const char *html, size_t n, DnBuf *out);
/* a block's text (a pointer into d->text) and its length */
const char *dn_block_text(const DnDoc *d, const DnBlock *b, size_t *len);

/* entities: "&amp;" "&#233;" "&eacute" ... at s (s[0] == '&'): the code point and the length read,
   0 if there isn't one */
size_t dn_html_entity(const char *s, size_t n, u32 *cp);
/* "#rrggbb", "#rgb", "rgb(1,2,3)", a colour name: 0xRRGGBB | DN_COLOR_SET, 0 if not a colour */
u32  dn_html_color(const char *s, size_t n);

#endif
