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
void pic_exit(void);              /* datatypes.library closed (at the end) */

#endif
