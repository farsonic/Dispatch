/*
 * transfer.h - MIME's content transfer encodings (RFC 2045): base64 and quoted-printable, both ways,
 * and the "Q" encoding of encoded words (RFC 2047 4.2). Decoders take any bytes and never fail but
 * for memory: what is not valid is skipped (base64) or kept as it is (quoted-printable), as mail
 * programs do.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_TRANSFER_H
#define DN_TRANSFER_H

#include "dn.h"

int dn_base64_decode(const char *s, size_t n, DnBuf *out);
/* base64 of data; wrap > 0 breaks lines after wrap characters (76 for MIME) with eol ("\r\n") */
int dn_base64_encode(const void *data, size_t n, int wrap, const char *eol, DnBuf *out);

int dn_qp_decode(const char *s, size_t n, DnBuf *out);
/* quoted-printable (RFC 2045 6.7): lines at most 76, soft breaks "=", spaces at line ends and
   "From " at line starts encoded; binary: line ends are data too (encoded as =0D=0A) */
int dn_qp_encode(const char *s, size_t n, int binary, const char *eol, DnBuf *out);

/* RFC 2047 "Q": '_' is a space, =XX a byte */
int dn_q_decode(const char *s, size_t n, DnBuf *out);

/* the transfer encodings by name */
enum { CTE_7BIT, CTE_8BIT, CTE_BINARY, CTE_QP, CTE_BASE64, CTE_UUENCODE, CTE_OTHER };
int dn_cte_id(const char *name);        /* CTE_7BIT for NULL/empty */
/* data in transfer encoding cte, decoded (7bit/8bit/binary/other: as they are; x-uuencode decoded) */
int dn_cte_decode(int cte, const char *s, size_t n, DnBuf *out);

#endif
