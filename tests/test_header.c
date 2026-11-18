/* test_header.c - core/transfer.c, core/datetime.c and core/header.c */

static char *b64d(const char *s)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_base64_decode(s, strlen(s), &b);
  return dn_buf_take(&b);
}

TEST(base64)
{
  DnBuf b;
  char *s;
  int i;
  char big[300];
  dn_buf_init(&b);
  dn_base64_encode("Man", 3, 0, NULL, &b); CHECK_STR(dn_buf_str(&b), "TWFu"); dn_buf_clear(&b);
  dn_base64_encode("Ma", 2, 0, NULL, &b); CHECK_STR(dn_buf_str(&b), "TWE="); dn_buf_clear(&b);
  dn_base64_encode("M", 1, 0, NULL, &b); CHECK_STR(dn_buf_str(&b), "TQ=="); dn_buf_clear(&b);
  dn_base64_encode("", 0, 76, NULL, &b); CHECK_STR(dn_buf_str(&b), ""); dn_buf_clear(&b);
  for (i = 0; i < 300; i++) big[i] = (char)i;
  dn_base64_encode(big, 300, 76, "\r\n", &b);
  CHECK(b.p[76] == '\r' && b.p[77] == '\n');
  CHECK(b.n == 400 + 6 * 2);   /* 400 characters in 6 lines */
  s = dn_buf_take(&b);
  {
    DnBuf d;
    dn_buf_init(&d);
    dn_base64_decode(s, strlen(s), &d);
    CHECK(d.n == 300 && !memcmp(d.p, big, 300));
    dn_buf_free(&d);
  }
  dn_free(s);
  s = b64d("SGVs\nbG8=");          CHECK_STR(s, "Hello"); dn_free(s);
  s = b64d("SGVsbG8");             CHECK_STR(s, "Hello"); dn_free(s);   /* no padding */
  s = b64d("SGVs*bG8=!!");         CHECK_STR(s, "Hello"); dn_free(s);   /* junk skipped */
  s = b64d("SGk=SGk=");            CHECK_STR(s, "HiHi"); dn_free(s);    /* parts joined */
}

TEST(quoted_printable)
{
  DnBuf b;
  const char *line = "This line is long enough that quoted-printable has to break it somewhere near the 76th column.";
  dn_buf_init(&b);
  dn_qp_decode("caf=C3=A9 =\r\nnext=3D1  \r\nend=", strlen("caf=C3=A9 =\r\nnext=3D1  \r\nend="), &b);
  CHECK_STR(dn_buf_str(&b), "caf\303\251 next=1\r\nend");
  dn_buf_clear(&b);
  dn_qp_decode("a=ZZb=3", strlen("a=ZZb=3"), &b);            /* bad escapes kept as they are */
  CHECK_STR(dn_buf_str(&b), "a=ZZb=3");
  dn_buf_clear(&b);
  dn_qp_encode("caf\303\251 = 1\nFrom here\n.dot \n", strlen("caf\303\251 = 1\nFrom here\n.dot \n"), 0, "\r\n", &b);
  CHECK_STR(dn_buf_str(&b), "caf=C3=A9 =3D 1\r\n=46rom here\r\n=2Edot=20\r\n");
  dn_buf_clear(&b);
  dn_qp_encode(line, strlen(line), 0, "\n", &b);
  {
    const char *p = dn_buf_str(&b), *nl = strchr(p, '\n');
    DnBuf d;
    CHECK(nl && nl - p <= 76 && nl[-1] == '=');
    dn_buf_init(&d);
    dn_qp_decode(b.p, b.n, &d);
    CHECK_STR(dn_buf_str(&d), line);
    dn_buf_free(&d);
  }
  dn_buf_clear(&b);
  dn_qp_encode("a\r\nb", strlen("a\r\nb"), 1, "\r\n", &b);
  CHECK_STR(dn_buf_str(&b), "a=0D=0Ab");
  dn_buf_clear(&b);
  dn_q_decode("Caf=C3=A9_au_lait=", strlen("Caf=C3=A9_au_lait="), &b);
  CHECK_STR(dn_buf_str(&b), "Caf\303\251 au lait=");
  dn_buf_free(&b);
  CHECK_INT(dn_cte_id(" Quoted-Printable "), CTE_QP);
  CHECK_INT(dn_cte_id("BASE64"), CTE_BASE64);
  CHECK_INT(dn_cte_id(NULL), CTE_7BIT);
  CHECK_INT(dn_cte_id("x-gzip"), CTE_OTHER);
}

