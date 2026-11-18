/*
 * tls_amissl.c - TLS on AmiSSL v5 (amisslmaster.library; the OpenSSL 3 API), non-blocking: the
 * socket is already FIONBIO, so SSL_* calls say WANT_READ/WANT_WRITE instead of waiting.
 * TLS 1.2 at least; the server's chain is checked against AmiSSL's certificates (AmiSSL:Certs,
 * SSL_CTX_set_default_verify_paths) and its name against the host (SSL_set1_host), unless the
 * account says not to (tls.verify=0). SNI is sent. After Seafarer's tls_amissl.c (GPL-2.0).
 *
 * The AmiSSL SDK (Apache-2.0 OpenSSL headers, AmiSSL's own) is not in this repository: build.sh
 * points at it with AMISSL_SDK and compiles this file with -DDN_AMISSL -O3 (-O3 lets vbcc drop
 * OpenSSL's unused static inline functions: the SDK's README, "VBCC issues").
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include "../core/dn.h"
#include "tls_amissl.h"
#include "lang.h"

#ifdef DN_AMISSL
#include <exec/types.h>
#include <proto/exec.h>
#include <utility/tagitem.h>
#include <proto/amisslmaster.h>
#include <proto/amissl.h>
#include <libraries/amisslmaster.h>
#include <libraries/amissl.h>
#include <amissl/amissl.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/x509v3.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>

extern struct Library *SocketBase;     /* net_amiga.c */
struct Library *AmiSSLMasterBase, *AmiSSLBase, *AmiSSLExtBase;

struct DnTls { SSL *ssl; };

static SSL_CTX *ctx_verify, *ctx_any;

static SSL_CTX *ctx(int verify)
{
  SSL_CTX **pc = verify ? &ctx_verify : &ctx_any;
  if (!*pc) {
    if (!(*pc = SSL_CTX_new(TLS_client_method()))) return NULL;
    SSL_CTX_set_min_proto_version(*pc, TLS1_2_VERSION);
    SSL_CTX_set_mode(*pc, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    if (verify) {
      SSL_CTX_set_verify(*pc, SSL_VERIFY_PEER, NULL);
      SSL_CTX_set_default_verify_paths(*pc);
      /* (round 4) and certificates of the user's own in PROGDIR:Certs (hashed names, as AmiSSL:Certs
         has them: a company's or a test server's authority), also where AmiSSL: isn't assigned */
      SSL_CTX_load_verify_locations(*pc, NULL, "PROGDIR:Certs");
    } else SSL_CTX_set_verify(*pc, SSL_VERIFY_NONE, NULL);
  }
  return *pc;
}

int dn_tls_lib_open(void)
{
  if (AmiSSLBase) return DN_OK;
  if (!SocketBase) return DN_ENONET;
  if (!(AmiSSLMasterBase = OpenLibrary((STRPTR)"amisslmaster.library", AMISSLMASTER_MIN_VERSION))) return DN_ENOTLS;
  if (OpenAmiSSLTags(AMISSL_CURRENT_VERSION,
                     AmiSSL_UsesOpenSSLStructs, FALSE,
                     AmiSSL_GetAmiSSLBase, &AmiSSLBase,
                     AmiSSL_GetAmiSSLExtBase, &AmiSSLExtBase,
                     AmiSSL_SocketBase, SocketBase,
                     AmiSSL_ErrNoPtr, &errno,
                     TAG_DONE) != 0) {
    CloseLibrary(AmiSSLMasterBase);
    AmiSSLMasterBase = NULL;
    AmiSSLBase = NULL;
    return DN_ENOTLS;
  }
  return DN_OK;
}

void dn_tls_lib_close(void)
{
  if (AmiSSLBase) {
    if (ctx_verify) SSL_CTX_free(ctx_verify);
    if (ctx_any) SSL_CTX_free(ctx_any);
    ctx_verify = ctx_any = NULL;
    CloseAmiSSL();
    AmiSSLBase = NULL;
  }
  if (AmiSSLMasterBase) { CloseLibrary(AmiSSLMasterBase); AmiSSLMasterBase = NULL; }
}

DnTls *dn_tls_new(long fd, const char *host, int verify)
{
  SSL_CTX *c = ctx(verify);
  DnTls *t;
  if (!c || !(t = (DnTls *)dn_calloc(1, sizeof *t))) return NULL;
  if (!(t->ssl = SSL_new(c))) { dn_free(t); return NULL; }
  SSL_set_fd(t->ssl, (int)fd);
  SSL_set_tlsext_host_name(t->ssl, (char *)host);
  if (verify) SSL_set1_host(t->ssl, host);
  SSL_set_connect_state(t->ssl);
  return t;
}

int dn_tls_handshake(DnTls *t, char *err, size_t cap)
{
  int r = SSL_do_handshake(t->ssl), e;
  if (r == 1) return DN_OK;
  e = SSL_get_error(t->ssl, r);
  if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) return DN_EAGAIN;
  if (err && cap) {
    long v = SSL_get_verify_result(t->ssl);
    if (v != X509_V_OK) snprintf(err, cap, tr("The server's certificate was not accepted: %s"), X509_verify_cert_error_string(v));
    else {
      char e2[120];
      ERR_error_string_n(ERR_get_error(), e2, sizeof e2);
      snprintf(err, cap, tr("The secure connection failed: %s"), e2);
    }
  }
  return DN_ETLS;
}

int dn_tls_send(DnTls *t, const void *buf, size_t n)
{
  int r = SSL_write(t->ssl, buf, (int)n), e;
  if (r > 0) return r;
  e = SSL_get_error(t->ssl, r);
  if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) return 0;
  return DN_ECONNRESET;
}

int dn_tls_recv(DnTls *t, void *buf, size_t n)
{
  int r = SSL_read(t->ssl, buf, (int)n), e;
  if (r > 0) return r;
  e = SSL_get_error(t->ssl, r);
  if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) return DN_EAGAIN;
  if (e == SSL_ERROR_ZERO_RETURN) return DN_ECLOSED;
  if (e == SSL_ERROR_SYSCALL && !ERR_peek_error()) return DN_ECLOSED;
  return DN_ECONNRESET;
}

int dn_tls_pending(DnTls *t) { return SSL_pending(t->ssl); }

void dn_tls_free(DnTls *t)
{
  if (!t) return;
  SSL_shutdown(t->ssl);
  SSL_free(t->ssl);
  dn_free(t);
}

#else  /* built without the AmiSSL SDK: no TLS, so no mail servers (Dispatch speaks to none in the clear) */

int dn_tls_lib_open(void) { return DN_ENOTLS; }
void dn_tls_lib_close(void) { }
DnTls *dn_tls_new(long fd, const char *host, int verify) { return NULL; }
int dn_tls_handshake(DnTls *t, char *err, size_t cap) { return DN_ENOTLS; }
int dn_tls_send(DnTls *t, const void *buf, size_t n) { return DN_ENOTLS; }
int dn_tls_recv(DnTls *t, void *buf, size_t n) { return DN_ENOTLS; }
int dn_tls_pending(DnTls *t) { return 0; }
void dn_tls_free(DnTls *t) { }

#endif
