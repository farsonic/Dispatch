/* test_util.c - core/util.c: buffers, strings, UTF-8, hashing, the allocation hook */

TEST(buffers)
{
  DnBuf b;
  char *s;
  int i;
  dn_buf_init(&b);
  CHECK_STR(dn_buf_str(&b), "");
  dn_buf_adds(&b, "Hello");
  dn_buf_addc(&b, ',');
  dn_buf_printf(&b, " %s %d", "world", 42);
  CHECK_STR(dn_buf_str(&b), "Hello, world 42");
  for (i = 0; i < 100; i++) dn_buf_printf(&b, "%0100d", i);
  CHECK_INT(b.n, 15 + 100 * 100);
  dn_buf_clear(&b);
  CHECK_INT(b.n, 0);
  dn_buf_adds(&b, "x");
  s = dn_buf_take(&b);
  CHECK_STR(s, "x");
  CHECK(b.p == NULL);
  dn_free(s);
  /* an empty buffer still gives a string */
  s = dn_buf_take(&b);
  CHECK_STR(s, "");
  dn_free(s);
}

TEST(strings)
{
  char t[32];
  CHECK(dn_casecmp("Subject", "SUBJECT") == 0);
  CHECK(dn_casecmp("a", "b") < 0);
  CHECK(dn_ncasecmp("Content-Type: x", "content-type", 12) == 0);
  CHECK(dn_casestarts("Re: hello", "re:"));
  CHECK(!dn_casestarts("Re", "re:"));
  CHECK(dn_casestr("Hello World", "WORLD") != NULL);
  CHECK(dn_casestr("Hello", "worlds") == NULL);
  strcpy(t, "  padded \t");
  CHECK_STR(dn_trim(t), "padded");
  CHECK_INT(dn_strlcpy(t, "a long string here", 5), 18);
  CHECK_STR(t, "a lo");
}

TEST(utf8)
{
  const char *s = "A\303\251\342\202\254\360\237\230\200", *p = s, *e = s + strlen(s);
  DnBuf b;
  CHECK_INT(dn_utf8_next(&p, e), 'A');
  CHECK_INT(dn_utf8_next(&p, e), 0xE9);
  CHECK_INT(dn_utf8_next(&p, e), 0x20AC);
  CHECK_INT(dn_utf8_next(&p, e), 0x1F600);
  CHECK(p == e);
  /* malformed: a lone continuation byte, an overlong form, a surrogate, a cut sequence */
  p = "\200"; CHECK_INT(dn_utf8_next(&p, p + 1), 0xFFFD);
  p = "\300\201"; CHECK_INT(dn_utf8_next(&p, p + 2), 0xFFFD);
  p = "\355\240\200"; CHECK_INT(dn_utf8_next(&p, p + 3), 0xFFFD);
  p = "\342\202"; CHECK_INT(dn_utf8_next(&p, p + 2), 0xFFFD);
  CHECK(dn_utf8_valid(s, strlen(s)));
  CHECK(!dn_utf8_valid("a\377b", 3));
  CHECK(dn_utf8_valid("\357\277\275", 3));   /* U+FFFD itself is valid */
  dn_buf_init(&b);
  dn_utf8_put(&b, 0xE9); dn_utf8_put(&b, 0x1F600); dn_utf8_put(&b, 0xD800);
  CHECK_STR(dn_buf_str(&b), "\303\251\360\237\230\200\357\277\275");
  dn_buf_free(&b);
  CHECK_INT(dn_utf8_cut("ab\303\251", 4, 3), 2);
  CHECK_INT(dn_utf8_cut("ab\303\251", 4, 4), 4);
}

TEST(hashing)
{
  DnHash a = dn_hash("<a@example.org>", 15), b = dn_hash("<a@example.org>", 15), c = dn_hash("<b@example.org>", 15);
  CHECK(dn_hash_eq(a, b));
  CHECK(!dn_hash_eq(a, c));
  CHECK(dn_hash_zero(dn_hash("", 0)));
  CHECK(!dn_hash_zero(a));
}

TEST(bytes_and_random)
{
  u8 t[4];
  u32 r1, r2;
  dn_put32(t, 0x12345678u);
  CHECK(t[0] == 0x12 && t[3] == 0x78);
  CHECK(dn_get32(t) == 0x12345678u);
  dn_put16(t, 0xBEEF);
  CHECK(dn_get16(t) == 0xBEEF);
  dn_random_seed(7); r1 = dn_random();
  dn_random_seed(7); r2 = dn_random();
  CHECK(r1 == r2);
  CHECK(dn_random() != r1);
}

TEST(alloc_hook)
{
  DnBuf b;
  void *p;
  dn_alloc_fail_after(0);
  p = dn_alloc(10);
  CHECK(p == NULL);
  dn_alloc_fail_after(-1);
  p = dn_alloc(10);
  CHECK(p != NULL);
  dn_free(p);
  dn_buf_init(&b);
  dn_alloc_fail_after(0);
  CHECK(dn_buf_adds(&b, "x") == DN_ENOMEM);
  dn_alloc_fail_after(-1);
  CHECK(b.oom);
  CHECK(dn_buf_adds(&b, "y") == DN_ENOMEM);   /* stays failed */
  CHECK(dn_buf_take(&b) == NULL);
  CHECK_STR(dn_strerror(DN_ENOTLS), "Secure connections need AmiSSL");
}

static void util_tests(void)
{
  RUN(buffers);
  RUN(strings);
  RUN(utf8);
  RUN(hashing);
  RUN(bytes_and_random);
  RUN(alloc_hook);
}
