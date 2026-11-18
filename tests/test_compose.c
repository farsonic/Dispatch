/* test_compose.c - core/compose.c: building messages and answering them. Every message built is
 * read back with the core's own parser */

static void c_from(DnCompose *c, const char *name, const char *addr)
{
  c->from.name = dn_strdup(name);
  c->from.addr = dn_strdup(addr);
}

TEST(header_writing)
{
  DnBuf b;
  DnAddrList l = { NULL, 0 };
  char *d;
  const char *longsubj = "A rather long subject line that goes on and on so that it has to be folded somewhere sensible";
  dn_buf_init(&b);
  dn_header_write(&b, "Subject", "Hello");
  CHECK_STR(dn_buf_str(&b), "Subject: Hello\r\n");
  dn_buf_clear(&b);
  dn_header_write(&b, "Subject", longsubj);
  {
    const char *nl = strstr(b.p, "\r\n ");
    CHECK(nl && nl - b.p <= 78);
    d = dn_header_decode(b.p + 9, b.n - 9);
    CHECK_STR(d, longsubj);
    dn_free(d);
  }
  dn_buf_clear(&b);
  dn_header_write(&b, "Subject", "Caf\303\251 \342\202\254 au lait");
  CHECK(strstr(b.p, "=?UTF-8?Q?Caf=C3=A9_=E2=82=AC_au_lait?=") != NULL);
  dn_buf_clear(&b);
  /* mostly non-Latin: base64, cut at characters, every word within 75 */
  dn_header_write(&b, "Subject", "\320\237\321\200\320\270\320\262\320\265\321\202 \320\274\320\270\321\200 \320\237\321\200\320\270\320\262\320\265\321\202 \320\274\320\270\321\200 \320\237\321\200\320\270\320\262\320\265\321\202");
  CHECK(strstr(b.p, "=?UTF-8?B?") != NULL);
  d = dn_header_decode(b.p + 9, b.n - 9);
  CHECK_STR(d, "\320\237\321\200\320\270\320\262\320\265\321\202 \320\274\320\270\321\200 \320\237\321\200\320\270\320\262\320\265\321\202 \320\274\320\270\321\200 \320\237\321\200\320\270\320\262\320\265\321\202");
  dn_free(d);
  dn_buf_clear(&b);
  dn_addrlist_add(&l, "Smith, John", "john@example.com");
  dn_addrlist_add(&l, "Ren\303\251e", "renee@example.org");
  dn_addrlist_add(&l, "", "bare@example.net");
  dn_addrlist_add(&l, "Ada \"Countess\" Lovelace", "ada@example.org");
  dn_addrs_write(&b, "To", &l);
  CHECK_STR(dn_buf_str(&b), "To: \"Smith, John\" <john@example.com>,\r\n =?UTF-8?Q?Ren=C3=A9e?= <renee@example.org>, bare@example.net,\r\n \"Ada \\\"Countess\\\" Lovelace\" <ada@example.org>\r\n");
  {
    DnAddrList back = { NULL, 0 };
    char *u = dn_unfold(b.p + 4, b.n - 4);
    dn_addr_parse(u, strlen(u), &back);
    CHECK(back.n == 4 && !strcmp(back.a[0].name, "Smith, John") && !strcmp(back.a[1].name, "Ren\303\251e") && !strcmp(back.a[3].name, "Ada \"Countess\" Lovelace"));
    dn_addrlist_free(&back);
    dn_free(u);
  }
  dn_addrlist_free(&l);
  dn_buf_free(&b);
  CHECK_STR(dn_mime_type_for("Photo.JPG"), "image/jpeg");
  CHECK_STR(dn_mime_type_for("noext"), "application/octet-stream");
}

