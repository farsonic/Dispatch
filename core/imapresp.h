/*
 * imapresp.h - IMAP server responses (RFC 3501 / RFC 9051) read from the wire and parsed into a
 * tree of values: atoms, numbers, quoted strings, literals ({n} and {n+}), NIL and lists, with
 * FETCH's section atoms (BODY[HEADER.FIELDS (A B)]<0>) kept whole and the response code of a
 * status response ([UIDVALIDITY 3], [APPENDUID 9 12] ...) parsed apart.
 *
 * What servers send is hostile: every response is bounded (line length, literal size, the whole
 * response, list depth, number of values), and the parser takes any bytes (tests/fuzz.c).
 * Reading is non-blocking: dn_iread keeps what came so far and says DN_EAGAIN until a whole
 * response (its lines and literals) is there.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_IMAPRESP_H
#define DN_IMAPRESP_H

#include "net.h"

#define DN_IMAP_MAX_LINE    (1024 * 1024)        /* one line of a response */
#define DN_IMAP_MAX_LITERAL (48u * 1024 * 1024)  /* one literal (a message) */
#define DN_IMAP_MAX_RESP    (64u * 1024 * 1024)  /* a response, literals and all */
#define DN_IMAP_MAX_DEPTH   48                   /* lists in lists (BODYSTRUCTURE) */
#define DN_IMAP_MAX_VALUES  250000               /* values in one response */

enum { IV_ATOM, IV_NUM, IV_STR, IV_NIL, IV_LIST };
/* a value: s/len its text (an atom as written, a string's contents without quotes or escapes,
   a literal's bytes), kids of a list by index (first, then next ...; -1 ends) */
typedef struct DnIVal { int type; const char *s; u32 len; int first, next, nkid; } DnIVal;

enum { IR_UNTAGGED, IR_TAGGED, IR_CONT };
enum { IS_NONE, IS_OK, IS_NO, IS_BAD, IS_BYE, IS_PREAUTH };

typedef struct DnIResp {
  int kind;                   /* IR_ */
  char tag[24];               /* a tagged response's tag */
  int status;                 /* IS_ for OK/NO/BAD/BYE/PREAUTH, else IS_NONE */
  int has_num; u32 num;       /* "* 12 EXISTS": 12 */
  char key[32];               /* upper case: EXISTS, FETCH, CAPABILITY, LIST, SEARCH ... ("" for a status) */
  char code[32];              /* a status's response code, upper case: UIDVALIDITY, APPENDUID ... */
  int codev;                  /* the code's arguments: a list value (-1 none) */
  char *text;                 /* the human-readable rest (status responses, continuation): new string */
  int args;                   /* what follows the keyword: a list value */
  DnIVal *v; int nv, vcap;
  char *strs;                 /* strings with escapes undone live here */
  size_t nstrs, strscap;
} DnIResp;

/* reading a response off a connection, bit by bit */
typedef struct DnIRead {
  DnBuf raw;                  /* the response as received: lines with CRLF and literals */
  DnBuf line;
  u32 lit_need;               /* bytes of a literal still to come */
  int have;                   /* raw holds a whole response */
} DnIRead;

void dn_iread_init(DnIRead *rd);
void dn_iread_free(DnIRead *rd);
/* the next whole response into rd->raw (DN_OK), DN_EAGAIN (timeout 0: not all there yet), or an
   error (DN_ELIMIT past a bound, DN_ECLOSED ...). Call dn_iread_next before reading another */
int  dn_iread(DnConn *c, DnIRead *rd, int timeout_ms);
void dn_iread_next(DnIRead *rd);

/* parse one response (as on the wire: CRLF lines, literals after their {n}); DN_OK, DN_EFORMAT
   (not IMAP), DN_ELIMIT, DN_ENOMEM. r is reset first; free with dn_iresp_free */
int  dn_iresp_parse(const char *raw, size_t n, DnIResp *r);
void dn_iresp_init(DnIResp *r);
void dn_iresp_free(DnIResp *r);

/* walking the values */
const DnIVal *dn_ival(const DnIResp *r, int i);          /* NULL for -1 */
const DnIVal *dn_ikid(const DnIResp *r, const DnIVal *list, int k);   /* k-th of a list, NULL past the end */
int  dn_ival_is(const DnIVal *v, const char *atom);     /* an atom (or string) equal to this, case ignored */
int  dn_ival_u32(const DnIVal *v, u32 *out);            /* a number that fits in 32 bits */
char *dn_ival_dup(const DnIVal *v);                      /* its text as a new string ("" for NIL) */
/* in a FETCH's list of name/value pairs, the value after the name (UID, FLAGS, BODY[HEADER] ...) */
const DnIVal *dn_ifetch_get(const DnIResp *r, const char *name);

/* ---- sets of UIDs ("1:5,7,9:*"): ranges, at most DN_UIDSET_MAX */
#define DN_UIDSET_MAX 4096
typedef struct DnUidSet { u32 (*r)[2]; int n; } DnUidSet;
int  dn_uidset_parse(const char *s, size_t n, DnUidSet *out);   /* '*' reads as 0xFFFFFFFF */
void dn_uidset_free(DnUidSet *u);
int  dn_uidset_has(const DnUidSet *u, u32 uid);
u32  dn_uidset_count(const DnUidSet *u);
u32  dn_uidset_nth(const DnUidSet *u, u32 k);           /* the k-th uid in order of the text (0 past the end) */
/* uids (sorted ascending) written as a set, as many from *from on as fit in max bytes; *from moved on */
int  dn_uidset_write(const u32 *uids, int n, int *from, size_t max, DnBuf *out);

#endif
