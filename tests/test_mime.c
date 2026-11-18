/* test_mime.c - core/flowed.c and core/mime.c */

TEST(flowed)
{
  DnBuf b;
  const char *f = "This is a long \r\nparagraph that \r\nflows.\r\n> quoted and \r\n> flowing\r\n>> deeper\r\n \r\n From me\r\n-- \r\nsig\r\n";
  dn_buf_init(&b);
  dn_flowed_decode(f, strlen(f), 0, &b);
  CHECK_STR(dn_buf_str(&b), "This is a long paragraph that flows.\n> quoted and flowing\n>> deeper\n\nFrom me\n-- \nsig\n");
  dn_buf_clear(&b);
  dn_flowed_decode("one \ntwo", 8, 1, &b);   /* delsp=yes: the space marking the break goes too */
  CHECK_STR(dn_buf_str(&b), "onetwo");
  dn_buf_clear(&b);
  {
    const char *t = "The quick brown fox jumps over the lazy dog and keeps running far beyond the edge of the line.\n"
                    "> A quoted line that is also rather long and needs wrapping at the width given.\n"
                    "From here\n\n-- \nAda";
    DnBuf back;
    dn_flowed_encode(t, strlen(t), 40, "\n", &b);
    CHECK_STR(dn_buf_str(&b), "The quick brown fox jumps over the \nlazy dog and keeps running far beyond \nthe edge of the line.\n"
              "> A quoted line that is also rather \n> long and needs wrapping at the width \n> given.\n"
              " From here\n\n-- \nAda\n");
    dn_buf_init(&back);
    dn_flowed_decode(b.p, b.n, 0, &back);
    CHECK_STR(dn_buf_str(&back), "The quick brown fox jumps over the lazy dog and keeps running far beyond the edge of the line.\n"
              "> A quoted line that is also rather long and needs wrapping at the width given.\nFrom here\n\n-- \nAda\n");
    dn_buf_free(&back);
  }
  dn_buf_clear(&b);
  dn_flowed_encode("averyveryveryverylongwordthatcannotbebrokenanywhere ok", 54, 20, "\n", &b);
  CHECK_STR(dn_buf_str(&b), "averyveryveryverylongwordthatcannotbebrokenanywhere \nok\n");
  dn_buf_free(&b);
}

static const char mime_msg[] =
  "From: Ada <ada@example.org>\r\n"
  "To: bob@example.com\r\n"
  "Subject: Report\r\n"
  "MIME-Version: 1.0\r\n"
  "Content-Type: multipart/mixed; boundary=\"outer\"\r\n"
  "\r\n"
  "This is the preamble.\r\n"
  "--outer\r\n"
  "Content-Type: multipart/alternative; boundary=alt\r\n"
  "\r\n"
  "--alt\r\n"
  "Content-Type: text/plain; charset=iso-8859-1\r\n"
  "Content-Transfer-Encoding: quoted-printable\r\n"
  "\r\n"
  "Gr=FC=DFe aus Berlin\r\n"
  "--alt\r\n"
  "Content-Type: multipart/related; boundary=\"rel\"\r\n"
  "\r\n"
  "--rel\r\n"
  "Content-Type: text/html; charset=utf-8\r\n"
  "\r\n"
  "<p>Gr\303\274\303\237e <img src=\"cid:logo@x\"></p>\r\n"
  "--rel\r\n"
  "Content-Type: image/png\r\n"
  "Content-ID: <logo@x>\r\n"
  "Content-Transfer-Encoding: base64\r\n"
  "\r\n"
  "iVBORw0KGgo=\r\n"
  "--rel--\r\n"
  "--alt--\r\n"
  "--outer\r\n"
  "Content-Type: application/pdf; name=\"=?utf-8?q?R=C3=A9sum=C3=A9.pdf?=\"\r\n"
  "Content-Disposition: attachment; filename*=utf-8''R%C3%A9sum%C3%A9.pdf\r\n"
  "Content-Transfer-Encoding: base64\r\n"
  "\r\n"
  "JVBERi0xLjQK\r\n"
  "--outer\r\n"
  "Content-Type: message/rfc822\r\n"
  "\r\n"
  "Subject: Inner: news/today\r\n"
  "Content-Type: multipart/mixed; boundary=in\r\n"
  "\r\n"
  "--in\r\n"
  "\r\n"
  "inner text\r\n"
  "--in\r\n"
  "Content-Type: image/gif; name=inner.gif\r\n"
  "\r\n"
  "GIF89a\r\n"
  "--in--\r\n"
  "--outer--\r\n"
  "epilogue\r\n";

