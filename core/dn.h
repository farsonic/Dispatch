/*
 * dn.h - what every part of Dispatch's core shares: fixed-size integers, error codes, a growing
 * buffer, allocation (with a hook the tests use to fail allocations), strings and UTF-8.
 *
 * The core is C99 with no AmigaOS calls: it is built and tested natively (ASan/UBSan, also -m32)
 * and with vbcc for the 68040. Text is UTF-8 everywhere in the core; only the Amiga front end
 * turns it into Latin-1 for its fonts (dn_utf8_to_latin1 in charset.h).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_H
#define DN_H

#include <stddef.h>

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;   /* int is 32 bits with vbcc (m68k) and on the hosts tests run on */
typedef signed int     s32;
typedef signed short   s16;

/* a point in time: seconds since 1970-01-01 00:00 UTC, unsigned (good to 2106); 0 = not known */
typedef u32 DnTime;

/* error codes: 0 is success, the rest negative */
enum {
  DN_OK = 0,
  DN_ENOMEM = -1,        /* out of memory */
  DN_EIO = -2,           /* a file could not be read or written */
  DN_EFORMAT = -3,       /* the data is not what it should be */
  DN_ENOTFOUND = -4,     /* no such folder, message, file ... */
  DN_EAGAIN = -5,        /* not yet: call again (non-blocking network) */
  DN_ENONET = -6,        /* no TCP/IP stack */
  DN_ENOHOST = -7,       /* the host name is not known */
  DN_ECONNREFUSED = -8,
  DN_ETIMEDOUT = -9,
  DN_ECONNRESET = -10,   /* the connection broke */
  DN_ETLS = -11,         /* TLS failed (handshake, certificate) */
  DN_ENOTLS = -12,       /* no TLS library (AmiSSL not installed) */
  DN_ECLOSED = -13,      /* the other side closed the connection */
  DN_ELIMIT = -14,       /* a limit was reached (too long, too deep, too many) */
  DN_EINVAL = -15,       /* a bad argument */
  DN_EBREAK = -16,       /* the user stopped it (Ctrl-C, Abort) */
  DN_EPROTO = -17        /* the server said something the protocol doesn't allow */
};
const char *dn_strerror(int err);    /* English words for an error code (the front end translates) */

/* ---- allocation: every allocation of the core goes through these. dn_alloc_fail_after(n) makes
   the n+1th allocation from now fail (tests: out of memory everywhere); -1 switches it off */
void *dn_alloc(size_t n);            /* malloc; NULL when out of memory */
void *dn_calloc(size_t n, size_t size);
void *dn_realloc(void *p, size_t n);
void  dn_free(void *p);
char *dn_strdup(const char *s);      /* NULL for NULL (or out of memory) */
char *dn_strndup(const char *s, size_t n);
void  dn_alloc_fail_after(long n);
long  dn_alloc_count(void);          /* allocations made so far (for the tests) */

/* ---- a growing buffer of bytes, always kept NUL-terminated (p may be NULL while n == 0).
   After an allocation fails, oom is set, the buffer is emptied (n = 0) and every later add does
   nothing: check it once at the end */
typedef struct DnBuf { char *p; size_t n, cap; int oom; } DnBuf;
void dn_buf_init(DnBuf *b);
int  dn_buf_add(DnBuf *b, const void *data, size_t n);   /* DN_OK or DN_ENOMEM */
int  dn_buf_addc(DnBuf *b, int c);
int  dn_buf_adds(DnBuf *b, const char *s);
int  dn_buf_printf(DnBuf *b, const char *fmt, ...);
int  dn_buf_reserve(DnBuf *b, size_t extra);
void dn_buf_clear(DnBuf *b);                              /* n = 0, keeps the memory */
char *dn_buf_take(DnBuf *b);                              /* the text (never NULL unless oom), b emptied */
void dn_buf_free(DnBuf *b);
const char *dn_buf_str(const DnBuf *b);                   /* "" while empty */

/* ---- strings */
int  dn_lower(int c);                        /* ASCII only */
int  dn_upper(int c);
int  dn_casecmp(const char *a, const char *b);            /* ASCII case-insensitive */
int  dn_ncasecmp(const char *a, const char *b, size_t n);
int  dn_casestarts(const char *s, const char *prefix);    /* s starts with prefix, ASCII case ignored */
const char *dn_casestr(const char *hay, const char *needle);  /* ASCII case-insensitive strstr */
const char *dn_memcasemem(const char *hay, size_t hn, const char *needle, size_t nn);
char *dn_trim(char *s);                      /* spaces and tabs off both ends, in place */
int  dn_is_space(int c);                     /* space, tab, CR, LF */
size_t dn_strlcpy(char *dst, const char *src, size_t cap);

/* ---- UTF-8 */
/* the code point at *p (advancing *p past it); a malformed sequence gives 0xFFFD and advances one byte */
u32  dn_utf8_next(const char **p, const char *end);
int  dn_utf8_put(DnBuf *b, u32 cp);          /* append cp as UTF-8 (U+FFFD for what isn't a character) */
int  dn_utf8_valid(const char *s, size_t n);
size_t dn_utf8_cut(const char *s, size_t n, size_t max);   /* the longest prefix <= max bytes ending on a character */

/* ---- hashing: 64 bits in two halves (no long long needed) */
typedef struct DnHash { u32 a, b; } DnHash;
DnHash dn_hash(const void *data, size_t n);  /* FNV-1a 32 and a second 32-bit mix; {0,0} only for n == 0 */
int    dn_hash_eq(DnHash x, DnHash y);
int    dn_hash_zero(DnHash x);

/* ---- a small random generator (xorshift), for boundaries and Message-IDs; the front end seeds
   it from the clock */
void dn_random_seed(u32 seed);
u32  dn_random(void);

/* ---- big-endian numbers in byte arrays (the store's files) */
u32  dn_get32(const u8 *p);
u16  dn_get16(const u8 *p);
void dn_put32(u8 *p, u32 v);
void dn_put16(u8 *p, u16 v);

#define DN_MIN(a, b) ((a) < (b) ? (a) : (b))
#define DN_MAX(a, b) ((a) > (b) ? (a) : (b))

#endif
