/* test_tnef.c - (round 4) the files inside a winmail.dat (core/tnef.c): titles, the long name of the
 * MAPI properties, data, a bad checksum passed over, cut and hostile input refused or cut short.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "../core/tnef.h"

static void tn_attr(DnBuf *b, int level, u32 id, const void *data, u32 len)
{
  unsigned char h[9];
  const unsigned char *p = (const unsigned char *)data;
  u32 i;
  u16 sum = 0;
  h[0] = (unsigned char)level;
  h[1] = (unsigned char)id; h[2] = (unsigned char)(id >> 8); h[3] = (unsigned char)(id >> 16); h[4] = (unsigned char)(id >> 24);
  h[5] = (unsigned char)len; h[6] = (unsigned char)(len >> 8); h[7] = (unsigned char)(len >> 16); h[8] = (unsigned char)(len >> 24);
  dn_buf_add(b, h, 9);
  dn_buf_add(b, data, len);
  for (i = 0; i < len; i++) sum = (u16)(sum + p[i]);
  dn_buf_addc(b, sum & 0xFF); dn_buf_addc(b, sum >> 8);
}

TEST(tnef_files)
{
  DnBuf b;
  DnTnefFile *f;
  int n;
  static const unsigned char sig[6] = { 0x78, 0x9F, 0x3E, 0x22, 0x01, 0x00 };
  static const unsigned char rend[14] = { 1, 0, 0xFF, 0xFF, 0xFF, 0xFF };
  /* MAPI properties: one, PR_ATTACH_LONG_FILENAME as UTF-16 "Long name.txt" */
  unsigned char props[64];
  const char *ln = "Long name.txt";
  int i, k = 0;
  props[k++] = 1; props[k++] = 0; props[k++] = 0; props[k++] = 0;
  props[k++] = 0x1F; props[k++] = 0x00; props[k++] = 0x07; props[k++] = 0x37;
  props[k++] = 1; props[k++] = 0; props[k++] = 0; props[k++] = 0;
  props[k++] = 28; props[k++] = 0; props[k++] = 0; props[k++] = 0;
  for (i = 0; i < 14; i++) { props[k++] = (unsigned char)(i < 13 ? ln[i] : 0); props[k++] = 0; }
  dn_buf_init(&b);
  dn_buf_add(&b, sig, 6);
  tn_attr(&b, 1, 0x00089006u, "\x00\x00\x01\x00", 4);          /* attTnefVersion */
  tn_attr(&b, 2, 0x00069002u, rend, 14);
  tn_attr(&b, 2, 0x00018010u, "hello.txt", 10);
  tn_attr(&b, 2, 0x0006800Fu, "Hello world", 11);
  tn_attr(&b, 2, 0x00069002u, rend, 14);
  tn_attr(&b, 2, 0x00018010u, "LONGNA~1.TXT", 13);
  tn_attr(&b, 2, 0x0006800Fu, "Second", 6);
  tn_attr(&b, 2, 0x00069005u, props, (u32)k);
  CHECK(dn_tnef_sniff(b.p, b.n));
  CHECK_INT(dn_tnef_files(b.p, b.n, &f, &n), DN_OK);
  CHECK_INT(n, 2);
  if (n == 2) {
    CHECK_STR(f[0].name, "hello.txt");
    CHECK(f[0].n == 11 && !memcmp(b.p + f[0].off, "Hello world", 11));
    CHECK_STR(f[1].name, "Long name.txt");
    CHECK(f[1].n == 6 && !memcmp(b.p + f[1].off, "Second", 6));
  }
  dn_tnef_free(f, n);
  /* a bad checksum: that attribute isn't taken (the file has no data, so it isn't listed) */
  {
    DnBuf c;
    dn_buf_init(&c);
    dn_buf_add(&c, sig, 6);
    tn_attr(&c, 2, 0x00069002u, rend, 14);
    tn_attr(&c, 2, 0x0006800Fu, "Bad", 3);
    c.p[c.n - 1] ^= 0x55;
    CHECK_INT(dn_tnef_files(c.p, c.n, &f, &n), DN_OK);
    CHECK_INT(n, 0);
    dn_tnef_free(f, n);
    dn_buf_free(&c);
  }
  /* cut anywhere: never past the end */
  for (i = 0; i < (int)b.n; i += 3) { if (dn_tnef_files(b.p, (size_t)i, &f, &n) == DN_OK) dn_tnef_free(f, n); }
  CHECK_INT(dn_tnef_files("not tnef", 8, &f, &n), DN_EFORMAT);
  {
    char *x = dn_part_filename_of("../../S/Startup-Sequence");
    CHECK(x && !strchr(x, '/') && !strchr(x, ':'));
    dn_free(x);
  }
  dn_buf_free(&b);
}

static void tnef_tests(void)
{
  RUN(tnef_files);
}
