/* test_send.c - core/smtp.c (sending, the Outbox) and core/pop3.c, against scripted servers */

static int t_run_smtp(DnSmtp *sm, int timeout)
{
  int r, i;
  for (i = 0; i < 100000; i++) if ((r = dn_smtp_step(sm, timeout)) != DN_EAGAIN) return r;
  return DN_EAGAIN;
}
static int t_run_pop3(DnPop3 *p, int timeout)
{
  int r, i;
  for (i = 0; i < 100000; i++) if ((r = dn_pop3_step(p, timeout)) != DN_EAGAIN) return r;
  return DN_EAGAIN;
}

TEST(smtp_pieces)
{
  DnBuf b, from;
  DnAddrList rc = { NULL, 0 };
  const char *msg = "From: Ada <ada@example.com>\r\nTo: bob@example.org, \"C\" <carol@example.net>\r\nBcc: dave@example.com,\r\n eve@example.org\r\n"
                    "Cc: BOB@example.org\r\nSubject: s\r\n\r\n.line\r\nBcc: not a header\r\n";
  dn_buf_init(&b);
  dn_buf_init(&from);
  CHECK(dn_smtp_envelope(msg, strlen(msg), &from, &rc) == DN_OK);
  CHECK_STR(dn_buf_str(&from), "ada@example.com");
  CHECK(rc.n == 4);
  if (rc.n == 4) { CHECK_STR(rc.a[0].addr, "bob@example.org"); CHECK_STR(rc.a[3].addr, "eve@example.org"); }
  CHECK(dn_smtp_strip_bcc(msg, strlen(msg), &b) == DN_OK);
  CHECK(!strstr(dn_buf_str(&b), "dave") && !strstr(dn_buf_str(&b), "eve@") && strstr(dn_buf_str(&b), "Cc: BOB") && strstr(dn_buf_str(&b), "Bcc: not a header"));
  dn_buf_clear(&b);
  CHECK(dn_smtp_dotstuff(".a\nb\r\n..c", 9, &b) == DN_OK);
  CHECK_STR(dn_buf_str(&b), "..a\r\nb\r\n...c\r\n.\r\n");
  dn_addrlist_free(&rc);
  dn_buf_free(&b);
  dn_buf_free(&from);
}

static DnStore *t_send_store(const char *name, DnAccount **acc, int kind)
{
  char dir[600], cmd[700];
  DnStore *s = NULL;
  int i;
  snprintf(dir, sizeof dir, "%s", t_path(name));
  snprintf(cmd, sizeof cmd, "mkdir -p '%s'", dir);
  if (system(cmd)) return NULL;
  for (i = 0; i < 20; i++) {
    char p[700];
    snprintf(p, sizeof p, "%s/f%d.mbx", dir, i); remove(p);
    snprintf(p, sizeof p, "%s/f%d.idx", dir, i); remove(p);
  }
  snprintf(cmd, sizeof cmd, "%s/store.txt", dir); remove(cmd);
  snprintf(cmd, sizeof cmd, "%s/store.old", dir); remove(cmd);
  snprintf(cmd, sizeof cmd, "%s/pop1.uidl", dir); remove(cmd);
  if (dn_store_open(dir, &s)) return NULL;
  if (!(*acc = dn_account_add(s, kind, "Home", "ada@example.com"))) { dn_store_close(s); return NULL; }
  return s;
}

