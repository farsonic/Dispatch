/*
 * flowed.h - format=flowed (RFC 3676): plain text whose paragraphs are wrapped for sending and
 * joined again for reading, with quoted lines ("> ") kept at their depth.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_FLOWED_H
#define DN_FLOWED_H

#include "dn.h"

/* flowed text (LF or CRLF line ends) into paragraphs: one line per paragraph, quote marks kept
   as ">" * depth plus a space before the text; delsp: the parameter delsp=yes */
int dn_flowed_decode(const char *s, size_t n, int delsp, DnBuf *out);
/* text (one line per paragraph, LF or CRLF; quoted lines start with '>') into flowed lines at
   most width characters (72 is usual, 78 the most) ending with eol; space-stuffed */
int dn_flowed_encode(const char *s, size_t n, int width, const char *eol, DnBuf *out);

#endif
