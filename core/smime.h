/*
 * smime.h - S/MIME signatures checked (RFC 8551, RFC 1847's multipart/signed with an
 * application/pkcs7-signature part): the signed part's bytes against the CMS SignedData, with
 * Folio's core/pki.c (RSA and ECDSA, X.509, CMS; copied in). Offline: no revocation lists, no
 * OCSP; a certificate is "trusted" only when it chains to one the user gave (Dispatch has no
 * store of authorities yet), else it says the chain isn't known. OpenPGP isn't checked (the
 * message is only marked signed).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_SMIME_H
#define DN_SMIME_H

#include "mime.h"

enum { DN_SIG_NONE, DN_SIG_SMIME, DN_SIG_PGP };
typedef struct DnSigInfo {
  int kind;                   /* DN_SIG_ */
  int ok;                     /* 1 the signature checks (the message is as it was signed), 0 it doesn't, -1 couldn't tell */
  int chain;                  /* pki.h's CHAIN_ (CHAIN_SELF, CHAIN_INCOMPLETE ... CHAIN_TRUSTED) */
  int time_ok;                /* the certificate was valid when it was signed (or now): 1, 0, -1 */
  char signer[96], issuer[96];
  char why[160];              /* what couldn't be checked (English) */
} DnSigInfo;

/* m (parsed from raw) looked at for a signature: DN_OK with out filled (kind NONE when there is none);
   now: YYYYMMDDHHMMSS, for a signature without a signing time */
int dn_smime_check(const DnMime *m, const char *now, DnSigInfo *out);

#endif
