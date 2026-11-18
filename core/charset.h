/*
 * charset.h - character sets into UTF-8 (everything the core keeps is UTF-8), UTF-8 into Latin-1
 * for the Amiga's fonts, folding for search, and UTF-7 (RFC 2152, and IMAP's modified form for
 * folder names, RFC 3501 5.1.3).
 *
 * Names are matched as WHATWG's Encoding Standard labels them, case, '-', '_' and spaces ignored
 * ("ISO_8859-1", "latin1", "cp1252" ...). As browsers and MailCraft do: ISO-8859-1 and US-ASCII are
 * read as Windows-1252 (mail labelled Latin-1 often has curly quotes in 0x80-0x9F), ISO-8859-11 as
 * Windows-874, GB2312 as GBK, Big5 as Windows-950, EUC-KR as Windows-949, Shift_JIS as Windows-932.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_CHARSET_H
#define DN_CHARSET_H

#include "dn.h"

enum {
  CS_UNKNOWN = -1,
  CS_UTF8 = 0, CS_WIN1252, CS_ISO8859_2, CS_ISO8859_3, CS_ISO8859_4, CS_ISO8859_5, CS_ISO8859_6,
  CS_ISO8859_7, CS_ISO8859_8, CS_ISO8859_9, CS_ISO8859_10, CS_ISO8859_13, CS_ISO8859_14,
  CS_ISO8859_15, CS_ISO8859_16, CS_WIN1250, CS_WIN1251, CS_WIN1253, CS_WIN1254, CS_WIN1255,
  CS_WIN1256, CS_WIN1257, CS_WIN1258, CS_KOI8R, CS_KOI8U, CS_IBM437, CS_IBM850, CS_IBM852,
  CS_IBM866, CS_MACROMAN, CS_WIN874, CS_SHIFTJIS, CS_EUCJP, CS_ISO2022JP, CS_GBK, CS_BIG5,
  CS_EUCKR, CS_UTF16, CS_UTF16LE, CS_UTF16BE, CS_UTF7, CS_LATIN1_STRICT,
  CS_COUNT
};

int  dn_charset_id(const char *name);         /* CS_ for a MIME charset name, CS_UNKNOWN if none */
const char *dn_charset_name(int id);          /* the name Dispatch writes ("UTF-8", "windows-1252" ...) */

/* bytes in charset id appended to out as UTF-8 (malformed input as U+FFFD; never fails but for
   memory). CS_UNKNOWN: UTF-8 if the bytes are valid UTF-8, else Windows-1252 */
int  dn_decode_id(int id, const char *src, size_t n, DnBuf *out);
/* the same by name: NULL or "" or a name not known is CS_UNKNOWN's guess */
int  dn_decode(const char *charset, const char *src, size_t n, DnBuf *out);

/* UTF-8 for the Amiga's Latin-1 fonts: Latin-1 letters as they are; others by a stand-in (curly
   quotes as straight ones, dashes as '-', the euro as "EUR", letters with accents Latin-1 lacks
   without them, Cyrillic and Greek in Latin letters, zero-width characters left out), '?' when
   there is none. C1 controls (U+0080-U+009F) become '?' */
int  dn_utf8_to_latin1(const char *s, size_t n, DnBuf *out);
char *dn_latin1_dup(const char *utf8);        /* the same into a new string (NULL: out of memory) */
int  dn_latin1_to_utf8(const char *s, size_t n, DnBuf *out);   /* what the Amiga user types, into UTF-8 */
char *dn_utf8_dup_latin1(const char *latin1); /* the same into a new string */
/* one code point's Latin-1 stand-in, written to out (up to 7 bytes and a NUL); its length */
int  dn_cp_latin1(u32 cp, char *out);

/* text folded for search: lower case, accents off (é -> e, ß -> ss, Æ -> ae, Č -> c), Cyrillic and
   Greek in lower case; UTF-8 in, UTF-8 out */
int  dn_fold(const char *s, size_t n, DnBuf *out);
u32  dn_fold_cp(u32 cp, char *extra);         /* one code point folded; a second letter (ß: 's') in *extra, else 0 */

/* IMAP's modified UTF-7 (folder names on the server) to and from UTF-8 */
int  dn_mutf7_decode(const char *s, size_t n, DnBuf *out);
int  dn_mutf7_encode(const char *utf8, size_t n, DnBuf *out);

#endif
