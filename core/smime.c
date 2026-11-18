/* smime.c - S/MIME signatures checked (smime.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "smime.h"
#include "transfer.h"
#include "pki.h"

int dn_smime_check(const DnMime *m, const char *now, DnSigInfo *out)
{
  int i, content = -1, sig = -1;
  DnBuf der;
  CmsResult r;
  memset(out, 0, sizeof *out);
  out->ok = -1;
  for (i = 0; i < m->np; i++) {
    const DnPart *p = &m->p[i];
    if (strcmp(p->type, "multipart/signed")) continue;
    {
      int k, first = -1, second = -1;
      for (k = i + 1; k < m->np; k++) if (m->p[k].parent == i) { if (first < 0) first = k; else { second = k; break; } }
      if (first < 0 || second < 0) continue;
      if (!strcmp(m->p[second].type, "application/pkcs7-signature") || !strcmp(m->p[second].type, "application/x-pkcs7-signature")) { content = first; sig = second; break; }
      if (!strcmp(m->p[second].type, "application/pgp-signature")) { out->kind = DN_SIG_PGP; snprintf(out->why, sizeof out->why, "OpenPGP signatures aren't checked"); return DN_OK; }
    }
  }
  if (content < 0) return DN_OK;
  out->kind = DN_SIG_SMIME;
  dn_buf_init(&der);
  if (dn_part_bytes(m, sig, &der) || der.oom || !der.n) { dn_buf_free(&der); snprintf(out->why, sizeof out->why, "the signature can't be read"); return der.oom ? DN_ENOMEM : DN_OK; }
  {
    /* what was signed: the first part whole, its header and body, as it stands between the boundaries */
    const DnPart *c = &m->p[content];
    size_t from = c->hoff, to = c->boff + c->blen;
    memset(&r, 0, sizeof r);
    if (to > m->n || from > to) { dn_buf_free(&der); snprintf(out->why, sizeof out->why, "the signed part can't be found"); return DN_OK; }
    cms_verify((const u8 *)der.p, der.n, (const u8 *)m->raw + from, to - from, NULL, NULL, 0, now, &r);
  }
  dn_buf_free(&der);
  out->ok = r.ok == 1 && r.digest_ok == 1 ? 1 : (r.ok == 0 || r.digest_ok == 0) ? 0 : -1;
  out->chain = r.chain;
  out->time_ok = r.time_ok;
  dn_strlcpy(out->signer, r.signer, sizeof out->signer);
  dn_strlcpy(out->issuer, r.issuer, sizeof out->issuer);
  dn_strlcpy(out->why, r.why, sizeof out->why);
  return DN_OK;
}