TEST(uuencode)
{
  DnBuf b;
  const char *uu = "begin 644 cat.txt\n#0V%T\n`\nend\n";
  dn_buf_init(&b);
  dn_cte_decode(CTE_UUENCODE, uu, strlen(uu), &b);
  CHECK_STR(dn_buf_str(&b), "Cat");
  dn_buf_free(&b);
}

TEST(dates)
{
  DnTime t;
  int off;
  char buf[40];
  DnTm tm;
  CHECK_INT(dn_days_from_civil(1970, 1, 1), 0);
  CHECK_INT(dn_days_from_civil(2026, 11, 18), 20775);
  {
    int y, m, d;
    dn_civil_from_days(20775, &y, &m, &d);
    CHECK(y == 2026 && m == 11 && d == 18);
  }
  CHECK(dn_date_parse("Wed, 18 Nov 2026 10:30:00 +0100", &t, &off) == DN_OK);
  CHECK_INT(off, 60);
  CHECK(t == dn_time_make(2026, 11, 18, 9, 30, 0, 0));
  dn_date_format(t, off, buf);
  CHECK_STR(buf, "Wed, 18 Nov 2026 10:30:00 +0100");
  dn_date_format(t, -330, buf);
  CHECK_STR(buf, "Wed, 18 Nov 2026 04:00:00 -0530");
  dn_time_split(t, 0, &tm);
  CHECK(tm.wday == 3 && tm.hour == 9 && tm.yday == 321);
  /* the obsolete and the broken */
  CHECK(dn_date_parse("18 Nov 26 10:30 EST", &t, &off) == DN_OK && off == -300 && t == dn_time_make(2026, 11, 18, 15, 30, 0, 0));
  CHECK(dn_date_parse("Wed, 18 Nov 1998 10:30:00 GMT (Greenwich)", &t, &off) == DN_OK && off == 0);
  CHECK(dn_date_parse("  wed,18-nov-2026 10:30:00 +01:00", &t, &off) == DN_OK && off == 60);
  CHECK(dn_date_parse("Wed Nov 18 10:30:00 2026", &t, &off) == DN_OK && t == dn_time_make(2026, 11, 18, 10, 30, 0, 0));
  CHECK(dn_date_parse("18 Nov 2026", &t, NULL) == DN_OK && t == dn_time_make(2026, 11, 18, 0, 0, 0, 0));
  CHECK(dn_date_parse("18 Nov 126 1:2:3 Z", &t, NULL) == DN_OK && t == dn_time_make(2026, 11, 18, 1, 2, 3, 0));
  CHECK(dn_date_parse("31 Feb 2026 10:00:00 +0000", &t, NULL) == DN_EFORMAT);
  CHECK(dn_date_parse("yesterday", &t, NULL) == DN_EFORMAT);
  CHECK(dn_date_parse("", &t, NULL) == DN_EFORMAT);
  CHECK(dn_date_parse("1 Jan 1960 00:00 +0000", &t, NULL) == DN_EFORMAT);
  CHECK(dn_date_parse("Tue, 29 Feb 2028 23:59:60 +1400", &t, &off) == DN_OK && off == 840);
  dn_date_iso(dn_time_make(2026, 11, 18, 9, 30, 0, 0), buf);
  CHECK_STR(buf, "2026-11-18T09:30:00Z");
  CHECK(dn_date_iso_parse("2026-11-18T10:30:00+01:00", &t) == DN_OK && t == dn_time_make(2026, 11, 18, 9, 30, 0, 0));
  CHECK(dn_date_iso_parse("20261118T093000Z", &t) == DN_OK && t == dn_time_make(2026, 11, 18, 9, 30, 0, 0));
  CHECK(dn_date_iso_parse("2026-13-01", &t) == DN_EFORMAT);
  CHECK_INT(dn_day_parse("2026-10-01", 10), dn_days_from_civil(2026, 10, 1));
  CHECK_INT(dn_day_parse("10/1/2026", 9), dn_days_from_civil(2026, 10, 1));
  CHECK_INT(dn_day_parse("1.10.2026", 9), dn_days_from_civil(2026, 10, 1));
  CHECK_INT(dn_day_parse("10/22/2026/1", 12), -100000);
  CHECK_INT(dn_day_parse("2026-02-30", 10), -100000);
  CHECK_INT(dn_local_day(dn_time_make(2026, 11, 18, 23, 30, 0, 0), 60), dn_days_from_civil(2026, 11, 19));
}