TEST(compose_build)
{
  DnCompose c;
  DnBuf out, t;
  DnMime m;
  char *s;
  int idx[8], inl[8], na;
  const char *body = "Dear Bob,\n\nThis paragraph is long enough to be wrapped by format=flowed into several lines of at most seventy-two characters each.\n\nGr\303\274\303\237e,\nAda";
  dn_compose_init(&c);
  c_from(&c, "Ada Lovelace", "ada@example.org");
  dn_addrlist_add(&c.to, "Bob", "bob@example.com");
  dn_addrlist_add(&c.cc, "", "carol@example.net");
  dn_addrlist_add(&c.bcc, "", "secret@example.net");
  c.subject = dn_strdup("R\303\251sum\303\251 attached");
  c.text = dn_strdup(body);
  c.importance = DN_IMP_HIGH;
  c.read_receipt = 1;
  c.date = dn_time_make(2026, 11, 18, 9, 30, 0, 0);
  c.tzoff = 60;
  c.mailer = "Dispatch 0.0 (AmigaOS)";
  dn_random_seed(1234);
  dn_compose_attach(&c, "r\303\251sum\303\251.pdf", NULL, "%PDF-1.4\n\000\001binary\377", 19, NULL);
  dn_compose_attach(&c, "notes.txt", "text/plain", "plain notes\n", 12, NULL);
  dn_buf_init(&out);
  CHECK(dn_compose_build(&c, 0, &out) == DN_OK);
  CHECK(strstr(out.p, "Date: Wed, 18 Nov 2026 10:30:00 +0100\r\n") != NULL);
  CHECK(strstr(out.p, "Bcc:") == NULL && strstr(out.p, "secret") == NULL);
  CHECK(strstr(out.p, "Importance: high\r\n") && strstr(out.p, "Disposition-Notification-To: <ada@example.org>\r\n"));
  CHECK(strstr(out.p, "@example.org>\r\n") && c.message_id && strstr(c.message_id, "@example.org"));
  {
    /* no bare LF anywhere; no line longer than 78 outside the base64 */
    size_t i, col = 0, worst = 0;
    int bare = 0;
    for (i = 0; i < out.n; i++) {
      if (out.p[i] == '\n') { if (!i || out.p[i - 1] != '\r') bare = 1; if (col > worst) worst = col; col = 0; }
      else if (out.p[i] != '\r') col++;
    }
    CHECK(!bare);
    CHECK(worst <= 78);
  }
  CHECK(dn_mime_parse(out.p, out.n, &m) == DN_OK);
  s = dn_field_text(&m.top, "Subject"); CHECK_STR(s, "R\303\251sum\303\251 attached"); dn_free(s);
  CHECK(m.text >= 0 && m.p[m.text].flowed);
  dn_buf_init(&t);
  dn_part_text(&m, m.text, &t);
  CHECK_STR(dn_buf_str(&t), body);     /* the text comes back as it was written */
  dn_buf_clear(&t);
  na = dn_mime_attachments(&m, idx, inl, 8);
  CHECK_INT(na, 2);
  if (na == 2) {
    CHECK_STR(m.p[idx[0]].name, "r\303\251sum\303\251.pdf");
    CHECK_STR(m.p[idx[0]].type, "application/pdf");
    dn_part_bytes(&m, idx[0], &t);
    CHECK(t.n == 19 && !memcmp(t.p, "%PDF-1.4\n\000\001binary\377", 19));
    dn_buf_clear(&t);
    dn_part_bytes(&m, idx[1], &t);
    CHECK_STR(dn_buf_str(&t), "plain notes\n");
  }
  dn_buf_free(&t);
  dn_mime_free(&m);
  dn_buf_clear(&out);
  /* drafts keep the Bcc */
  CHECK(dn_compose_build(&c, 1, &out) == DN_OK && strstr(out.p, "Bcc: secret@example.net\r\n"));
  dn_buf_free(&out);
  dn_compose_free(&c);
}