TEST(smtp_outbox)
{
  DnStore *s;
  DnAccount *a;
  DnCompose c;
  DnNet *net = NULL;
  DnSmtp *sm = NULL;
  DnAuth au;
  DnBuf script, raw, body;
  DnFolder *ob, *sent;
  char why[300];
  u32 id;
  int r;
  if (!(s = t_send_store("smtpstore", &a, DN_ACC_POP3))) { CHECK(0); return; }
  dn_kv_set(&a->kv, "smtp.host", "smtp.example.com");
  dn_kv_set(&a->kv, "smtp.port", "587");
  dn_kv_set(&a->kv, "smtp.user", "ada");
  dn_compose_init(&c);
  dn_compose_set(&c.from.name, "Ada");
  dn_compose_set(&c.from.addr, "ada@example.com");
  dn_addrlist_add(&c.to, "Bob", "bob@example.org");
  dn_addrlist_add(&c.bcc, "", "carol@example.net");
  dn_compose_set(&c.subject, "Lunch");
  dn_compose_set(&c.text, "Shall we?\n.\nAda");
  c.date = dn_time_make(2026, 11, 18, 12, 0, 0, 0);
  CHECK(dn_outbox_add(s, a->id, &c, &id) == DN_OK);
  dn_compose_free(&c);
  ob = dn_folder_of_kind(s, a->id, FK_OUTBOX);
  sent = dn_folder_of_kind(s, a->id, FK_SENT);
  /* the lines the server must see, from the message as it is in the Outbox */
  dn_buf_init(&raw);
  dn_buf_init(&body);
  dn_buf_init(&script);
  dn_msg_read(s, ob, id, &raw);
  CHECK(strstr(dn_buf_str(&raw), "Bcc:") != NULL);
  dn_smtp_strip_bcc(raw.p, raw.n, &body);
  dn_buf_clear(&raw);
  dn_smtp_dotstuff(body.p, body.n, &raw);
  dn_buf_adds(&script,
    "S: 220 smtp.example.com ESMTP\n"
    "C: EHLO dispatch.localhost\n"
    "S: 250-smtp.example.com\n"
    "S: 250-STARTTLS\n"
    "S: 250 SIZE 1000000\n"
    "C: STARTTLS\n"
    "S: 220 go ahead\n"
    "T:\n"
    "C: EHLO dispatch.localhost\n"
    "S: 250-smtp.example.com hello\n"
    "S: 250-AUTH LOGIN PLAIN\n"
    "S: 250-SIZE 1000000\n"
    "S: 250-8BITMIME\n"
    "S: 250-DSN\n"
    "S: 250 PIPELINING\n"
    "C: AUTH PLAIN AGFkYQBzZWNyZXQ=\n"
    "S: 235 2.7.0 Authentication successful\n");
  dn_buf_printf(&script, "C: MAIL FROM:<ada@example.com> SIZE=%lu RET=HDRS\n", (unsigned long)body.n);
  dn_buf_adds(&script,
    "C: RCPT TO:<bob@example.org> NOTIFY=FAILURE,DELAY\n"
    "C: RCPT TO:<carol@example.net> NOTIFY=FAILURE,DELAY\n"
    "C: DATA\n"
    "S: 250 2.1.0 ok\n"
    "S: 250 2.1.5 ok\n"
    "S: 550 5.1.1 no such user\n"
    "S: 354 go ahead\n");
  {
    const char *p = raw.p;
    while (p && *p) {
      const char *e = strstr(p, "\r\n");
      dn_buf_adds(&script, "C: ");
      dn_buf_add(&script, p, (size_t)(e - p));
      dn_buf_addc(&script, '\n');
      p = e + 2;
    }
  }
  dn_buf_adds(&script, "S: 250 2.0.0 queued as 12345\nC: QUIT\nS: 221 bye\n");
  CHECK(dn_memnet_new(script.p, &net) == DN_OK);
  memset(&au, 0, sizeof au);
  au.pass = "secret";
  {
    DnSmtpOpts o;
    memset(&o, 0, sizeof o);
    o.dsn = 1;
    CHECK(dn_smtp_new(s, a->id, net, &au, &o, &sm) == DN_OK);
  }
  if (!sm) { dn_memnet_free(net); dn_store_close(s); return; }
  CHECK(dn_smtp_queue_outbox(sm) == 1);
  CHECK(dn_smtp_queue_outbox(sm) == 0);       /* not twice */
  r = t_run_smtp(sm, 0);
  CHECK_INT(r, DN_OK);
  if (r) printf("   %s\n", dn_smtp_error(sm));
  CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
  if (why[0]) printf("   %s\n", why);
  {
    const char *txt = NULL;
    CHECK(dn_smtp_result(sm, 0, &txt) == 1);
    CHECK(txt && strstr(txt, "carol@example.net") && strstr(txt, "no such user"));
  }
  CHECK(dn_smtp_caps(sm) & SC_PIPELINING);
  CHECK(dn_smtp_max_size(sm) == 1000000);
  dn_folder_load(s, ob);
  dn_folder_load(s, sent);
  CHECK(ob->nmsg == 0 && sent->nmsg == 1 && (sent->msg[0].flags & MF_READ) && !strcmp(sent->msg[0].subject, "Lunch"));
  dn_smtp_free(sm);
  dn_memnet_free(net);

  /* TLS from the start, AUTH LOGIN, no pipelining, a message too big, dots */
  {
    const char *script2 =
      "S: 220 hi\n"
      "C: EHLO dispatch.localhost\n"
      "S: 250-hi\n"
      "S: 250-AUTH LOGIN\n"
      "S: 250 SIZE 100\n"
      "C: AUTH LOGIN\n"
      "S: 334 VXNlcm5hbWU6\n"
      "C: YWRh\n"
      "S: 334 UGFzc3dvcmQ6\n"
      "C: c2VjcmV0\n"
      "S: 235 ok\n"
      "C: MAIL FROM:<ada@example.com> SIZE=25\n"
      "S: 250 ok\n"
      "C: RCPT TO:<bob@example.org>\n"
      "S: 250 ok\n"
      "C: DATA\n"
      "S: 354 go\n"
      "C: Subject: x\n"
      "C: \n"
      "C: ..dot\n"
      "C: end\n"
      "C: .\n"
      "S: 250 ok\n"
      "C: MAIL FROM:<ada@example.com> SIZE=25\n"
      "S: 550 not you\n"
      "C: RSET\n"
      "S: 250 ok\n"
      "C: QUIT\n"
      "S: 221 bye\n";
    const char *big = "Subject: big\r\n\r\n0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789\r\n";
    const char *small = "Subject: x\r\n\r\n.dot\r\nend\r\n";
    const char *to[] = { "bob@example.org" };
    dn_kv_set(&a->kv, "smtp.port", "465");
    dn_memnet_new(script2, &net);
    dn_smtp_new(s, a->id, net, &au, NULL, &sm);
    dn_smtp_queue(sm, "ada@example.com", to, 1, big, strlen(big));
    dn_smtp_queue(sm, "ada@example.com", to, 1, small, strlen(small));
    dn_smtp_queue(sm, "ada@example.com", to, 1, small, strlen(small));
    r = t_run_smtp(sm, 1000);
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_smtp_error(sm));
    CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
    if (why[0]) printf("   %s\n", why);
    {
      const char *txt = NULL;
      CHECK(dn_smtp_result(sm, 0, &txt) == -1 && strstr(txt, "at most 100"));
      CHECK(dn_smtp_result(sm, 1, NULL) == 1);
      CHECK(dn_smtp_result(sm, 2, &txt) == -1 && strstr(txt, "not you"));
    }
    dn_smtp_free(sm);
    dn_memnet_free(net);
  }
  {
    /* STARTTLS asked for and not offered: no password goes */
    const char *script3 =
      "S: 220 hi\n"
      "C: EHLO dispatch.localhost\n"
      "S: 250-hi\n"
      "S: 250 AUTH PLAIN\n";
    const char *to[] = { "bob@example.org" };
    dn_kv_set(&a->kv, "smtp.port", "587");
    dn_memnet_new(script3, &net);
    dn_smtp_new(s, a->id, net, &au, NULL, &sm);
    dn_smtp_queue(sm, "ada@example.com", to, 1, "x\r\n", 3);
    CHECK_INT(t_run_smtp(sm, 1000), DN_ETLS);
    CHECK(strstr(dn_smtp_error(sm), "STARTTLS") != NULL);
    dn_smtp_free(sm);
    dn_memnet_free(net);
  }
  dn_buf_free(&raw);
  dn_buf_free(&body);
  dn_buf_free(&script);
  dn_store_close(s);
}

