/* test_setup.c - core/autoconf.c (providers, clientConfig documents, the HTTPS lookup through a
 * scripted server) and core/http.c's reading of answers */

TEST(autoconf_builtin)
{
  DnAutoconf c;
  CHECK(dn_autoconf_builtin("ada@gmail.com", &c) == DN_OK);
  CHECK_STR(c.provider, "Gmail");
  CHECK_STR(c.imap.host, "imap.gmail.com");
  CHECK(c.imap.port == 993 && c.imap.tls == DN_TLS_IMPLICIT && c.smtp.port == 465 && c.oauth);
  CHECK_STR(c.imap.user, "ada@gmail.com");
  CHECK(dn_autoconf_builtin("x@HOTMAIL.co.uk", &c) == DN_OK && !strcmp(c.smtp.host, "smtp-mail.outlook.com") && c.smtp.tls == DN_TLS_STARTTLS);
  CHECK(dn_autoconf_builtin("x@yahoo.co.jp", &c) == DN_OK && !strcmp(c.provider, "Yahoo"));
  CHECK(dn_autoconf_builtin("x@me.com", &c) == DN_OK && !c.pop3.host[0] && c.app_password);
  CHECK(dn_autoconf_builtin("x@gmx.de", &c) == DN_OK && !strcmp(c.pop3.host, "pop.gmx.net"));
  CHECK(dn_autoconf_builtin("x@fastmail.fm", &c) == DN_OK);
  CHECK(dn_autoconf_builtin("x@example.com", &c) == DN_ENOTFOUND);
  CHECK(dn_autoconf_builtin("nodomain", &c) == DN_ENOTFOUND);
}

static const char t_ispdb[] =
  "<?xml version=\"1.0\"?>\n<!-- a comment <incomingServer> -->\n"
  "<clientConfig version=\"1.1\">\n <emailProvider id=\"example.org\">\n"
  "  <domain>example.org</domain>\n  <displayName>Example &amp; Co</displayName>\n"
  "  <incomingServer type=\"imap\"><hostname>imap.example.org</hostname><port>143</port>"
  "<socketType>plain</socketType><username>%EMAILADDRESS%</username></incomingServer>\n"
  "  <incomingServer type=\"imap\"><hostname>imap.example.org</hostname><port>143</port>"
  "<socketType>STARTTLS</socketType><username>%EMAILLOCALPART%</username></incomingServer>\n"
  "  <incomingServer type=\"pop3\"><hostname>pop.%EMAILDOMAIN%</hostname><port>995</port>"
  "<socketType>SSL</socketType></incomingServer>\n"
  "  <outgoingServer type=\"smtp\"><hostname>smtp.example.org</hostname><port>587</port>"
  "<socketType>STARTTLS</socketType><username>%EMAILADDRESS%</username></outgoingServer>\n"
  "  <outgoingServer type=\"smtp\"><hostname><![CDATA[mail.example.org]]></hostname><port>465</port>"
  "<socketType>SSL</socketType></outgoingServer>\n"
  " </emailProvider>\n</clientConfig>\n";

TEST(autoconf_xml)
{
  DnAutoconf c;
  CHECK(dn_autoconf_xml(t_ispdb, strlen(t_ispdb), "ada@example.org", &c) == DN_OK);
  CHECK_STR(c.provider, "Example & Co");
  CHECK_STR(c.imap.host, "imap.example.org");
  CHECK(c.imap.tls == DN_TLS_STARTTLS && c.imap.port == 143);          /* the plain one passed over */
  CHECK_STR(c.imap.user, "ada");
  CHECK_STR(c.pop3.host, "pop.example.org");
  CHECK_STR(c.pop3.user, "ada@example.org");
  CHECK_STR(c.smtp.host, "mail.example.org");                         /* TLS from the start preferred */
  CHECK(c.smtp.port == 465);
  CHECK(dn_autoconf_xml("<clientConfig/>", 15, "a@example.org", &c) == DN_ENOTFOUND);
  CHECK(dn_autoconf_xml("<!DOCTYPE x [<!ENTITY a \"b\">]><clientConfig/>", 45, "a@example.org", &c) == DN_EFORMAT);
  CHECK(dn_autoconf_xml("<a><b>", 6, "a@example.org", &c) == DN_ENOTFOUND);
  {
    const char *evil = "<clientConfig><emailProvider><incomingServer type=\"imap\"><hostname>bad host;rm</hostname>"
                       "<port>993</port><socketType>SSL</socketType></incomingServer></emailProvider></clientConfig>";
    CHECK(dn_autoconf_xml(evil, strlen(evil), "a@example.org", &c) == DN_ENOTFOUND);
  }
}

