/* tls_amissl.h - TLS for amiga/net_amiga.c through AmiSSL v5 (OpenSSL 3's API). Built for real
 * with -DDN_AMISSL and the AmiSSL SDK's include drawer (build.sh: AMISSL_SDK); without it every
 * secure connection fails with DN_ENOTLS. After Seafarer's core/sys/amiga/tls_amissl.c.
 * SPDX-License-Identifier: GPL-2.0-only */
#ifndef DN_TLS_AMISSL_H
#define DN_TLS_AMISSL_H
#include <stddef.h>

typedef struct DnTls DnTls;

int  dn_tls_lib_open(void);          /* AmiSSL opened (once): DN_OK or DN_ENOTLS */
void dn_tls_lib_close(void);
DnTls *dn_tls_new(long fd, const char *host, int verify);   /* NULL: out of memory */
int  dn_tls_handshake(DnTls *t, char *err, size_t cap);      /* DN_OK, DN_EAGAIN or DN_ETLS (err says why) */
int  dn_tls_send(DnTls *t, const void *buf, size_t n);       /* bytes, 0 would block, or an error */
int  dn_tls_recv(DnTls *t, void *buf, size_t n);             /* bytes, DN_EAGAIN, DN_ECLOSED or an error */
int  dn_tls_pending(DnTls *t);
void dn_tls_free(DnTls *t);
#endif
