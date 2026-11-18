/*
 * picdt.h - pictures (their bytes, from a message or put into one) as screen bitmaps through
 * datatypes (picdt.c). SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_PICDT_H
#define DISPATCH_PICDT_H

struct Screen;
struct BitMap;
typedef struct PicImg { struct BitMap *bm; long w, h; } PicImg;

/* 1 with out filled (a bitmap friend of scr's, at most maxw x maxh), 0 if no datatype read it */
int  pic_image(struct Screen *scr, const void *data, unsigned long n, long maxw, long maxh, PicImg *out);
void pic_image_free(PicImg *p);
extern const char *pic_why;       /* why the last pic_image failed (English, for DEBUG logs) */
void pic_exit(void);              /* datatypes.library closed (at the end) */
/* (round 4) a file opened without a requester, and a scratch file's name in T: (else RAM:) */
#include <dos/dos.h>
BPTR pic_open_quiet(const char *name, LONG mode);
void pic_temp_name(const char *base, char *out, int cap);

#endif
