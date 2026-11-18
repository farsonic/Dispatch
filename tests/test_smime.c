/* test_smime.c - (round 4) S/MIME signatures checked (core/smime.c on Folio's core/pki.c): a
 * message signed by openssl at test time (a key and certificate made in TMP, never kept) checks,
 * and the same message changed after signing doesn't; an OpenPGP one is only named. Skipped where
 * there is no shell or no openssl. SPDX-License-Identifier: GPL-2.0-only */
#include "../core/smime.h"
#include "../core/pki.h"

TEST(smime_signatures)
{
#ifdef T_NOSHELL
  printf("   (smime: skipped, no shell)\n");
#else
  char cmd[2400], dir[600];
  char *signed_, *full;
  size_t n;
  DnMime m;
  DnSigInfo si;
  snprintf(dir, sizeof dir, "%s", t_path("smime"));
  snprintf(cmd, sizeof cmd, "mkdir -p '%s' && cd '%s' && openssl req -x509 -newkey rsa:2048 -nodes -keyout k.pem -out c.pem -days 1 -subj '/CN=Ada Example/O=Example' >/dev/null 2>&1 && "
           "printf 'Content-Type: text/plain; charset=us-ascii\\r\\n\\r\\nHello signed world.\\r\\n' > msg.txt && "
           "openssl smime -sign -in msg.txt -signer c.pem -inkey k.pem -out signed.eml -crlfeol >/dev/null 2>&1", dir, dir);
  if (system(cmd) != 0) { printf("   (smime: skipped, no openssl)\n"); return; }
  snprintf(cmd, sizeof cmd, "%s/signed.eml", dir);
  if (!(signed_ = t_slurp(cmd, &n))) { CHECK(0); return; }
  {
    DnBuf b;
    dn_buf_init(&b);
    dn_buf_adds(&b, "From: Ada <ada@example.com>\r\nTo: bob@example.org\r\nSubject: Signed\r\n");
    dn_buf_add(&b, signed_, n);
    full = dn_buf_take(&b);
  }
  CHECK_INT(dn_mime_parse(full, strlen(full), &m), DN_OK);
  CHECK_INT(dn_smime_check(&m, "20261118120000", &si), DN_OK);
  CHECK_INT(si.kind, DN_SIG_SMIME);
  CHECK_INT(si.ok, 1);
  CHECK_STR(si.signer, "Ada Example");
  CHECK(si.chain == CHAIN_SELF || si.chain == CHAIN_INCOMPLETE);
  dn_mime_free(&m);
  /* changed after it was signed */
  {
    char *h = strstr(full, "Hello signed");
    if (h) h[0] = 'J';
    CHECK_INT(dn_mime_parse(full, strlen(full), &m), DN_OK);
    CHECK_INT(dn_smime_check(&m, "20261118120000", &si), DN_OK);
    CHECK_INT(si.ok, 0);
    dn_mime_free(&m);
  }
  dn_free(full);
  dn_free(signed_);
  /* OpenPGP: named, not checked; plain mail: nothing */
  {
    const char *pgp = "Content-Type: multipart/signed; boundary=b; protocol=\"application/pgp-signature\"\r\n\r\n--b\r\nContent-Type: text/plain\r\n\r\nHi\r\n--b\r\n"
                      "Content-Type: application/pgp-signature\r\n\r\n-----BEGIN PGP SIGNATURE-----\r\nx\r\n-----END PGP SIGNATURE-----\r\n--b--\r\n";
    CHECK_INT(dn_mime_parse(pgp, strlen(pgp), &m), DN_OK);
    dn_smime_check(&m, NULL, &si);
    CHECK_INT(si.kind, DN_SIG_PGP);
    dn_mime_free(&m);
    CHECK_INT(dn_mime_parse("Subject: x\r\n\r\nplain\r\n", 22, &m), DN_OK);
    dn_smime_check(&m, NULL, &si);
    CHECK_INT(si.kind, DN_SIG_NONE);
    dn_mime_free(&m);
  }
#endif
}

static void smime_tests(void)
{
  RUN(smime_signatures);
}