TEST(compose_html_and_ascii)
{
  DnCompose c;
  DnBuf out, t;
  DnMime m;
  int idx[4], inl[4];
  dn_compose_init(&c);
  c_from(&c, "", "ada@example.org");
  dn_addrlist_add(&c.to, "", "bob@example.com");
  c.subject = dn_strdup("Plain");
  c.html = dn_strdup("<p>Hello <b>Bob</b></p><p><img src=\"cid:logo1@example.org\"></p>");
  c.date = 1;
  dn_compose_attach(&c, "logo.png", "image/png", "\211PNG", 4, "logo1@example.org");
  dn_buf_init(&out);
  CHECK(dn_compose_build(&c, 0, &out) == DN_OK);
  CHECK(strstr(out.p, "multipart/alternative") && strstr(out.p, "multipart/related") && !strstr(out.p, "multipart/mixed"));
  CHECK(strstr(out.p, "Content-Type: text/plain; charset=us-ascii; format=flowed\r\nContent-Transfer-Encoding: 7bit") != NULL);
  CHECK(dn_mime_parse(out.p, out.n, &m) == DN_OK);
  CHECK(m.text >= 0 && m.html >= 0);
  dn_buf_init(&t);
  dn_part_text(&m, m.text, &t);
  CHECK_STR(dn_buf_str(&t), "Hello Bob\n\n[picture]");
  dn_buf_free(&t);
  CHECK(dn_mime_attachments(&m, idx, inl, 4) == 1 && inl[0] == 1 && dn_mime_by_cid(&m, "cid:logo1@example.org") == idx[0]);
  dn_mime_free(&m);
  dn_buf_free(&out);
  dn_compose_free(&c);
}

static const char orig_msg[] =
  "From: Bob Jones <bob@example.com>\r\nTo: Ada <ada@example.org>, carol@example.net\r\nCc: dave@example.net, ADA@example.org\r\n"
  "Reply-To: bob.lists@example.com\r\nSubject: Re: Plans\r\nDate: Tue, 17 Nov 2026 15:04:00 +0000\r\nMessage-ID: <orig@example.com>\r\n"
  "References: <first@example.com> <second@example.com>\r\nContent-Type: multipart/mixed; boundary=z\r\n\r\n"
  "--z\r\nContent-Type: text/plain\r\n\r\nSee you there.\r\n> earlier\r\n--z\r\nContent-Type: application/pdf; name=map.pdf\r\n"
  "Content-Transfer-Encoding: base64\r\n\r\nJVBERg==\r\n--z--\r\n";