static const char hdr_msg[] =
  "From ada@example.org Tue Nov 17 10:00:00 2026\r\n"
  "Received: from mx.example.org\r\n"
  "\tby mail.example.com; Tue, 17 Nov 2026 10:00:00 +0000\r\n"
  "From: =?UTF-8?Q?Ada_Lovel=C3=A1ce?= <ada@example.org>\r\n"
  "To: \"Smith, John\" <john@example.com>, bob@example.net (Bob Jones),\r\n"
  "  undisclosed-recipients:;, Team: carol@example.com, <dave@example.com>;\r\n"
  "Subject: =?ISO-8859-1?B?SGFsbG8g?=\r\n"
  " =?ISO-8859-1?Q?W=F6rld?= and =?utf-8?q?more?=\r\n"
  "Subject : second subject\r\n"
  "Message-ID: <abc.123@example.org>\r\n"
  "References: <r1@example.org> <r2@example.org>\r\n"
  " <r3@example.org>\r\n"
  "Content-Type: text/plain; charset=\"utf-8\"; format=flowed\r\n"
  "\r\n"
  "Body line\r\n";

TEST(fields)
{
  DnFields f;
  size_t body;
  char *s;
  CHECK(dn_fields_parse(hdr_msg, sizeof hdr_msg - 1, &f, &body) == DN_OK);
  CHECK_INT(f.n, 8);
  CHECK_STR(hdr_msg + body, "Body line\r\n");
  s = dn_field_raw(&f, "received"); CHECK_STR(s, "from mx.example.org\tby mail.example.com; Tue, 17 Nov 2026 10:00:00 +0000"); dn_free(s);
  s = dn_field_text(&f, "From"); CHECK_STR(s, "Ada Lovel\303\241ce <ada@example.org>"); dn_free(s);
  s = dn_field_text(&f, "Subject"); CHECK_STR(s, "Hallo W\303\266rld and more"); dn_free(s);
  CHECK(dn_field_find(&f, "subject", 1) != NULL);
  CHECK(dn_field_find(&f, "subject", 2) == NULL);
  CHECK(dn_field_text(&f, "X-Nothing") == NULL);
  dn_fields_free(&f);
  /* no blank line: the body starts at the first line that isn't a field */
  {
    const char *m = "Subject: hi\nTo: a@example.com\nhello there\nmore";
    CHECK(dn_fields_parse(m, strlen(m), &f, &body) == DN_OK);
    CHECK_INT(f.n, 2);
    CHECK_STR(m + body, "hello there\nmore");
    dn_fields_free(&f);
  }
  /* only headers, LF line ends, no final newline */
  {
    const char *m = "Subject: x";
    CHECK(dn_fields_parse(m, strlen(m), &f, &body) == DN_OK && f.n == 1 && body == strlen(m));
    s = dn_field_text(&f, "subject"); CHECK_STR(s, "x"); dn_free(s);
    dn_fields_free(&f);
  }
}

