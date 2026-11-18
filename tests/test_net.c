/* test_net.c - core/net.c's helpers on core/net_mem.c's scripted server: what IMAP, SMTP and POP3
 * code will be tested with */

TEST(memnet_dialogue)
{
  DnNet *net;
  DnConn *c;
  DnBuf line;
  char why[200];
  const char *script =
    "S: * OK IMAP4rev1 ready\n"
    "C: a1 CAPABILITY\n"
    "S: * CAPABILITY IMAP4rev1 STARTTLS\n"
    "S: a1 OK done\n"
    "C: a2 STARTTLS\n"
    "S: a2 OK begin TLS\n"
    "T:\n"
    "C: a3 LOGIN ada *\n"
    "C: *\n"
    "S: * 1 FETCH (BODY[] {11}\n"
    "S: hello world)\n"
    "S: a4 OK\n"
    "X:\n";
  CHECK(dn_memnet_new(script, &net) == DN_OK);
  if (!net) return;
  CHECK(dn_conn_open(net, "imap.example.com", 143, NULL, &c) == DN_OK);
  dn_buf_init(&line);
  CHECK(dn_conn_ready(c, 1000) == DN_OK);
  CHECK(dn_conn_line(c, &line, 1000, 1000) == DN_OK); CHECK_STR(dn_buf_str(&line), "* OK IMAP4rev1 ready");
  dn_conn_puts(c, "a1 CAPABILITY\r\n");
  CHECK(dn_conn_flush(c, 1000) == DN_OK);
  CHECK(dn_conn_line(c, &line, 1000, 1000) == DN_OK); CHECK_STR(dn_buf_str(&line), "* CAPABILITY IMAP4rev1 STARTTLS");
  CHECK(dn_conn_line(c, &line, 1000, 1000) == DN_OK); CHECK_STR(dn_buf_str(&line), "a1 OK done");
  /* nothing more until the client speaks: not blocking says so at once */
  CHECK(dn_conn_line(c, &line, 1000, 0) == DN_EAGAIN);
  dn_conn_printf(c, "a%d STARTTLS\r\n", 2);
  dn_conn_flush(c, 1000);
  CHECK(dn_conn_line(c, &line, 1000, 1000) == DN_OK); CHECK_STR(dn_buf_str(&line), "a2 OK begin TLS");
  CHECK(dn_conn_starttls(c, 1000) == DN_OK && c->tls);
  dn_conn_puts(c, "a3 LOGIN ada *\r\na4 FETCH 1 BODY[]\r\n");
  CHECK(dn_conn_flush(c, 1000) == DN_OK);
  CHECK(dn_conn_line(c, &line, 1000, 1000) == DN_OK); CHECK_STR(dn_buf_str(&line), "* 1 FETCH (BODY[] {11}");
  dn_buf_clear(&line);
  CHECK(dn_conn_read(c, &line, 11, 1000) == DN_OK); CHECK_STR(dn_buf_str(&line), "hello world");
  CHECK(dn_conn_line(c, &line, 1000, 1000) == DN_OK); CHECK_STR(dn_buf_str(&line), ")");
  CHECK(dn_conn_line(c, &line, 1000, 1000) == DN_OK); CHECK_STR(dn_buf_str(&line), "a4 OK");
  CHECK(dn_conn_line(c, &line, 1000, 1000) == DN_ECLOSED);
  CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
  dn_conn_close(c);
  dn_buf_free(&line);
  dn_memnet_free(net);
}

TEST(memnet_off_script)
{
  DnNet *net;
  DnConn *c;
  DnBuf line;
  char why[200];
  CHECK(dn_memnet_new("S: 220 ready\nC: EHLO client.example.org\nS: 250 ok\n", &net) == DN_OK);
  if (!net) return;
  dn_conn_open(net, "smtp.example.com", 587, NULL, &c);
  dn_buf_init(&line);
  dn_conn_line(c, &line, 512, 1000);
  dn_conn_puts(c, "HELO client.example.org\r\n");
  dn_conn_flush(c, 1000);
  CHECK(dn_conn_line(c, &line, 512, 1000) == DN_EPROTO);
  CHECK(dn_memnet_done(net, why, sizeof why) == DN_EPROTO);
  CHECK_STR(why, "expected \"EHLO client.example.org\", the client sent \"HELO client.example.org\"");
  dn_conn_close(c);
  dn_memnet_free(net);
  /* a line too long, a script not finished, TLS where none was asked for */
  CHECK(dn_memnet_new("S: +OK 0123456789\nC: QUIT\n", &net) == DN_OK);
  dn_conn_open(net, "pop.example.com", 110, NULL, &c);
  CHECK(dn_conn_line(c, &line, 5, 1000) == DN_ELIMIT);
  CHECK(dn_memnet_done(net, why, sizeof why) == DN_EPROTO && strstr(why, "step 2 of 2"));
  CHECK(dn_conn_starttls(c, 1000) == DN_EPROTO);
  dn_conn_close(c);
  dn_memnet_free(net);
  /* waiting for a server that has nothing to say times out */
  CHECK(dn_memnet_new("C: NOOP\n", &net) == DN_OK);
  dn_conn_open(net, "x.example.com", 1, NULL, &c);
  CHECK(dn_conn_line(c, &line, 100, 50) == DN_ETIMEDOUT && strstr(c->err, "did not answer"));
  dn_conn_close(c);
  /* (round 4) stepped in slices (the Amiga's 20 ms): a slice running out is DN_EAGAIN, only the
     network's patience used up is DN_ETIMEDOUT */
  net->patience = 120;
  dn_conn_open(net, "x.example.com", 1, NULL, &c);
  CHECK(c->patience == 120);
  CHECK(dn_conn_line(c, &line, 100, 50) == DN_EAGAIN && !c->err[0]);
  CHECK(dn_conn_line(c, &line, 100, 50) == DN_EAGAIN);
  CHECK(dn_conn_line(c, &line, 100, 50) == DN_ETIMEDOUT && strstr(c->err, "did not answer"));
  dn_conn_close(c);
  dn_memnet_free(net);
  dn_buf_free(&line);
  CHECK(dn_conn_open(NULL, "x", 1, NULL, &c) == DN_EINVAL);
}

static void net_tests(void)
{
  RUN(memnet_dialogue);
  RUN(memnet_off_script);
}
