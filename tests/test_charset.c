/* test_charset.c - core/charset.c: decoding every character set into UTF-8, Latin-1 stand-ins,
 * folding for search, IMAP's modified UTF-7 */
#include "cs_samples.h"

static char *dec(const char *cs, const char *s, size_t n)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_decode(cs, s, n, &b);
  return dn_buf_take(&b);
}

TEST(charset_names)
{
  CHECK_INT(dn_charset_id("UTF-8"), CS_UTF8);
  CHECK_INT(dn_charset_id("utf8"), CS_UTF8);
  CHECK_INT(dn_charset_id("ISO_8859-1"), CS_WIN1252);
  CHECK_INT(dn_charset_id("us-ascii"), CS_WIN1252);
  CHECK_INT(dn_charset_id("Latin2"), CS_ISO8859_2);
  CHECK_INT(dn_charset_id("latin10"), CS_ISO8859_16);
  CHECK_INT(dn_charset_id("\"windows-1251\""), CS_WIN1251);
  CHECK_INT(dn_charset_id("x-sjis"), CS_SHIFTJIS);
  CHECK_INT(dn_charset_id("ks_c_5601-1987"), CS_EUCKR);
  CHECK_INT(dn_charset_id("gb2312"), CS_GBK);
  CHECK_INT(dn_charset_id("x-unknown-thing"), CS_UNKNOWN);
  CHECK_INT(dn_charset_id("a-name-far-too-long-to-be-any-character-set-at-all"), CS_UNKNOWN);
  CHECK_STR(dn_charset_name(CS_ISO2022JP), "ISO-2022-JP");
}

TEST(charset_samples)
{
  size_t i;
  for (i = 0; i < sizeof cs_samples / sizeof cs_samples[0]; i++) {
    char *s = dec(cs_samples[i].cs, cs_samples[i].in, cs_samples[i].n);
    t_name = cs_samples[i].cs;
    CHECK_STR(s, cs_samples[i].utf8);
    dn_free(s);
  }
  t_name = "charset_samples";
}

TEST(charset_guess_and_damage)
{
  char *s;
  /* no charset: UTF-8 when it is valid, else Windows-1252 */
  s = dec(NULL, "caf\303\251", 5); CHECK_STR(s, "caf\303\251"); dn_free(s);
  s = dec("", "caf\351", 4); CHECK_STR(s, "caf\303\251"); dn_free(s);
  s = dec("x-made-up", "\223hi\224", 4); CHECK_STR(s, "\342\200\234hi\342\200\235"); dn_free(s);
  /* labelled UTF-8 with a bad byte: U+FFFD, the rest kept; a byte order mark dropped */
  s = dec("utf-8", "a\377b", 3); CHECK_STR(s, "a\357\277\275b"); dn_free(s);
  s = dec("utf-8", "\357\273\277x", 4); CHECK_STR(s, "x"); dn_free(s);
  /* cut two-byte sequences at the end */
  s = dec("Shift_JIS", "a\202", 2); CHECK_STR(s, "a\357\277\275"); dn_free(s);
  s = dec("GBK", "\304", 1); CHECK_STR(s, "\357\277\275"); dn_free(s);
  s = dec("Big5", "\244", 1); CHECK_STR(s, "\357\277\275"); dn_free(s);
  s = dec("EUC-KR", "\260", 1); CHECK_STR(s, "\357\277\275"); dn_free(s);
  s = dec("EUC-JP", "\244", 1); CHECK_STR(s, "\357\277\275"); dn_free(s);
  s = dec("UTF-16LE", "a\000b", 3); CHECK_STR(s, "a\357\277\275"); dn_free(s);
  /* a lone surrogate in UTF-16 */
  s = dec("UTF-16BE", "\330\000\000a", 4); CHECK_STR(s, "\357\277\275a"); dn_free(s);
  /* ISO-2022-JP returns to ASCII at a line end */
  s = dec("ISO-2022-JP", "\033$B$3\nab", 8); CHECK_STR(s, "\343\201\223\nab"); dn_free(s);
  /* Windows-1252's holes are C1 controls, as WHATWG has them */
  s = dec("windows-1252", "\201", 1); CHECK_STR(s, "\302\201"); dn_free(s);
}