TEST(mime_tree)
{
  DnMime m;
  DnBuf b;
  int idx[10], inl[10], n, k;
  char *s;
  CHECK(dn_mime_parse(mime_msg, sizeof mime_msg - 1, &m) == DN_OK);
  CHECK_INT(m.np, 11);
  CHECK_STR(m.p[0].type, "multipart/mixed");
  CHECK_INT(m.p[0].nchild, 3);
  CHECK(m.text >= 0 && m.html >= 0);
  CHECK_STR(m.p[m.text].type, "text/plain");
  CHECK_STR(m.p[m.html].type, "text/html");
  dn_buf_init(&b);
  dn_part_text(&m, m.text, &b);
  CHECK_STR(dn_buf_str(&b), "Gr\303\274\303\237e aus Berlin");
  dn_buf_clear(&b);
  dn_part_text(&m, m.html, &b);
  CHECK_STR(dn_buf_str(&b), "<p>Gr\303\274\303\237e <img src=\"cid:logo@x\"></p>");
  dn_buf_clear(&b);
  n = dn_mime_attachments(&m, idx, inl, 10);
  CHECK_INT(n, 3);
  if (n == 3) {
    CHECK_STR(m.p[idx[0]].type, "image/png");
    CHECK(inl[0] == 1);
    CHECK_STR(m.p[idx[1]].name, "R\303\251sum\303\251.pdf");
    CHECK(inl[1] == 0);
    CHECK_STR(m.p[idx[2]].type, "message/rfc822");
    s = dn_part_filename(&m, idx[2]); CHECK_STR(s, "Inner_ news_today.eml"); dn_free(s);
    s = dn_part_filename(&m, idx[0]); CHECK_STR(s, "attachment.png"); dn_free(s);
    dn_part_bytes(&m, idx[1], &b);
    CHECK_STR(dn_buf_str(&b), "%PDF-1.4\n");
    dn_buf_clear(&b);
  }
  k = dn_mime_by_cid(&m, "cid:LOGO@x");
  CHECK(k >= 0 && !strcmp(m.p[k].type, "image/png"));
  CHECK(dn_mime_by_cid(&m, "<logo@x>") == k);
  CHECK(dn_mime_by_cid(&m, "nothing") == -1);
  CHECK(dn_part_in(&m, k, "multipart/related"));
  /* the nested message's parts are there, its text with the default type */
  for (k = 0; k < m.np; k++) if (m.p[k].blen == 10 && !memcmp(mime_msg + m.p[k].boff, "inner text", 10)) break;
  CHECK(k < m.np && !strcmp(m.p[k].type, "text/plain"));
  dn_buf_free(&b);
  dn_mime_free(&m);
}