static DnTime t_pop_now;
static DnTime t_pop_clock(void) { return t_pop_now; }

TEST(pop3_fetch)
{
  DnStore *s;
  DnAccount *a;
  DnNet *net = NULL;
  DnPop3 *p = NULL;
  DnPop3Opts o;
  DnAuth au;
  DnFolder *in;
  char why[300];
  int r;
  u32 bigid = 0;
  {
    DnBuf b;
    dn_buf_init(&b);
    CHECK(dn_pop3_unstuff("..x", 3, &b) == 0 && dn_pop3_unstuff(".", 1, &b) == 1);
    CHECK_STR(dn_buf_str(&b), ".x\r\n");
    dn_buf_free(&b);
  }
  if (!(s = t_send_store("popstore", &a, DN_ACC_POP3))) { CHECK(0); return; }
  dn_kv_set(&a->kv, "pop3.host", "pop.example.com");
  dn_kv_set(&a->kv, "pop3.port", "995");
  dn_kv_set(&a->kv, "pop3.user", "ada");
  dn_kv_set(&a->kv, "pop3.auth", "apop");
  dn_kv_set(&a->kv, "pop3.days", "7");
  dn_kv_set(&a->kv, "pop3.whole", "1000");
  memset(&au, 0, sizeof au);
  au.pass = "tanstaaf";
  memset(&o, 0, sizeof o);
  o.now = t_pop_clock;
  t_pop_now = dn_time_make(2026, 11, 1, 8, 0, 0, 0);
  {
    const char *script =
      "S: +OK POP3 server ready <1896.697170952@dbc.mtview.ca.us>\n"
      "C: CAPA\n"
      "S: +OK\n"
      "S: UIDL\n"
      "S: TOP\n"
      "S: USER\n"
      "S: .\n"
      "C: APOP ada c4c9334bac560ecc979e58001b3e22fb\n"
      "S: +OK maildrop has 2 messages\n"
      "C: UIDL\n"
      "S: +OK\n"
      "S: 1 aaa\n"
      "S: 2 bbb\n"
      "S: .\n"
      "C: LIST\n"
      "S: +OK\n"
      "S: 1 120\n"
      "S: 2 5000\n"
      "S: .\n"
      "C: RETR 1\n"
      "S: +OK\n"
      "S: Subject: one\n"
      "S: \n"
      "S: ..leading dot\n"
      "S: .\n"
      "C: TOP 2 0\n"
      "S: +OK\n"
      "S: Subject: two big\n"
      "S: \n"
      "S: .\n"
      "C: QUIT\n"
      "S: +OK bye\n";
    dn_memnet_new(script, &net);
    CHECK(dn_pop3_new(s, a->id, net, &au, &o, &p) == DN_OK);
    if (!p) { dn_memnet_free(net); dn_store_close(s); return; }
    r = t_run_pop3(p, 0);
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_pop3_error(p));
    CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
    if (why[0]) printf("   %s\n", why);
    CHECK(dn_pop3_new_mail(p) == 2);
    dn_pop3_free(p);
    dn_memnet_free(net);
  }
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  dn_folder_load(s, in);
  CHECK(in->nmsg == 2);
  if (in->nmsg == 2) {
    DnBuf raw;
    dn_buf_init(&raw);
    CHECK_STR(in->msg[0].srvid, "aaa");
    CHECK(!(in->msg[0].flags & MF_PARTIAL) && (in->msg[1].flags & MF_PARTIAL));
    CHECK_STR(in->msg[1].srvid, "bbb");
    dn_msg_read(s, in, in->msg[0].id, &raw);
    CHECK(strstr(dn_buf_str(&raw), "\r\n.leading dot\r\n") != NULL);
    bigid = in->msg[1].id;
    dn_buf_free(&raw);
    /* the first is deleted here: it doesn't come again */
    dn_msg_delete(s, in, in->msg[0].id);
  }
  /* eight days later: the big one asked for whole, then its time on the server is up */
  t_pop_now += 8 * 86400;
  dn_kv_set(&a->kv, "pop3.auth", "user");
  o.fetch_id = bigid;
  {
    const char *script =
      "S: +OK hi\n"
      "C: CAPA\n"
      "S: -ERR what\n"
      "C: USER ada\n"
      "S: +OK\n"
      "C: PASS tanstaaf\n"
      "S: +OK\n"
      "C: UIDL\n"
      "S: +OK\n"
      "S: 1 aaa\n"
      "S: 2 bbb\n"
      "S: 3 ccc\n"
      "S: .\n"
      "C: LIST\n"
      "S: +OK\n"
      "S: 1 120\n"
      "S: 2 5000\n"
      "S: 3 50\n"
      "S: .\n"
      "C: DELE 1\n"
      "S: +OK\n"
      "C: RETR 2\n"
      "S: +OK\n"
      "S: Subject: two big\n"
      "S: \n"
      "S: the rest\n"
      "S: .\n"
      "C: DELE 2\n"
      "S: +OK\n"
      "C: RETR 3\n"
      "S: +OK\n"
      "S: Subject: three\n"
      "S: \n"
      "S: .\n"
      "C: QUIT\n"
      "S: +OK\n";
    dn_memnet_new(script, &net);
    dn_pop3_new(s, a->id, net, &au, &o, &p);
    r = t_run_pop3(p, 1000);
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_pop3_error(p));
    CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
    if (why[0]) printf("   %s\n", why);
    CHECK(dn_pop3_new_mail(p) == 1 && dn_pop3_deleted(p) == 2);
    CHECK(dn_pop3_last_id(p) != 0);
    dn_pop3_free(p);
    dn_memnet_free(net);
  }
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  CHECK(in->nmsg == 2);
  if (in->nmsg == 2) { CHECK(!(in->msg[0].flags & MF_PARTIAL) && !strcmp(in->msg[0].srvid, "bbb")); CHECK_STR(in->msg[1].subject, "three"); }
  {
    size_t n;
    char *u = t_slurp(t_path("popstore/pop1.uidl"), &n);
    CHECK(u && !strstr(u, "aaa") && !strstr(u, "bbb") && strstr(u, " ccc\n"));
    dn_free(u);
  }
  dn_store_close(s);
}

static void send_tests(void)
{
  RUN(smtp_pieces);
  RUN(smtp_outbox);
  RUN(pop3_fetch);
}
