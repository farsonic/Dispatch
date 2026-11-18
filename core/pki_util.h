/*
 * pki_util.h - what Folio's core/pki.c and core/crypto.c (copied in round 4 for S/MIME, see
 * Licenses.txt) take from Folio's util.h: exact-width types and its byte buffer, here on Dispatch's
 * allocator (dn_alloc, so the out-of-memory tests reach them too).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_PKI_UTIL_H
#define DN_PKI_UTIL_H
#include <stddef.h>
#include "dn.h"
typedef signed int i32;
typedef signed short i16;
typedef struct { char *data; size_t len, cap; int oom; } Buf;
void   buf_init(Buf *b);
void   buf_free(Buf *b);
int    buf_reserve(Buf *b, size_t extra);
void   buf_add(Buf *b, const void *p, size_t n);
void   buf_addc(Buf *b, int c);
void   buf_adds(Buf *b, const char *s);
char  *buf_take(Buf *b);
/* bytes for signing nonces: not used by Dispatch, which only checks signatures */
void   pdf_random(u8 *out, size_t n, const u8 *seed, size_t sn);
int    utf8_put(char *out, u32 cp);           /* cp as UTF-8 into out: 1-4 bytes */
#endif