TEST(latin1_standins)
{
  char *s;
  s = dn_latin1_dup("Za\305\274\303\263\305\202\304\207 \320\237\321\200\320\270\320\262\320\265\321\202 \316\232\316\261\316\273\316\267\316\274\316\255\317\201\316\261 \342\200\234q\342\200\235 \342\200\223 \342\202\254");
  CHECK_STR(s, "Zaz\363lc Privet Kalimera \"q\" - EUR");
  dn_free(s);
  s = dn_latin1_dup("caf\303\251 \305\223uvre \342\200\246 \341\272\277 \344\270\255 \342\200\213x\302\205");
  CHECK_STR(s, "caf\351 oeuvre ... \352 ? x?");
  dn_free(s);
  s = dn_utf8_dup_latin1("caf\351");
  CHECK_STR(s, "caf\303\251");
  dn_free(s);
}

TEST(folding)
{
  DnBuf b;
  const char *t = "Gvo\305\276\304\221ar CAF\303\211 Stra\303\237e \303\206ON \320\237\320\240\320\230\320\222\320\225\320\242 \316\243\316\237\316\243";
  dn_buf_init(&b);
  dn_fold(t, strlen(t), &b);
  CHECK_STR(dn_buf_str(&b), "gvozdar cafe strasse aeon \320\277\321\200\320\270\320\262\320\265\321\202 \317\203\316\277\317\203");
  dn_buf_clear(&b);
  dn_fold("e\314\201", 3, &b);   /* e and a combining acute: the accent goes */
  CHECK_STR(dn_buf_str(&b), "e");
  dn_buf_free(&b);
}

TEST(modified_utf7)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_mutf7_decode("Entw&APw-rfe", strlen("Entw&APw-rfe"), &b);
  CHECK_STR(dn_buf_str(&b), "Entw\303\274rfe");
  dn_buf_clear(&b);
  dn_mutf7_encode("Entw\303\274rfe", strlen("Entw\303\274rfe"), &b);
  CHECK_STR(dn_buf_str(&b), "Entw&APw-rfe");
  dn_buf_clear(&b);
  dn_mutf7_encode("~peter/mail/\345\217\260\345\214\227/\346\227\245\346\234\254\350\252\236", strlen("~peter/mail/\345\217\260\345\214\227/\346\227\245\346\234\254\350\252\236"), &b);
  CHECK_STR(dn_buf_str(&b), "~peter/mail/&U,BTFw-/&ZeVnLIqe-");
  dn_buf_clear(&b);
  dn_mutf7_decode("~peter/mail/&U,BTFw-/&ZeVnLIqe-", strlen("~peter/mail/&U,BTFw-/&ZeVnLIqe-"), &b);
  CHECK_STR(dn_buf_str(&b), "~peter/mail/\345\217\260\345\214\227/\346\227\245\346\234\254\350\252\236");
  dn_buf_clear(&b);
  dn_mutf7_encode("A&B", strlen("A&B"), &b);
  CHECK_STR(dn_buf_str(&b), "A&-B");
  dn_buf_clear(&b);
  dn_mutf7_encode("\360\237\230\200", strlen("\360\237\230\200"), &b);   /* outside the BMP: a surrogate pair */
  CHECK_STR(dn_buf_str(&b), "&2D3eAA-");
  dn_buf_clear(&b);
  dn_mutf7_decode("&2D3eAA-", strlen("&2D3eAA-"), &b);
  CHECK_STR(dn_buf_str(&b), "\360\237\230\200");
  dn_buf_free(&b);
}

/* (round 4) GB18030's four-byte forms: the BMP's through the runs, the planes above by their place */
TEST(gb18030_four_bytes)
{
  DnBuf b;
  dn_buf_init(&b);
  CHECK_INT(dn_decode("gb18030", "\x41\x81\x30\x8b\x37\x81\x30\xd1\x35\x81\x39\xee\x39\x84\x31\xa4\x37\x94\x39\xfc\x36\x90\x30\x81\x30\x5a", 26, &b), DN_OK);
  CHECK_STR(dn_buf_str(&b), "\x41\xc3\xbf\xd0\x82\xe3\x90\x80\xef\xbf\xbd\xf0\x9f\x98\x80\xf0\x90\x80\x80\x5a");
  dn_buf_free(&b);
}

static void charset_tests(void)
{
  RUN(gb18030_four_bytes);
  RUN(charset_names);
  RUN(charset_samples);
  RUN(charset_guess_and_damage);
  RUN(latin1_standins);
  RUN(folding);
  RUN(modified_utf7);
}
