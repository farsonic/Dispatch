/*
 * text.h - Jotter's document: plain text as an array of lines (Latin-1), a caret and a selection,
 * editing with undo and redo, finding and replacing, counting, the outline (lines that start with
 * '#'), reading and writing files. Portable C99 with no AmigaOS calls: the front end (amiga/) only
 * shows it and asks it to change; tests/coretest.c tests all of it natively.
 */
#ifndef JOTTER_TEXT_H
#define JOTTER_TEXT_H

#include <stddef.h>

typedef struct { long line, col; } TPos;            /* col: a byte offset in the line */
/* (Dispatch) each byte has an attribute (the composer's rich text: TA_ bits below; 0 plain) and
   each line, a paragraph, its list kind (TP_) */
typedef struct { char *s; long len, cap; unsigned int *at; int para; } TLine;

/* one change, as undo keeps it: text inserted at a place (or removed from it) with its attributes;
   kind 1: the attributes of len bytes from at changed (attrs before, attrs2 after); kind 2: the
   paragraphs of len lines from at.line changed (attrs before, attrs2 after) */
typedef struct { int insert, chain, typing; TPos at; char *text; long len; TPos caret_before; unsigned int *attrs, *attrs2; int kind; } TUndo;   /* chain: undone with the one before */

typedef struct {
  TLine *lines; long nlines, caplines;
  TPos caret, anchor;                                 /* the selection runs between anchor and caret */
  TUndo *undo; int nundo, capundo, ndone;             /* undo[0..ndone-1] done, the rest redoable */
  int modified;                                       /* changed since loaded or saved */
  int typing;                                         /* the last step was typing that the next may join */
  int crlf;                                           /* the file had CR LF line ends (kept when saved) */
  char path[256];
  unsigned int style; TPos style_pos; int style_set;  /* (Dispatch) the style chosen for what is typed next at style_pos */
} EText;

/* (Dispatch) rich text: a byte's attribute */
#define TA_BOLD      0x00000001u
#define TA_ITALIC    0x00000002u
#define TA_UNDER     0x00000004u
#define TA_FACE(a)   (((a) >> 4) & 7u)                /* 0 the default face, then rich.h's faces */
#define TA_SIZE(a)   (((a) >> 8) & 15u)               /* 0 the default size, then rich.h's sizes */
#define TA_COLOR(a)  (((a) >> 12) & 31u)              /* 0 automatic, then rich.h's palette */
#define TA_HILITE(a) (((a) >> 20) & 31u)              /* 0 none, then rich.h's highlights */
#define TA_MK_FACE(n)   ((unsigned int)(n) << 4)
#define TA_MK_SIZE(n)   ((unsigned int)(n) << 8)
#define TA_MK_COLOR(n)  ((unsigned int)(n) << 12)
#define TA_MK_HILITE(n) ((unsigned int)(n) << 20)
#define TA_M_FACE    0x00000070u
#define TA_M_SIZE    0x00000F00u
#define TA_M_COLOR   0x0001F000u
#define TA_M_HILITE  0x01F00000u
#define TA_PICTURE   0x80000000u                      /* the byte (TA_PICCHAR) stands for picture TA_PIC(a) */
#define TA_PIC(a)    (((a) >> 12) & 255u)
#define TA_MK_PIC(n) (TA_PICTURE | ((unsigned int)(n) << 12))
#define TA_PICCHAR   '\032'
#define TA_STYLES    (TA_BOLD | TA_ITALIC | TA_UNDER | TA_M_FACE | TA_M_SIZE | TA_M_COLOR | TA_M_HILITE)
enum { TP_NONE, TP_BULLET, TP_NUMBER };
/* the style of what is typed at the caret (the letter before it, or the one chosen with nothing selected) */
unsigned int text_caret_style(const EText *t);
/* the selection's style (its first letter's) and in *mixed the bits that differ inside it */
unsigned int text_sel_style(const EText *t, unsigned int *mixed);
/* bits in mask set to value: on the selection (one undo step), or with none for what is typed next */
int  text_apply_style(EText *t, unsigned int mask, unsigned int value);
/* the lines of the selection (or the caret's) made list kind para (one undo step) */
int  text_set_para(EText *t, int para);
/* (building a text) s added at the end with attribute a, no undo; 0 without memory */
int  text_append_attr(EText *t, const char *s, long len, unsigned int a);