TEST(compose_reply)
{
  DnCompose c;
  DnAddrList me = { NULL, 0 };
  dn_addrlist_add(&me, "Ada", "ada@example.org");
  dn_compose_init(&c);
  c_from(&c, "Ada", "ada@example.org");
  CHECK(dn_compose_respond(&c, orig_msg, sizeof orig_msg - 1, DN_REPLY, DN_QUOTE_PREFIX, &me, 0) == DN_OK);
  CHECK_STR(c.subject, "RE: Plans");
  CHECK(c.to.n == 1 && !strcmp(c.to.a[0].addr, "bob.lists@example.com") && c.cc.n == 0);
  CHECK_STR(c.in_reply_to, "orig@example.com");
  CHECK_STR(c.references, "<first@example.com> <second@example.com> <orig@example.com>");
  CHECK_STR(c.text, "\n\nOn Tuesday, 17 November 2026 15:04, Bob Jones wrote:\n> See you there.\n>> earlier\n");
  CHECK(c.natt == 0);
  dn_compose_free(&c);
  dn_compose_init(&c);
  CHECK(dn_compose_respond(&c, orig_msg, sizeof orig_msg - 1, DN_REPLY_ALL, DN_QUOTE_HEADER, &me, 60) == DN_OK);
  CHECK_INT(c.to.n, 2);
  if (c.to.n == 2) { CHECK_STR(c.to.a[0].addr, "bob.lists@example.com"); CHECK_STR(c.to.a[1].addr, "carol@example.net"); }
  CHECK(c.cc.n == 1 && !strcmp(c.cc.a[0].addr, "dave@example.net"));
  CHECK(strstr(c.text, "________________________________\nFrom: Bob Jones <bob@example.com>\nSent: Tuesday, 17 November 2026 16:04\nTo: Ada <ada@example.org>, carol@example.net\nCc: dave@example.net, ADA@example.org\nSubject: Re: Plans\n\nSee you there.\n") != NULL);
  dn_compose_free(&c);
  dn_compose_init(&c);
  CHECK(dn_compose_respond(&c, orig_msg, sizeof orig_msg - 1, DN_FORWARD, DN_QUOTE_PREFIX, &me, 0) == DN_OK);
  CHECK_STR(c.subject, "FW: Plans");
  CHECK(c.to.n == 0 && c.in_reply_to == NULL);
  CHECK(c.natt == 1 && !strcmp(c.att[0].name, "map.pdf") && c.att[0].n == 4 && !memcmp(c.att[0].data, "%PDF", 4));
  CHECK(strstr(c.text, "Subject: Re: Plans\n\nSee you there.") != NULL);
  dn_compose_free(&c);
  dn_compose_init(&c);
  c_from(&c, "Ada", "ada@example.org");
  dn_addrlist_add(&c.to, "", "eve@example.net");
  c.date = 1;
  CHECK(dn_compose_respond(&c, orig_msg, sizeof orig_msg - 1, DN_FORWARD_ATTACH, DN_QUOTE_PREFIX, &me, 0) == DN_OK);
  CHECK(c.natt == 1 && !strcmp(c.att[0].name, "Re_ Plans.eml"));
  CHECK(c.natt == 1 && !strcmp(c.att[0].type, "message/rfc822"));
  {
    DnBuf out;
    DnMime m;
    int idx[4];
    dn_buf_init(&out);
    CHECK(dn_compose_build(&c, 0, &out) == DN_OK);
    CHECK(dn_mime_parse(out.p, out.n, &m) == DN_OK);
    CHECK(dn_mime_attachments(&m, idx, NULL, 4) == 1 && !strcmp(m.p[idx[0]].type, "message/rfc822"));
    /* the forwarded message is still a message inside: its own parts are there */
    CHECK(m.np >= 5);
    dn_mime_free(&m);
    dn_buf_free(&out);
  }
  dn_compose_free(&c);
  /* answering one's own sent message goes to its recipients */
  {
    const char *mine = "From: Ada <ada@example.org>\nTo: bob@example.com\nSubject: Mine\nMessage-ID: <m@example.org>\n\nx\n";
    dn_compose_init(&c);
    CHECK(dn_compose_respond(&c, mine, strlen(mine), DN_REPLY, DN_QUOTE_PREFIX, &me, 0) == DN_OK);
    CHECK(c.to.n == 1 && !strcmp(c.to.a[0].addr, "bob@example.com"));
    dn_compose_free(&c);
  }
  dn_addrlist_free(&me);
}

/* (round 4) mailto: links (RFC 6068) */
TEST(mailto)
{
  DnCompose c;
  dn_compose_init(&c);
  CHECK_INT(dn_mailto_parse("mailto:ada@example.com,bob@example.org?cc=carol@example.net&subject=Caf%C3%A9%20time&body=Line%201%0D%0ALine%202&from=evil@example.com&bcc=dan@example.org", &c), DN_OK);
  CHECK_INT(c.to.n, 2);
  CHECK(c.to.n == 2 && !strcmp(c.to.a[1].addr, "bob@example.org"));
  CHECK(c.cc.n == 1 && !strcmp(c.cc.a[0].addr, "carol@example.net"));
  CHECK(c.bcc.n == 1);
  CHECK_STR(c.subject, "Caf\303\251 time");
  CHECK_STR(c.text, "Line 1\nLine 2");
  CHECK(!c.from.addr || strcmp(c.from.addr, "evil@example.com"));
  dn_compose_free(&c);
  dn_compose_init(&c);
  CHECK_INT(dn_mailto_parse("mailto:?to=x%40example.org&subject=%E9t%E9", &c), DN_OK);   /* Latin-1 escapes read as such */
  CHECK(c.to.n == 1 && !strcmp(c.to.a[0].addr, "x@example.org"));
  CHECK_STR(c.subject, "\303\251t\303\251");
  CHECK_INT(dn_mailto_parse("http://example.org/", &c), DN_EINVAL);
  dn_compose_free(&c);
}

static void compose_tests(void)
{
  RUN(mailto);
  RUN(header_writing);
  RUN(compose_build);
  RUN(compose_html_and_ascii);
  RUN(compose_reply);
}