TEST(http_parse)
{
  DnBuf b;
  int st = 0;
  const char *a = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello";
  const char *ch = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2;x=y\r\nde\r\n0\r\n\r\n";
  dn_buf_init(&b);
  CHECK(dn_http_parse(a, strlen(a), 0, &st, &b) == DN_OK && st == 200);
  CHECK_STR(dn_buf_str(&b), "hello");
  CHECK(dn_http_parse(a, strlen(a) - 1, 0, &st, &b) == DN_EAGAIN);
  CHECK(dn_http_parse(a, strlen(a) - 1, 1, &st, &b) == DN_EFORMAT);
  CHECK(dn_http_parse(ch, strlen(ch), 0, &st, &b) == DN_OK);
  CHECK_STR(dn_buf_str(&b), "abcde");
  CHECK(dn_http_parse("HTTP/1.0 404 x\r\n\r\ngone", 22, 1, &st, &b) == DN_OK && st == 404);
  CHECK(dn_http_parse("SMTP 220\r\n\r\n", 12, 1, &st, &b) == DN_EFORMAT);
  CHECK(dn_http_parse("HTTP/1.1 200 OK\r\nContent-Length: 99999999\r\n\r\n", 45, 0, &st, &b) == DN_ELIMIT);
  dn_buf_free(&b);
}

TEST(autoconf_lookup)
{
  DnNet *net = NULL;
  DnAutoLookup *l = NULL;
  DnAutoconf c;
  DnBuf script;
  char why[300];
  int r, i;
  const char *p;
  dn_buf_init(&script);
  dn_buf_adds(&script,
    "C: GET /mail/config-v1.1.xml HTTP/1.1\n"
    "C: Host: autoconfig.example.org\n"
    "C: User-Agent: Dispatch\n"
    "C: Accept: application/xml, text/xml\n"
    "C: Connection: close\n"
    "C: \n"
    "S: HTTP/1.1 404 Not Found\n"
    "S: \n"
    "X:\n"
    "C: GET /.well-known/autoconfig/mail/config-v1.1.xml HTTP/1.1\n"
    "C: Host: example.org\n"
    "C: User-Agent: Dispatch\n"
    "C: Accept: application/xml, text/xml\n"
    "C: Connection: close\n"
    "C: \n"
    "S: HTTP/1.1 200 OK\n"
    "S: Content-Type: text/xml\n"
    "S: \n");
  for (p = t_ispdb; *p;) {
    const char *e = strchr(p, '\n');
    dn_buf_adds(&script, "S: ");
    dn_buf_add(&script, p, (size_t)(e - p));
    dn_buf_addc(&script, '\n');
    p = e + 1;
  }
  dn_buf_adds(&script, "X:\n");
  CHECK(dn_memnet_new(script.p, &net) == DN_OK);
  CHECK(dn_autoconf_lookup(net, "ada@example.org", NULL, &l) == DN_OK);
  for (i = 0; i < 10000 && (r = dn_autoconf_lookup_step(l, 0, &c)) == DN_EAGAIN; i++) ;
  CHECK_INT(r, DN_OK);
  CHECK_STR(c.imap.host, "imap.example.org");
  CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
  if (why[0]) printf("   %s\n", why);
  dn_autoconf_lookup_free(l);
  dn_memnet_free(net);
  CHECK(dn_autoconf_lookup(net, "ada@bad_domain", NULL, &l) == DN_EINVAL);
  dn_buf_free(&script);
}