static char *wd(const char *s)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_words_decode(s, strlen(s), &b);
  return dn_buf_take(&b);
}

TEST(encoded_words)
{
  char *s;
  s = wd("=?utf-8?q?a?= =?utf-8?q?b?=");          CHECK_STR(s, "ab"); dn_free(s);   /* whitespace between words goes */
  s = wd("=?utf-8?q?a?= x =?utf-8?q?b?=");        CHECK_STR(s, "a x b"); dn_free(s);
  s = wd("=?utf-8?b?w6k=?=");                     CHECK_STR(s, "\303\251"); dn_free(s);
  /* a character split across two words */
  s = wd("=?UTF-8?B?w6E=?= =?UTF-8?B?w6k=?= =?UTF-8?Q?=E2=82?= =?UTF-8?Q?=AC?=");
  CHECK_STR(s, "\303\241\303\251\342\202\254"); dn_free(s);
  s = wd("=?iso-2022-jp?B?GyRCJDMkcyRLJEEkTxsoQg==?=");
  CHECK_STR(s, "\343\201\223\343\202\223\343\201\253\343\201\241\343\201\257"); dn_free(s);
  s = wd("=?utf-8*en?q?hi?=");                    CHECK_STR(s, "hi"); dn_free(s);
  s = wd("=?utf-8?x?bad?= =?nonsense");           CHECK_STR(s, "=?utf-8?x?bad?= =?nonsense"); dn_free(s);
  s = wd("caf\351 =?utf-8?q?ok?=");               CHECK_STR(s, "caf\303\251 ok"); dn_free(s);   /* raw 8-bit */
  s = wd("pre=?utf-8?q?fix?=");                   CHECK_STR(s, "prefix"); dn_free(s);
  s = wd("=?koi8-r?q?=F0=D2=C9=D7=C5=D4?=");      CHECK_STR(s, "\320\237\321\200\320\270\320\262\320\265\321\202"); dn_free(s);
  s = dn_header_decode("=?utf-8?q?tab=09here?=", 22); CHECK_STR(s, "tab here"); dn_free(s);
}

TEST(addresses)
{
  DnAddrList l = { NULL, 0 };
  const char *v = "\"Smith, John\" <john@example.com>, bob@example.net (Bob Jones),\r\n"
                  "  undisclosed-recipients:;, Team: carol@example.com, <dave@example.com>;"
                  ", =?utf-8?q?Ren=C3=A9e?= <renee@example.org>, <@relay.example.com:eve@example.org>,"
                  " \"ignored\\\"quote\" <q@example.com>, 'Ada' <ada@example.org>, Frank <FRANK@Example.COM>,"
                  " \"j doe\"@example.com, broken <, ,";
  DnBuf b;
  CHECK(dn_addr_parse(v, strlen(v), &l) == DN_OK);
  CHECK_INT(l.n, 11);
  if (l.n == 11) {
    CHECK_STR(l.a[0].name, "Smith, John"); CHECK_STR(l.a[0].addr, "john@example.com");
    CHECK_STR(l.a[1].name, "Bob Jones");   CHECK_STR(l.a[1].addr, "bob@example.net");
    CHECK_STR(l.a[2].name, "");            CHECK_STR(l.a[2].addr, "carol@example.com");
    CHECK_STR(l.a[3].addr, "dave@example.com");
    CHECK_STR(l.a[4].name, "Ren\303\251e");
    CHECK_STR(l.a[5].addr, "eve@example.org");
    CHECK_STR(l.a[6].name, "ignored\"quote");
    CHECK_STR(l.a[7].name, "Ada");
    CHECK(dn_addr_same(l.a[8].addr, "frank@example.com"));
    CHECK_STR(l.a[9].addr, "\"j doe\"@example.com");
    CHECK_STR(l.a[10].name, "broken");
    dn_buf_init(&b);
    dn_addr_display(&l.a[0], &b);
    CHECK_STR(dn_buf_str(&b), "Smith, John <john@example.com>");
    dn_buf_free(&b);
    CHECK_STR(dn_addr_domain(l.a[0].addr), "example.com");
  }
  dn_addrlist_free(&l);
  CHECK(dn_addr_parse("", 0, &l) == DN_OK && l.n == 0);
  CHECK(dn_addr_parse("alice", 5, &l) == DN_OK && l.n == 1 && !strcmp(l.a[0].addr, "alice"));
  dn_addrlist_free(&l);
}