int  text_init(EText *t);                              /* one empty line; 0 without memory */
void text_free(EText *t);
/* the whole text as one string (lines joined with "\n"), malloc'd; NULL without memory */
char *text_get(const EText *t, long *len);
int  text_set(EText *t, const char *s, long len);      /* replaced (undo cleared) */

/* positions */
TPos text_clamp(const EText *t, TPos p);
int  text_cmp(TPos a, TPos b);
int  text_has_sel(const EText *t);
void text_sel_range(const EText *t, TPos *from, TPos *to);
char *text_sel_get(const EText *t, long *len);         /* the selection, malloc'd ("" if none) */
long text_offset(const EText *t, TPos p);              /* bytes from the start ("\n" counts one) */
TPos text_pos_at(const EText *t, long offset);

/* editing: each is one undo step (typing joins letters into one step until the caret moves) */
int  text_insert(EText *t, const char *s, long len);   /* replaces the selection, caret after */
int  text_delete_sel(EText *t);
int  text_backspace(EText *t);                         /* the selection, or the character before */
int  text_delete(EText *t);                            /* the selection, or the character after */
int  text_undo(EText *t);
int  text_redo(EText *t);
int  text_can_undo(const EText *t);
int  text_can_redo(const EText *t);
void text_break_join(EText *t);                        /* the next typing starts a new undo step */

/* caret movement; extend: keep the anchor (Shift held) */
enum { MV_LEFT, MV_RIGHT, MV_UP, MV_DOWN, MV_HOME, MV_END, MV_TOP, MV_BOTTOM, MV_WORDLEFT, MV_WORDRIGHT };
void text_move(EText *t, int how, int extend);
void text_set_caret(EText *t, TPos p, int extend);
void text_select_all(EText *t);
void text_select_word(EText *t, TPos p);

/* find: from the caret (or the selection's end), forward; wraps round. flags below. The match is
   selected; 0 if none */
#define FIND_CASE 1                                   /* match case */
#define FIND_WORD 2                                   /* whole words only */
#define FIND_BACK 4                                   /* backwards */
int  text_find(EText *t, const char *what, int flags);
/* the selection replaced if it is a match, then the next found; returns 1 if one was replaced */
int  text_replace(EText *t, const char *what, const char *with, int flags);
long text_replace_all(EText *t, const char *what, const char *with, int flags);   /* how many; one undo step */

/* commands on the selection (or the line the caret is on) */
int  text_case(EText *t, int upper);                   /* UPPER or lower case */
int  text_sort_lines(EText *t);                        /* the selected lines (or all) sorted, A first */
int  text_indent(EText *t, int out);                   /* two spaces added at (or taken from) each line's start */

/* counts */
typedef struct { long words, chars, chars_nospace, lines, paragraphs; } TCount;
void text_count(const EText *t, TCount *c);

/* the outline: lines that start with '#', their level (number of #) and line number */
typedef struct { long line; int level; } TOutline;
int  text_outline(const EText *t, TOutline *out, int max);

/* files: Latin-1 bytes; UTF-8 is converted when the file is valid UTF-8 and has characters past
   ASCII (those outside Latin-1 become '?'); CR LF kept as it was. 0 on failure */
int  text_load(EText *t, const char *path);
int  text_save(EText *t, const char *path);
/* text in UTF-8 converted to Latin-1 in place ('?' for what Latin-1 hasn't); its new length */
long utf8_to_latin1(char *s, long len);

#endif