TEST(account_setup)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnAutoconf c;
  char dir[600], cmd[700];
  snprintf(dir, sizeof dir, "%s", t_path("setupstore"));
  snprintf(cmd, sizeof cmd, "mkdir -p '%s'", dir);
  if (system(cmd)) { CHECK(0); return; }
  snprintf(cmd, sizeof cmd, "%s/store.txt", dir);
  remove(cmd);
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return;
  dn_autoconf_builtin("ada@gmail.com", &c);
  CHECK(dn_account_setup(s, "", "ada@gmail.com", "Ada Lovelace", &c, 0, &a) == DN_OK);
  CHECK(a && a->kind == DN_ACC_IMAP && !strcmp(a->fullname, "Ada Lovelace"));
  CHECK_STR(dn_kv_get(&a->kv, "imap.host"), "imap.gmail.com");
  CHECK_STR(dn_kv_get(&a->kv, "smtp.tls"), "tls");
  CHECK(dn_kv_int(&a->kv, "smtp.port", 0) == 465);
  CHECK(dn_folder_of_kind(s, a->id, FK_OUTBOX) != NULL);
  dn_autoconf_builtin("ada@gmx.de", &c);
  CHECK(dn_account_setup(s, "GMX", "ada@gmx.de", NULL, &c, 1, &a) == DN_OK && a->kind == DN_ACC_POP3);
  CHECK_STR(dn_kv_get(&a->kv, "pop3.host"), "pop.gmx.net");
  CHECK_STR(dn_kv_get(&a->kv, "smtp.tls"), "starttls");
  dn_autoconf_builtin("ada@icloud.com", &c);
  CHECK(dn_account_setup(s, "", "ada@icloud.com", NULL, &c, 1, &a) == DN_OK && a->kind == DN_ACC_IMAP);   /* no POP3 there */
  {
    DnServer sv;
    CHECK(dn_server_of(a, "imap", &sv) == DN_OK && sv.port == 993 && sv.tls == DN_TLS_IMPLICIT && sv.verify);
    CHECK(dn_server_of(a, "pop3", &sv) == DN_ENOTFOUND);
  }
  dn_store_close(s);
}

TEST(auth_pieces)
{
  u8 d[16];
  char hex[33];
  DnBuf b;
  dn_md5("", 0, d);
  CHECK(d[0] == 0xd4 && d[1] == 0x1d && d[15] == 0x7e);
  dn_md5("The quick brown fox jumps over the lazy dog", 43, d);
  CHECK(d[0] == 0x9e && d[15] == 0xd6);
  {
    char big[200];
    memset(big, 'a', sizeof big);
    dn_md5(big, 200, d);                    /* more than one block */
    CHECK(d[0] == 0x88 && d[1] == 0x7f);
  }
  dn_apop_digest("<1896.697170952@dbc.mtview.ca.us>", 33, "tanstaaf", hex);
  CHECK_STR(hex, "c4c9334bac560ecc979e58001b3e22fb");
  dn_buf_init(&b);
  CHECK(dn_sasl_plain("ada", "secret", &b) == DN_OK);
  CHECK_STR(dn_buf_str(&b), "AGFkYQBzZWNyZXQ=");
  dn_buf_free(&b);
  CHECK(dn_auth_mech_id("XOAUTH2") == DN_AUTH_XOAUTH2 && dn_auth_mech_id("nonsense") == DN_AUTH_AUTO);
}

static void setup_tests(void)
{
  RUN(autoconf_builtin);
  RUN(autoconf_xml);
  RUN(http_parse);
  RUN(autoconf_lookup);
  RUN(account_setup);
  RUN(auth_pieces);
}