TEST(message_ids)
{
  DnIds ids = { NULL, 0 };
  const char *v = "<r1@example.org> (comment <x>)\r\n <r2@ex ample.org><r1@example.org> <broken";
  CHECK(dn_ids_parse(v, strlen(v), &ids) == DN_OK);
  CHECK_INT(ids.n, 2);
  if (ids.n == 2) { CHECK_STR(ids.id[0], "r1@example.org"); CHECK_STR(ids.id[1], "r2@example.org"); }
  dn_ids_free(&ids);
  CHECK(dn_ids_parse("bare@example.org other", strlen("bare@example.org other"), &ids) == DN_OK && ids.n == 1 && !strcmp(ids.id[0], "bare@example.org"));
  dn_ids_free(&ids);
}

TEST(parameters)
{
  DnParams p;
  const char *v = "Text/Plain ; charset=\"UTF-8\"; Format=flowed;delsp=yes ;name=plain";
  CHECK(dn_params_parse(v, strlen(v), &p) == DN_OK);
  CHECK_STR(p.token, "text/plain");
  CHECK_STR(dn_param(&p, "charset"), "UTF-8");
  CHECK_STR(dn_param(&p, "format"), "flowed");
  CHECK_STR(dn_param(&p, "delsp"), "yes");
  CHECK(dn_param(&p, "missing") == NULL);
  dn_params_free(&p);
  /* RFC 2231: continuations, charset and language, out of order */
  v = "attachment; filename*1*=%20r%C3%A9sum%C3%A9.pdf; filename*0*=UTF-8'en'My; filename=\"fallback.pdf\"";
  CHECK(dn_params_parse(v, strlen(v), &p) == DN_OK);
  CHECK_STR(p.token, "attachment");
  CHECK_STR(dn_param(&p, "filename"), "My r\303\251sum\303\251.pdf");
  dn_params_free(&p);
  v = "application/octet-stream; name*=iso-8859-1''caf%E9.txt";
  CHECK(dn_params_parse(v, strlen(v), &p) == DN_OK);
  CHECK_STR(dn_param(&p, "name"), "caf\303\251.txt");
  dn_params_free(&p);
  /* Outlook's encoded words in a quoted name; a boundary with odd characters */
  v = "image/png; name=\"=?utf-8?B?w6l0w6kucG5n?=\"";
  CHECK(dn_params_parse(v, strlen(v), &p) == DN_OK);
  CHECK_STR(dn_param(&p, "name"), "\303\251t\303\251.png");
  dn_params_free(&p);
  v = "multipart/mixed;\r\n boundary=\"----=_Part_1;x=y\"";
  CHECK(dn_params_parse(v, strlen(v), &p) == DN_OK);
  CHECK_STR(p.token, "multipart/mixed");
  CHECK_STR(dn_param(&p, "boundary"), "----=_Part_1;x=y");
  dn_params_free(&p);
  CHECK(dn_params_parse("", 0, &p) == DN_OK && !strcmp(p.token, "") && p.n == 0);
  dn_params_free(&p);
}

static void header_tests(void)
{
  RUN(base64);
  RUN(quoted_printable);
  RUN(uuencode);
  RUN(dates);
  RUN(fields);
  RUN(encoded_words);
  RUN(addresses);
  RUN(message_ids);
  RUN(parameters);
}
