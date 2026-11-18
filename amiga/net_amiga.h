/* net_amiga.h - core/net.h on the Amiga: bsdsocket.library (Roadshow, AmiTCP, Miami, Genesis)
 * and AmiSSL. See net_amiga.c and tls_amissl.c.
 * SPDX-License-Identifier: GPL-2.0-only */
#ifndef DN_NET_AMIGA_H
#define DN_NET_AMIGA_H
#include "../core/net.h"
/* the network for this process (bsdsocket.library opened the first time: call it from the
   process that runs the protocols); without a TCP/IP stack its connections fail with DN_ENONET */
DnNet *dn_amiga_net(void);
int  dn_amiga_net_ready(void);       /* a TCP/IP stack is there */
void dn_amiga_net_exit(void);        /* AmiSSL and bsdsocket.library closed (at the end) */
#endif
