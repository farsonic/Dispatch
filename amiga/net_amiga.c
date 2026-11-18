/*
 * net_amiga.c - core/net.h on the Amiga. For now a stub whose connections fail with DN_ENONET,
 * so the rest links; phase 2 (the protocols) fills it in from Seafarer's
 * core/sys/amiga/net_amiga.c (bsdsocket.library opened by the process that uses it, FIONBIO
 * sockets, WaitSelect with the break signal for DnConnOps.wait, gethostbyname for names) and
 * core/sys/amiga/tls_amissl.c (AmiSSL v5 through amisslmaster.library: OpenAmiSSLTags with
 * AmiSSL_SocketBase and AmiSSL_ErrNoPtr, one SSL_CTX with TLS 1.2 at least, SSL_set1_host and
 * the certificates in AmiSSL:Certs; DN_ENOTLS when AmiSSL is not installed). The SDK is in
 * /home/user/farsonic/voyage/third_party/amissl-sdk; build with -DDN_AMISSL and its include path.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include "net_amiga.h"

static int a_open(DnNet *net, const char *host, u16 port, const DnNetOpts *o, DnConn **out)
{
  (void)net; (void)host; (void)port; (void)o;
  *out = 0;
  return DN_ENONET;
}

static DnNet amiga_net = { "bsdsocket.library", a_open, 0 };
DnNet *dn_amiga_net(void) { return &amiga_net; }
