/*
 * header.h - RFC 5322 message headers: the header block split into fields, values unfolded and
 * decoded (RFC 2047 encoded words; raw 8-bit text as UTF-8 if it is, else Windows-1252), address
 * lists (groups, quoted names, comments, routes), Message-ID lists, and the parameters of
 * Content-Type and Content-Disposition with RFC 2231's continuations and character sets.
 *
 * Everything here takes any bytes and is bounded (DN_MAX_FIELDS fields, DN_MAX_ADDRS addresses,
 * DN_MAX_PARAMS parameters, DN_MAX_IDS ids); what is past a bound is ignored.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_HEADER_H
#define DN_HEADER_H

#include "dn.h"

#define DN_MAX_FIELDS 2000
#define DN_MAX_ADDRS  1000
#define DN_MAX_PARAMS 64
#define DN_MAX_IDS    500

/* one field, as slices of the message: name without the colon, value as written (folded) */
typedef struct DnField { const char *name; size_t nlen; const char *value; size_t vlen; } DnField;
typedef struct DnFields { DnField *f; int n, cap; } DnFields;

/* the fields of the header block at msg; *body is where the body starts (after the blank line, or
   n when there is none). A leading mbox "From " line is skipped. DN_OK or DN_ENOMEM */
int  dn_fields_parse(const char *msg, size_t n, DnFields *out, size_t *body);
void dn_fields_free(DnFields *f);
const DnField *dn_field_find(const DnFields *f, const char *name, int nth);   /* nth from 0 */
/* the value unfolded (line breaks of folding taken out, ends trimmed) but not decoded; new string */
char *dn_field_raw(const DnFields *f, const char *name);
/* the value unfolded and decoded into UTF-8; new string, NULL if the field isn't there */
char *dn_field_text(const DnFields *f, const char *name);

char *dn_unfold(const char *v, size_t n);                     /* new string */
/* text with RFC 2047 encoded words decoded into UTF-8 (adjacent words joined across whitespace,
   a character split between two words of one charset put together again) */
int  dn_words_decode(const char *s, size_t n, DnBuf *out);
char *dn_header_decode(const char *v, size_t n);              /* unfold + decode: new string */

/* ---- addresses */
typedef struct DnAddr { char *name; char *addr; } DnAddr;     /* UTF-8; name "" if none, addr "" for a name alone */
typedef struct DnAddrList { DnAddr *a; int n; } DnAddrList;
int  dn_addr_parse(const char *v, size_t n, DnAddrList *out); /* appends to out */
void dn_addrlist_free(DnAddrList *l);
int  dn_addrlist_add(DnAddrList *l, const char *name, const char *addr);   /* copies both */
/* "Name <addr>" for people to read (just addr without a name, just the name without addr) */
int  dn_addr_display(const DnAddr *a, DnBuf *out);
int  dn_addr_same(const char *a, const char *b);              /* addresses equal, case ignored */
const char *dn_addr_domain(const char *addr);                 /* after the last '@' ("" if none) */

/* ---- Message-IDs: each <...> in v (also bare ones without brackets when that's all there is),
   without the brackets, into out (new strings) */
typedef struct DnIds { char **id; int n; } DnIds;
int  dn_ids_parse(const char *v, size_t n, DnIds *out);
void dn_ids_free(DnIds *ids);

/* ---- Content-Type and similar: the leading token (lower case: "text/plain", "attachment") and
   name=value parameters (names lower case, values decoded: quoted strings, RFC 2231 name*0*= ...
   in their charset, and RFC 2047 words in a quoted value as Outlook writes file names) */
typedef struct DnParam { char *name; char *value; } DnParam;
typedef struct DnParams { char *token; DnParam *p; int n; } DnParams;
int  dn_params_parse(const char *v, size_t n, DnParams *out);
void dn_params_free(DnParams *p);
const char *dn_param(const DnParams *p, const char *name);   /* NULL if not there */

#endif