TEST(mime_simple_and_broken)
{
  DnMime m;
  DnBuf b;
  int idx[4], n;
  const char *plain = "Subject: hi\n\nJust text\n";
  const char *noboundary = "Content-Type: multipart/mixed\n\nno parts here\n";
  const char *unclosed = "Content-Type: multipart/mixed; boundary=b\n\n--b\nContent-Type: text/plain\n\nfirst\n--b\n\nsecond, never closed";
  const char *ascii8 = "Content-Type: text/plain; charset=us-ascii\n\ncaf\303\251\n";
  const char *flowed = "Content-Type: text/plain; charset=utf-8; format=flowed; delsp=no\r\n\r\nsoft \r\nbreak\r\n";
  const char *top_pdf = "Content-Type: application/pdf\nContent-Transfer-Encoding: base64\n\nJVBERg==\n";
  dn_buf_init(&b);
  CHECK(dn_mime_parse(plain, strlen(plain), &m) == DN_OK);
  CHECK(m.np == 1 && m.text == 0 && m.html == -1);
  CHECK_INT(dn_mime_attachments(&m, idx, NULL, 4), 0);
  dn_part_text(&m, 0, &b); CHECK_STR(dn_buf_str(&b), "Just text\n"); dn_buf_clear(&b);
  dn_mime_free(&m);
  CHECK(dn_mime_parse(noboundary, strlen(noboundary), &m) == DN_OK);
  CHECK(m.np == 1 && m.text == 0);
  dn_mime_free(&m);
  CHECK(dn_mime_parse(unclosed, strlen(unclosed), &m) == DN_OK);
  CHECK_INT(m.np, 3);
  dn_part_text(&m, 2, &b); CHECK_STR(dn_buf_str(&b), "second, never closed"); dn_buf_clear(&b);
  CHECK(m.text == 1);
  dn_mime_free(&m);
  CHECK(dn_mime_parse(ascii8, strlen(ascii8), &m) == DN_OK);
  dn_part_text(&m, 0, &b); CHECK_STR(dn_buf_str(&b), "caf\303\251\n"); dn_buf_clear(&b);
  dn_mime_free(&m);
  CHECK(dn_mime_parse(flowed, strlen(flowed), &m) == DN_OK);
  dn_part_text(&m, 0, &b); CHECK_STR(dn_buf_str(&b), "soft break\n"); dn_buf_clear(&b);
  dn_mime_free(&m);
  CHECK(dn_mime_parse(top_pdf, strlen(top_pdf), &m) == DN_OK);
  CHECK(m.text == -1 && m.html == -1);
  n = dn_mime_attachments(&m, idx, NULL, 4);
  CHECK(n == 1 && idx[0] == 0);
  dn_mime_free(&m);
  dn_buf_free(&b);
}

TEST(mime_limits)
{
  /* nesting far past DN_MIME_DEPTH: read to the limit, marked truncated, no crash */
  DnBuf b;
  DnMime m;
  int i;
  dn_buf_init(&b);
  for (i = 0; i < 200; i++) dn_buf_printf(&b, "Content-Type: multipart/mixed; boundary=b%d\n\n--b%d\n", i, i);
  dn_buf_adds(&b, "\nbottom\n");
  CHECK(dn_mime_parse(b.p, b.n, &m) == DN_OK);
  CHECK(m.truncated);
  CHECK(m.np <= DN_MIME_DEPTH + 2);
  dn_mime_free(&m);
  dn_buf_clear(&b);
  /* thousands of parts: at most DN_MIME_PARTS */
  dn_buf_adds(&b, "Content-Type: multipart/mixed; boundary=x\n\n");
  for (i = 0; i < 3000; i++) dn_buf_adds(&b, "--x\n\np\n");
  CHECK(dn_mime_parse(b.p, b.n, &m) == DN_OK);
  CHECK(m.np == DN_MIME_PARTS && m.truncated);
  dn_mime_free(&m);
  dn_buf_free(&b);
}

TEST(mime_signed_and_names)
{
  const char *sg = "Content-Type: multipart/signed; protocol=\"application/pgp-signature\"; boundary=s\n\n"
                   "--s\nContent-Type: text/plain\n\nsigned text\n--s\nContent-Type: application/pgp-signature\n\nSIG\n--s--\n";
  const char *evil = "Content-Type: application/octet-stream; name=\"..\\\\..//DH0:S/Startup-Sequence\"\n\nx";
  DnMime m;
  int idx[4];
  char *s;
  CHECK(dn_mime_parse(sg, strlen(sg), &m) == DN_OK);
  CHECK(m.text == 1);
  CHECK_INT(dn_mime_attachments(&m, idx, NULL, 4), 0);
  dn_mime_free(&m);
  CHECK(dn_mime_parse(evil, strlen(evil), &m) == DN_OK);
  s = dn_part_filename(&m, 0); CHECK_STR(s, "Startup-Sequence"); dn_free(s);
  dn_mime_free(&m);
}

static void mime_tests(void)
{
  RUN(flowed);
  RUN(mime_tree);
  RUN(mime_simple_and_broken);
  RUN(mime_limits);
  RUN(mime_signed_and_names);
}
