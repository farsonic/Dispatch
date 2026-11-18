/* test_imap.c - core/imapresp.c's parser and core/imap.c's client and sync, against scripted
 * servers (core/net_mem.c): every command checked word for word */

TEST(imap_parse)
{
  DnIResp r;
  const DnIVal *v, *l;
  u32 u = 0;
  const char *fetch = "* 12 FETCH (UID 99 FLAGS (\\Seen $Forwarded) BODY[HEADER.FIELDS (FROM TO)]<0> {5}\r\nab\r\nc RFC822.SIZE 44)\r\n";
  dn_iresp_init(&r);
  CHECK(dn_iresp_parse("* OK [CAPABILITY IMAP4rev1 LITERAL+ AUTH=PLAIN] hello there\r\n", 63, &r) == DN_OK);
  CHECK(r.kind == IR_UNTAGGED && r.status == IS_OK);
  CHECK_STR(r.code, "CAPABILITY");
  CHECK_STR(r.text, "hello there");
  CHECK(dn_imap_caps_parse(&r, dn_ival(&r, r.codev), 0) == (IC_REV1 | IC_LITERALPLUS | IC_AUTH_PLAIN));
  CHECK(dn_iresp_parse(fetch, strlen(fetch), &r) == DN_OK);
  CHECK(r.has_num && r.num == 12);
  CHECK_STR(r.key, "FETCH");
  CHECK(dn_ival_u32(dn_ifetch_get(&r, "UID"), &u) == DN_OK && u == 99);
  CHECK(dn_imap_flags_read(&r, dn_ifetch_get(&r, "FLAGS")) == (MF_READ | MF_FORWARDED));
  v = dn_ifetch_get(&r, "BODY[HEADER.FIELDS (FROM TO)]<0>");
  CHECK(v && v->type == IV_STR && v->len == 5 && !memcmp(v->s, "ab\r\nc", 5));
  CHECK(dn_ival_u32(dn_ifetch_get(&r, "RFC822.SIZE"), &u) == DN_OK && u == 44);
  CHECK(dn_iresp_parse("D7 NO [TRYCREATE] no such \"folder\"\r\n", 36, &r) == DN_OK);
  CHECK(r.kind == IR_TAGGED && r.status == IS_NO);
  CHECK_STR(r.tag, "D7");
  CHECK_STR(r.code, "TRYCREATE");
  CHECK(dn_iresp_parse("* LIST (\\Noselect) \"/\" \"a \\\"b\\\"\"\r\n", 34, &r) == DN_OK);
  l = dn_ival(&r, r.args);
  CHECK(l && l->nkid == 3);
  v = dn_ikid(&r, l, 2);
  CHECK(v && v->type == IV_STR && v->len == 5 && !memcmp(v->s, "a \"b\"", 5));
  CHECK(dn_iresp_parse("* 3 FETCH (UID 4 X-GM-LABELS (\\Inbox \"Work\" NIL))\r\n", 51, &r) == DN_OK);
  v = dn_ikid(&r, dn_ifetch_get(&r, "X-GM-LABELS"), 2);
  CHECK(v && v->type == IV_NIL);
  CHECK(dn_iresp_parse("+ idling\r\n", 10, &r) == DN_OK && r.kind == IR_CONT);
  /* broken ones */
  CHECK(dn_iresp_parse("* 1 FETCH (UID 3\r\n", 18, &r) == DN_EFORMAT);
  CHECK(dn_iresp_parse("* 1 FETCH (BODY[] {99}\r\nshort)\r\n", 32, &r) == DN_EFORMAT);
  CHECK(dn_iresp_parse("D1 MAYBE\r\n", 10, &r) == DN_EFORMAT);
  CHECK(dn_iresp_parse("\r\n", 2, &r) == DN_EFORMAT);
  /* numbers past 32 bits are refused, not wrapped (the Amiga's long is 32 bits: run -m32 too) */
  CHECK(dn_iresp_parse("* 4294967296 EXISTS\r\n", 21, &r) == DN_EFORMAT);
  CHECK(dn_iresp_parse("* 4294967295 EXISTS\r\n", 21, &r) == DN_OK && r.num == 4294967295u);
  CHECK(dn_iresp_parse("* 1 FETCH (UID 9999999999)\r\n", 28, &r) == DN_OK && dn_ival_u32(dn_ifetch_get(&r, "UID"), &u) == DN_EFORMAT);
  CHECK(dn_iresp_parse("* 1 FETCH (BODY[] {4294967297}\r\nx)\r\n", 37, &r) == DN_EFORMAT);
  {
    /* deep lists stop at the bound, not the stack */
    DnBuf b;
    int i;
    dn_buf_init(&b);
    dn_buf_adds(&b, "* 1 FETCH ");
    for (i = 0; i < 5000; i++) dn_buf_addc(&b, '(');
    dn_buf_adds(&b, "\r\n");
    CHECK(dn_iresp_parse(b.p, b.n, &r) == DN_ELIMIT);
    dn_buf_free(&b);
  }
  dn_iresp_free(&r);
}

TEST(imap_uidsets)
{
  DnUidSet u;
  DnBuf b;
  u32 uids[] = { 1, 2, 3, 5, 7, 8, 9, 100 };
  int from = 0;
  CHECK(dn_uidset_parse("304,319:320,9:7", 15, &u) == DN_OK);
  CHECK(dn_uidset_count(&u) == 6);
  CHECK(dn_uidset_nth(&u, 0) == 304 && dn_uidset_nth(&u, 2) == 320 && dn_uidset_nth(&u, 3) == 7);
  CHECK(dn_uidset_has(&u, 8) && !dn_uidset_has(&u, 10));
  dn_uidset_free(&u);
  CHECK(dn_uidset_parse("1,,2", 4, &u) == DN_EFORMAT);
  CHECK(dn_uidset_parse("99999999999", 11, &u) == DN_EFORMAT);
  dn_buf_init(&b);
  CHECK(dn_uidset_write(uids, 8, &from, 1000, &b) == DN_OK && from == 8);
  CHECK_STR(dn_buf_str(&b), "1:3,5,7:9,100");
  dn_buf_clear(&b);
  from = 0;
  dn_uidset_write(uids, 8, &from, 6, &b);
  CHECK_STR(dn_buf_str(&b), "1:3,5");
  CHECK(from == 4);
  dn_buf_free(&b);
}

TEST(imap_structure)
{
  DnIPart p[8];
  int n = 0;
  const char *bs = "((\"text\" \"plain\" (\"charset\" \"utf-8\") NIL NIL \"7bit\" 10 1 NIL NIL NIL NIL)"
                   "((\"text\" \"html\" NIL NIL NIL \"quoted-printable\" 200 4 NIL NIL NIL NIL)(\"image\" \"png\" (\"name\" \"=?utf-8?q?b=C3=A4r.png?=\") \"<c1>\" NIL \"base64\" 3000 NIL NIL NIL NIL) \"related\")"
                   "(\"application\" \"pdf\" (\"name\" \"x.pdf\") NIL NIL \"base64\" 99000 NIL (\"attachment\" (\"filename\" \"report.pdf\")) NIL NIL) \"mixed\" (\"boundary\" \"x\") NIL NIL NIL)";
  CHECK(dn_imap_structure(bs, strlen(bs), p, 8, &n) == DN_OK);
  CHECK(n == 4);
  if (n == 4) {
    CHECK_STR(p[0].section, "1"); CHECK_STR(p[0].type, "text/plain"); CHECK(!p[0].attachment);
    CHECK_STR(p[1].section, "2.1"); CHECK_STR(p[1].encoding, "quoted-printable");
    CHECK_STR(p[2].section, "2.2"); CHECK_STR(p[2].name, "b\303\244r.png"); CHECK(p[2].attachment); CHECK(p[2].size == 3000);
    CHECK_STR(p[3].section, "3"); CHECK_STR(p[3].name, "report.pdf"); CHECK(p[3].attachment);
  }
  bs = "(\"text\" \"plain\" NIL NIL NIL \"7bit\" 5 1)";
  CHECK(dn_imap_structure(bs, strlen(bs), p, 8, &n) == DN_OK && n == 1 && !strcmp(p[0].section, "1"));
}

static int t_run_imap(DnImap *im, int timeout)
{
  int r, i;
  for (i = 0; i < 100000; i++) if ((r = dn_imap_step(im, timeout)) != DN_EAGAIN) return r;
  return DN_EAGAIN;
}

static DnStore *t_imap_store(const char *dir, DnAccount **acc)
{
  DnStore *s = NULL;
  char cmd[700];
  t_mkdir(dir);
  /* a fresh store each time: the files of the last run go */
  {
    int i;
    for (i = 0; i < 40; i++) {
      char p[700];
      snprintf(p, sizeof p, "%s/f%d.mbx", dir, i); remove(p);
      snprintf(p, sizeof p, "%s/f%d.idx", dir, i); remove(p);
    }
    snprintf(cmd, sizeof cmd, "%s/store.txt", dir); remove(cmd);
    snprintf(cmd, sizeof cmd, "%s/store.old", dir); remove(cmd);
    snprintf(cmd, sizeof cmd, "%s/store.new", dir); remove(cmd);
  }
  if (dn_store_open(dir, &s)) return NULL;
  *acc = dn_account_add(s, DN_ACC_IMAP, "Work", "ada@example.com");
  if (!*acc) { dn_store_close(s); return NULL; }
  dn_kv_set(&(*acc)->kv, "imap.host", "imap.example.com");
  dn_kv_set(&(*acc)->kv, "imap.port", "143");
  dn_kv_set(&(*acc)->kv, "imap.tls", "starttls");
  dn_kv_set(&(*acc)->kv, "imap.user", "ada");
  return s;
}

static DnMsg *t_by_uid(DnFolder *f, u32 uid)
{
  int i;
  for (i = 0; i < f->nmsg; i++) if (f->msg[i].uid == uid) return &f->msg[i];
  return NULL;
}

TEST(imap_sync)
{
  char dir[600], why[300];
  DnStore *s;
  DnAccount *a;
  DnNet *net = NULL;
  DnImap *im = NULL;
  DnAuth au;
  DnFolder *in, *sent, *cafe;
  DnMsg *m;
  int r;
  const char *script =
    "S: * OK [CAPABILITY IMAP4rev1 STARTTLS LOGINDISABLED] ready\n"
    "C: D1 STARTTLS\n"
    "S: D1 OK begin\n"
    "T:\n"
    "C: D2 CAPABILITY\n"
    "S: * CAPABILITY IMAP4rev1 AUTH=PLAIN SASL-IR UIDPLUS MOVE SPECIAL-USE LITERAL+\n"
    "S: D2 OK\n"
    "C: D3 AUTHENTICATE PLAIN AGFkYQBzZWNyZXQ=\n"
    "S: D3 OK [CAPABILITY IMAP4rev1 UIDPLUS MOVE SPECIAL-USE LITERAL+ IDLE] logged in\n"
    "C: D4 LIST \"\" \"*\" RETURN (SPECIAL-USE)\n"
    "S: * LIST (\\HasNoChildren) \"/\" \"INBOX\"\n"
    "S: * LIST (\\HasNoChildren \\Sent) \"/\" \"Sent\"\n"
    "S: * LIST (\\Noselect \\HasChildren) \"/\" Projects\n"
    "S: * LIST (\\HasNoChildren) \"/\" {17}\n"
    "S: Projects/Caf&AOk-\n"
    "S: D4 OK done\n"
    "C: D5 SELECT \"INBOX\"\n"
    "S: * 2 EXISTS\n"
    "S: * OK [UIDVALIDITY 7] ok\n"
    "S: * OK [UIDNEXT 3] ok\n"
    "S: D5 OK [READ-WRITE] done\n"
    "C: D6 UID FETCH 1:* (UID RFC822.SIZE INTERNALDATE)\n"
    "S: * 1 FETCH (UID 1 RFC822.SIZE 60 INTERNALDATE \"17-Nov-2026 10:00:00 +0000\")\n"
    "S: * 2 FETCH (UID 2 RFC822.SIZE 100000 INTERNALDATE \"18-Nov-2026 10:00:00 +0100\")\n"
    "S: D6 OK\n"
    "C: D7 UID FETCH 1 (UID FLAGS INTERNALDATE BODY.PEEK[])\n"
    "S: * 1 FETCH (UID 1 FLAGS (\\Seen) INTERNALDATE \"17-Nov-2026 10:00:00 +0000\" BODY[] {43}\n"
    "S: From: bob@example.org\n"
    "S: Subject: hi\n"
    "S: \n"
    "S: hello)\n"
    "S: D7 OK\n"
    "C: D8 UID FETCH 2 (UID FLAGS INTERNALDATE BODY.PEEK[HEADER] BODYSTRUCTURE)\n"
    "S: * 2 FETCH (UID 2 FLAGS () INTERNALDATE \"18-Nov-2026 10:00:00 +0100\" BODY[HEADER] {59}\n"
    "S: Subject: big\n"
    "S: Content-Type: multipart/mixed; boundary=x\n"
    "S: \n"
    "S:  BODYSTRUCTURE ((\"text\" \"plain\" NIL NIL NIL \"7bit\" 10 1 NIL NIL NIL NIL)(\"application\" \"pdf\" (\"name\" \"a.pdf\") NIL NIL \"base64\" 99000 NIL (\"attachment\" (\"filename\" \"a.pdf\")) NIL NIL) \"mixed\" NIL NIL NIL NIL))\n"
    "S: D8 OK\n"
    "C: D9 SELECT \"Sent\"\n"
    "S: * 0 EXISTS\n"
    "S: * OK [UIDVALIDITY 1] ok\n"
    "S: D9 OK\n"
    "C: D10 UID FETCH 1:* (UID RFC822.SIZE INTERNALDATE)\n"
    "S: D10 OK\n"
    "C: D11 SELECT \"Projects/Caf&AOk-\"\n"
    "S: * 1 EXISTS\n"
    "S: * OK [UIDVALIDITY 3] ok\n"
    "S: D11 OK\n"
    "C: D12 UID FETCH 1:* (UID RFC822.SIZE INTERNALDATE)\n"
    "S: * 1 FETCH (UID 4 RFC822.SIZE 20 INTERNALDATE \"01-Jan-2026 00:00:00 +0000\")\n"
    "S: D12 OK\n"
    "C: D13 UID FETCH 4 (UID FLAGS INTERNALDATE BODY.PEEK[])\n"
    "S: * 1 FETCH (UID 4 FLAGS (\\Flagged) BODY[] {15}\n"
    "S: Subject: cafe\n"
    "S: )\n"
    "S: D13 OK\n"
    "C: D14 LOGOUT\n"
    "S: * BYE bye\n"
    "S: D14 OK\n";
  snprintf(dir, sizeof dir, "%s", t_path("imapstore"));
  if (!(s = t_imap_store(dir, &a))) { CHECK(0); return; }
  memset(&au, 0, sizeof au);
  au.pass = "secret";
  CHECK(dn_memnet_new(script, &net) == DN_OK);
  CHECK(dn_imap_new(s, a->id, net, &au, NULL, &im) == DN_OK);
  if (!im) { dn_memnet_free(net); dn_store_close(s); return; }
  dn_imap_queue(im, DN_IMAP_SYNC, 0, 0);
  dn_imap_queue(im, DN_IMAP_LOGOUT, 0, 0);
  r = t_run_imap(im, 0);                     /* stepped, never waiting: as the MUI loop does */
  CHECK_INT(r, DN_OK);
  if (r) printf("   %s\n", dn_imap_error(im));
  CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
  if (why[0]) printf("   %s\n", why);
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  sent = dn_folder_of_kind(s, a->id, FK_SENT);
  CHECK(in && sent);
  if (in && sent) {
    CHECK_STR(dn_kv_get(&in->kv, "server.name"), "INBOX");
    CHECK_STR(dn_kv_get(&sent->kv, "server.name"), "Sent");
    CHECK(dn_kv_int(&in->kv, "imap.uidvalidity", 0) == 7);
    CHECK(dn_kv_int(&in->kv, "imap.lastuid", 0) == 2);
    dn_folder_load(s, in);
    CHECK(in->nmsg == 2);
    m = t_by_uid(in, 1);
    CHECK(m && (m->flags & MF_READ) && !(m->flags & MF_PARTIAL) && !strcmp(m->subject, "hi") && !strcmp(m->from_addr, "bob@example.org"));
    CHECK(m && m->received == dn_time_make(2026, 11, 17, 10, 0, 0, 0));
    m = t_by_uid(in, 2);
    CHECK(m && (m->flags & MF_PARTIAL) && (m->flags & MF_ATTACH) && !(m->flags & MF_READ) && !strcmp(m->subject, "big"));
  }
  {
    DnFolder *proj = dn_folder_find(s, a->id, 0, "Projects");
    CHECK(proj && (proj->fflags & DN_FF_NOSELECT));
    cafe = proj ? dn_folder_find(s, a->id, proj->id, "Caf\303\251") : NULL;
    CHECK(cafe != NULL);
    if (cafe) { dn_folder_load(s, cafe); CHECK(cafe->nmsg == 1 && cafe->msg[0].uid == 4 && (cafe->msg[0].flags & MF_FLAGGED)); }
  }
  CHECK(dn_imap_new_mail(im) == 2);
  dn_imap_free(im);
  dn_memnet_free(net);
  im = NULL;
  net = NULL;

  /* second session: changes made here go up first; the server's come down */
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  if (!in || !cafe || !(m = t_by_uid(in, 1))) { dn_store_close(s); return; }
  CHECK(dn_imap_set_flags(s, in, m->id, MF_FLAGGED, MF_READ) == DN_OK);
  m = t_by_uid(in, 2);
  if (m) { u32 nid = 0; CHECK(dn_imap_move(s, in, m->id, cafe, &nid) == DN_OK); }
  {
    char want[80];
    snprintf(want, sizeof want, "F 1 10 1\nM 2 %u 2", cafe->id);
    CHECK_STR(dn_kv_get(&in->kv, "imap.pending"), want);
  }
  {
    const char *script2 =
      "S: * OK [CAPABILITY IMAP4rev1 STARTTLS AUTH=PLAIN] ready\n"
      "C: D1 STARTTLS\n"
      "S: D1 OK begin\n"
      "T:\n"
      "C: D2 CAPABILITY\n"
      "S: * CAPABILITY IMAP4rev1 AUTH=PLAIN UIDPLUS MOVE CONDSTORE ENABLE\n"
      "S: D2 OK\n"
      "C: D3 AUTHENTICATE PLAIN\n"
      "S: +\n"
      "C: AGFkYQBzZWNyZXQ=\n"
      "S: D3 OK\n"
      "C: D4 CAPABILITY\n"
      "S: * CAPABILITY IMAP4rev1 UIDPLUS MOVE CONDSTORE ENABLE\n"
      "S: D4 OK\n"
      "C: D5 SELECT \"INBOX\" (CONDSTORE)\n"
      "S: * 3 EXISTS\n"
      "S: * OK [UIDVALIDITY 7] ok\n"
      "S: * OK [HIGHESTMODSEQ 900] ok\n"
      "S: D5 OK\n"
      "C: D6 UID STORE 1 +FLAGS.SILENT (\\Flagged)\n"
      "S: D6 OK\n"
      "C: D7 UID STORE 1 -FLAGS.SILENT (\\Seen)\n"
      "S: D7 OK\n"
      "C: D8 UID MOVE 2 \"Projects/Caf&AOk-\"\n"
      "S: * OK [COPYUID 3 2 5] moved\n"
      "S: * 2 EXPUNGE\n"
      "S: D8 OK\n"
      "C: D9 UID FETCH 1:1 (UID FLAGS)\n"
      "S: * 1 FETCH (UID 1 FLAGS (\\Flagged \\Answered))\n"
      "S: D9 OK\n"
      "C: D10 UID FETCH 3:* (UID RFC822.SIZE INTERNALDATE)\n"
      "S: * 2 FETCH (UID 3 RFC822.SIZE 30 INTERNALDATE \"18-Nov-2026 11:00:00 +0000\")\n"
      "S: D10 OK\n"
      "C: D11 UID FETCH 3 (UID FLAGS INTERNALDATE BODY.PEEK[])\n"
      "S: * 2 FETCH (UID 3 FLAGS () BODY[] {14}\n"
      "S: Subject: new\n"
      "S: )\n"
      "S: D11 OK\n"
      "C: D12 LOGOUT\n"
      "S: * BYE\n"
      "S: D12 OK\n";
    CHECK(dn_memnet_new(script2, &net) == DN_OK);
    CHECK(dn_imap_new(s, a->id, net, &au, NULL, &im) == DN_OK);
    if (!im) { dn_memnet_free(net); dn_store_close(s); return; }
    dn_imap_queue(im, DN_IMAP_SYNC_FOLDER, in->id, 0);
    dn_imap_queue(im, DN_IMAP_LOGOUT, 0, 0);
    r = t_run_imap(im, 1000);                /* blocking, as a network process does */
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_imap_error(im));
    CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
    if (why[0]) printf("   %s\n", why);
    dn_imap_free(im);
    dn_memnet_free(net);
  }
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  CHECK(in && !dn_kv_get(&in->kv, "imap.pending"));
  CHECK(in && dn_kv_int(&in->kv, "imap.lastuid", 0) == 3);
  CHECK_STR(in ? dn_kv_get(&in->kv, "imap.modseq") : "", "900");
  if (in) {
    CHECK(in->nmsg == 2);
    m = t_by_uid(in, 1);
    CHECK(m && (m->flags & MF_FLAGGED) && (m->flags & MF_ANSWERED) && !(m->flags & MF_READ));
    CHECK(t_by_uid(in, 3) != NULL);
  }
  dn_folder_load(s, cafe);
  CHECK(cafe->nmsg == 2 && t_by_uid(cafe, 5) && (t_by_uid(cafe, 5)->flags & MF_PARTIAL));
  dn_store_close(s);
}

/* a UIDVALIDITY that changed, CONDSTORE's changes, messages gone found by SEARCH, a wrong password */
TEST(imap_resync)
{
  char dir[600], why[300];
  DnStore *s;
  DnAccount *a;
  DnNet *net = NULL;
  DnImap *im = NULL;
  DnAuth au;
  DnFolder *in;
  DnMsg t;
  u32 id;
  int r;
  snprintf(dir, sizeof dir, "%s", t_path("imapstore2"));
  if (!(s = t_imap_store(dir, &a))) { CHECK(0); return; }
  dn_kv_set(&a->kv, "imap.tls", "tls");
  dn_kv_set(&a->kv, "imap.port", "993");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  dn_kv_set(&in->kv, "server.name", "INBOX");
  dn_kv_set(&in->kv, "imap.uidvalidity", "5");
  dn_kv_set(&in->kv, "imap.modseq", "100");
  memset(&t, 0, sizeof t);
  t.uid = 10;
  dn_msg_add_ex(s, in, "Subject: a\r\n\r\nx\r\n", 17, &t, &id);
  t.uid = 11;
  dn_msg_add_ex(s, in, "Subject: b\r\n\r\nx\r\n", 17, &t, &id);
  memset(&au, 0, sizeof au);
  au.token = "tok123";
  {
    const char *script =
      "S: * OK [CAPABILITY IMAP4rev1 AUTH=XOAUTH2 SASL-IR CONDSTORE] ready\n"
      "C: D1 AUTHENTICATE XOAUTH2 dXNlcj1hZGEBYXV0aD1CZWFyZXIgdG9rMTIzAQE=\n"
      "S: D1 OK [CAPABILITY IMAP4rev1 CONDSTORE] hi\n"
      "C: D2 SELECT \"INBOX\" (CONDSTORE)\n"
      "S: * 1 EXISTS\n"
      "S: * OK [UIDVALIDITY 5] ok\n"
      "S: * OK [HIGHESTMODSEQ 120] ok\n"
      "S: D2 OK\n"
      "C: D3 UID FETCH 1:11 (UID FLAGS) (CHANGEDSINCE 100)\n"
      "S: * 1 FETCH (UID 11 FLAGS (\\Seen) MODSEQ (110))\n"
      "S: D3 OK\n"
      "C: D4 UID FETCH 12:* (UID RFC822.SIZE INTERNALDATE)\n"
      "S: * 1 FETCH (UID 11 RFC822.SIZE 17 INTERNALDATE \"18-Nov-2026 11:00:00 +0000\")\n"
      "S: D4 OK\n"
      "C: D5 UID SEARCH ALL\n"
      "S: * SEARCH 11\n"
      "S: D5 OK\n"
      /* the second sync: a new UIDVALIDITY */
      "C: D6 SELECT \"INBOX\" (CONDSTORE)\n"
      "S: * 1 EXISTS\n"
      "S: * OK [UIDVALIDITY 6] ok\n"
      "S: D6 OK\n"
      "C: D7 UID FETCH 1:* (UID RFC822.SIZE INTERNALDATE)\n"
      "S: * 1 FETCH (UID 1 RFC822.SIZE 17 INTERNALDATE \"18-Nov-2026 11:00:00 +0000\")\n"
      "S: D7 OK\n"
      "C: D8 UID FETCH 1 (UID FLAGS INTERNALDATE BODY.PEEK[])\n"
      "S: * 1 FETCH (UID 1 FLAGS () BODY[] {15}\n"
      "S: Subject: c\n"
      "S: \n"
      "S: x)\n"
      "S: D8 OK\n";
    dn_memnet_new(script, &net);
    CHECK(dn_imap_new(s, a->id, net, &au, NULL, &im) == DN_OK);
    if (!im) { dn_memnet_free(net); dn_store_close(s); return; }
    dn_imap_queue(im, DN_IMAP_SYNC_FOLDER, in->id, 0);
    r = t_run_imap(im, 1000);
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_imap_error(im));
    in = dn_folder_of_kind(s, a->id, FK_INBOX);
    CHECK(in->nmsg == 1 && in->msg[0].uid == 11 && (in->msg[0].flags & MF_READ));
    dn_imap_queue(im, DN_IMAP_SYNC_FOLDER, in->id, 0);
    r = t_run_imap(im, 1000);
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_imap_error(im));
    CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
    if (why[0]) printf("   %s\n", why);
    CHECK(in->nmsg == 1 && in->msg[0].uid == 1 && !strcmp(in->msg[0].subject, "c"));
    CHECK(dn_kv_int(&in->kv, "imap.uidvalidity", 0) == 6);
    dn_imap_free(im);
    dn_memnet_free(net);
  }
  {
    /* no STARTTLS offered: nothing is sent */
    const char *script =
      "S: * OK [CAPABILITY IMAP4rev1 AUTH=PLAIN] ready\n"
      "X:\n";
    dn_kv_set(&a->kv, "imap.tls", "starttls");
    dn_kv_set(&a->kv, "imap.port", "143");
    dn_memnet_new(script, &net);
    au.token = NULL;
    au.pass = "secret";
    dn_imap_new(s, a->id, net, &au, NULL, &im);
    dn_imap_queue(im, DN_IMAP_SYNC, 0, 0);
    r = t_run_imap(im, 1000);
    CHECK_INT(r, DN_ETLS);
    CHECK(strstr(dn_imap_error(im), "STARTTLS") != NULL);
    dn_imap_free(im);
    dn_memnet_free(net);
  }
  {
    const char *script =
      "S: * OK [CAPABILITY IMAP4rev1 AUTH=PLAIN SASL-IR] ready\n"
      "C: *\n"
      "S: D1 NO [AUTHENTICATIONFAILED] wrong\n";
    dn_kv_set(&a->kv, "imap.tls", "tls");
    dn_kv_set(&a->kv, "imap.port", "993");
    dn_memnet_new(script, &net);
    dn_imap_new(s, a->id, net, &au, NULL, &im);
    dn_imap_queue(im, DN_IMAP_SYNC, 0, 0);
    r = t_run_imap(im, 1000);
    CHECK_INT(r, DN_EPROTO);
    CHECK(strstr(dn_imap_error(im), "did not accept") != NULL);
    CHECK(dn_imap_step(im, 1000) == DN_OK);     /* the queue was emptied: not tried again */
    dn_imap_free(im);
    dn_memnet_free(net);
  }
  {
    /* tls=none is refused before anything is opened */
    dn_kv_set(&a->kv, "imap.tls", "none");
    CHECK(dn_imap_new(s, a->id, NULL, &au, NULL, &im) == DN_ETLS);
    dn_kv_set(&a->kv, "imap.tls", "tls");
  }
  dn_store_close(s);
}

/* fetching on demand: a whole message, a part, the structure; IDLE and APPEND */
TEST(imap_demand)
{
  char dir[600], why[300];
  DnStore *s;
  DnAccount *a;
  DnNet *net = NULL;
  DnImap *im = NULL;
  DnAuth au;
  DnFolder *in, *drafts;
  DnMsg t;
  DnBuf part, st;
  u32 id, did;
  int r;
  snprintf(dir, sizeof dir, "%s", t_path("imapstore3"));
  if (!(s = t_imap_store(dir, &a))) { CHECK(0); return; }
  dn_kv_set(&a->kv, "imap.tls", "tls");
  dn_kv_set(&a->kv, "imap.port", "993");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  drafts = dn_folder_of_kind(s, a->id, FK_DRAFTS);
  dn_kv_set(&in->kv, "server.name", "INBOX");
  dn_kv_set(&in->kv, "imap.uidvalidity", "5");
  dn_kv_set(&drafts->kv, "server.name", "Drafts");
  dn_kv_set(&drafts->kv, "imap.uidvalidity", "8");
  dn_kv_set(&drafts->kv, "imap.lastuid", "40");
  memset(&t, 0, sizeof t);
  t.uid = 10;
  t.flags = MF_PARTIAL;
  dn_msg_add_ex(s, in, "Subject: a\r\n\r\n", 14, &t, &id);
  dn_msg_add(s, drafts, "Subject: draft\r\n\r\nwords\r\n", 25, MF_DRAFT | MF_READ, dn_time_make(2026, 11, 18, 9, 0, 0, 0), &did);
  CHECK(dn_imap_append_later(s, drafts, did) == DN_OK);
  memset(&au, 0, sizeof au);
  au.pass = "p\"w";
  dn_buf_init(&part);
  dn_buf_init(&st);
  {
    const char *script =
      "S: * OK ready\n"
      "C: D1 CAPABILITY\n"
      "S: * CAPABILITY IMAP4rev1 IDLE UIDPLUS\n"
      "S: D1 OK\n"
      "C: D2 LOGIN \"ada\" \"p\\\"w\"\n"
      "S: D2 OK\n"
      "C: D3 CAPABILITY\n"
      "S: * CAPABILITY IMAP4rev1 IDLE UIDPLUS\n"
      "S: D3 OK\n"
      "C: D4 SELECT \"INBOX\"\n"
      "S: * OK [UIDVALIDITY 5] ok\n"
      "S: D4 OK\n"
      "C: D5 UID FETCH 10 (UID BODY.PEEK[])\n"
      "S: * 1 FETCH (UID 10 BODY[] {19}\n"
      "S: Subject: a\n"
      "S: \n"
      "S: whole)\n"
      "S: D5 OK\n"
      "C: D6 UID FETCH 10 (UID BODY.PEEK[2]<0.4>)\n"
      "S: * 1 FETCH (UID 10 BODY[2]<0> {3}\n"
      "S: abc)\n"
      "S: D6 OK\n"
      "C: D7 UID FETCH 10 (UID BODYSTRUCTURE)\n"
      "S: * 1 FETCH (UID 10 BODYSTRUCTURE (\"text\" \"plain\" NIL NIL NIL \"7bit\" 5 1))\n"
      "S: D7 OK\n"
      "C: I8 IDLE\n"
      "S: + idling\n"
      "S: * 2 EXISTS\n"
      "C: DONE\n"
      "S: I8 OK\n"
      "C: D9 SELECT \"INBOX\"\n"
      "S: * 2 EXISTS\n"
      "S: * OK [UIDVALIDITY 5] ok\n"
      "S: D9 OK\n"
      "C: D10 UID FETCH 1:10 (UID FLAGS)\n"
      "S: * 1 FETCH (UID 10 FLAGS ())\n"
      "S: D10 OK\n"
      "C: D11 UID FETCH 11:* (UID RFC822.SIZE INTERNALDATE)\n"
      "S: D11 OK\n"
      "C: I12 IDLE\n"
      "S: + idling\n"
      "C: DONE\n"
      "S: I12 OK\n"
      "C: D13 SELECT \"Drafts\"\n"
      "S: * OK [UIDVALIDITY 8] ok\n"
      "S: D13 OK\n"
      "C: D14 APPEND \"Drafts\" (\\Seen \\Draft) \"18-Nov-2026 09:00:00 +0000\" {25}\n"
      "S: + go\n"
      "C: Subject: draft\n"
      "C: \n"
      "C: words\n"
      "C: \n"
      "S: D14 OK [APPENDUID 8 41] done\n"
      "C: D15 UID FETCH 1:41 (UID FLAGS)\n"
      "S: * 1 FETCH (UID 41 FLAGS (\\Seen \\Draft))\n"
      "S: D15 OK\n"
      "C: D16 UID FETCH 42:* (UID RFC822.SIZE INTERNALDATE)\n"
      "S: D16 OK\n"
      "C: D17 LOGOUT\n"
      "S: D17 OK\n";
    dn_memnet_new(script, &net);
    dn_imap_new(s, a->id, net, &au, NULL, &im);
    if (!im) { dn_memnet_free(net); dn_store_close(s); return; }
    dn_imap_queue(im, DN_IMAP_FETCH, in->id, id);
    r = t_run_imap(im, 1000);
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_imap_error(im));
    id = dn_imap_last_id(im);
    CHECK(dn_msg_get(in, id) && !(dn_msg_get(in, id)->flags & MF_PARTIAL) && dn_msg_get(in, id)->uid == 10);
    dn_imap_queue_part(im, in->id, id, "2", 0, 4, &part);
    dn_imap_queue_structure(im, in->id, id, &st);
    dn_imap_queue(im, DN_IMAP_IDLE, in->id, 0);
    /* IDLE goes on until something else is asked for */
    {
      int was = 0, rises = 0;
      for (r = 0; r < 2000 && rises < 2 && dn_imap_step(im, 0) == DN_EAGAIN; r++) {
        if (dn_imap_idling(im) && !was) rises++;
        was = dn_imap_idling(im);
      }
    }
    CHECK(dn_imap_idling(im));
    CHECK_STR(dn_buf_str(&part), "abc");
    CHECK(strstr(dn_buf_str(&st), "BODYSTRUCTURE") != NULL);
    dn_imap_queue(im, DN_IMAP_SYNC_FOLDER, drafts->id, 0);
    dn_imap_queue(im, DN_IMAP_LOGOUT, 0, 0);
    r = t_run_imap(im, 1000);
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_imap_error(im));
    CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
    if (why[0]) printf("   %s\n", why);
    CHECK(dn_msg_get(drafts, did) && dn_msg_get(drafts, did)->uid == 41);
    dn_imap_free(im);
    dn_memnet_free(net);
  }
  dn_buf_free(&part);
  dn_buf_free(&st);
  dn_store_close(s);
}

/* (round 3) More Results on the Server: UID SEARCH TEXT, the matches not here brought down as headers */
TEST(imap_server_search)
{
  char dir[600], why[300];
  DnStore *s;
  DnAccount *a;
  DnNet *net = NULL;
  DnImap *im = NULL;
  DnAuth au;
  DnFolder *in;
  DnMsg t;
  u32 id, found = 0, brought = 0;
  int r, i, n = 0;
  snprintf(dir, sizeof dir, "%s", t_path("imapstore4"));
  t_mkdir(dir);
  if (!(s = t_imap_store(dir, &a))) { CHECK(0); return; }
  dn_kv_set(&a->kv, "imap.tls", "tls");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  dn_kv_set(&in->kv, "server.name", "INBOX");
  dn_kv_set(&in->kv, "imap.uidvalidity", "5");
  dn_kv_set(&in->kv, "imap.lastuid", "30");
  memset(&t, 0, sizeof t);
  t.uid = 30;
  dn_msg_add_ex(s, in, "Subject: budget now\r\n\r\nhere\r\n", 30, &t, &id);
  memset(&au, 0, sizeof au);
  au.pass = "pw";
  {
    const char *script =
      "S: * OK ready\n"
      "C: D1 CAPABILITY\n"
      "S: * CAPABILITY IMAP4rev1 UIDPLUS\n"
      "S: D1 OK\n"
      "C: D2 LOGIN \"ada\" \"pw\"\n"
      "S: D2 OK\n"
      "C: D3 CAPABILITY\n"
      "S: * CAPABILITY IMAP4rev1 UIDPLUS\n"
      "S: D3 OK\n"
      "C: D4 SELECT \"INBOX\"\n"
      "S: * OK [UIDVALIDITY 5] ok\n"
      "S: D4 OK\n"
      "C: D5 UID SEARCH CHARSET UTF-8 TEXT {7}\n"
      "S: + go\n"
      "C: budg\303\251t\n"
      "S: * SEARCH 4 30 12\n"
      "S: D5 OK\n"
      "C: D6 UID FETCH 4,12 (UID FLAGS INTERNALDATE BODY.PEEK[HEADER] BODYSTRUCTURE)\n"
      "S: * 1 FETCH (UID 4 FLAGS (\\Seen) INTERNALDATE \"02-Jan-2025 10:00:00 +0000\" BODY[HEADER] {23}\n"
      "S: Subject: old budget\n"
      "S: \n"
      "S:  BODYSTRUCTURE (\"text\" \"plain\" NIL NIL NIL \"7bit\" 5 1))\n"
      "S: * 2 FETCH (UID 12 FLAGS () INTERNALDATE \"03-Jan-2025 10:00:00 +0000\" BODY[HEADER] {23}\n"
      "S: Subject: budget two\n"
      "S: \n"
      "S:  BODYSTRUCTURE (\"text\" \"plain\" NIL NIL NIL \"7bit\" 5 1))\n"
      "S: D6 OK\n"
      "C: D7 LOGOUT\n"
      "S: D7 OK\n";
    dn_memnet_new(script, &net);
    dn_imap_new(s, a->id, net, &au, NULL, &im);
    if (!im) { dn_memnet_free(net); dn_store_close(s); return; }
    CHECK(dn_imap_queue_search(im, in->id, "") == DN_EINVAL);
    CHECK(dn_imap_queue_search(im, in->id, "budg\303\251t") == DN_OK);
    dn_imap_queue(im, DN_IMAP_LOGOUT, 0, 0);
    r = t_run_imap(im, 1000);
    CHECK_INT(r, DN_OK);
    if (r) printf("   %s\n", dn_imap_error(im));
    CHECK(dn_memnet_done(net, why, sizeof why) == DN_OK);
    if (why[0]) printf("   %s\n", why);
    dn_imap_search_result(im, &found, &brought);
    CHECK_INT(found, 3);
    CHECK_INT(brought, 2);
    CHECK_INT(dn_imap_new_mail(im), 0);
    for (i = 0; i < in->nmsg; i++) if (in->msg[i].uid == 4 || in->msg[i].uid == 12) { n++; CHECK(in->msg[i].flags & MF_PARTIAL); }
    CHECK_INT(n, 2);
    CHECK_STR(dn_kv_get(&in->kv, "imap.lastuid"), "30");          /* the sync's place is not moved */
    dn_imap_free(im);
    dn_memnet_free(net);
  }
  dn_store_close(s);
}

static void imap_tests(void)
{
  RUN(imap_parse);
  RUN(imap_uidsets);
  RUN(imap_structure);
  RUN(imap_sync);
  RUN(imap_resync);
  RUN(imap_demand);
  RUN(imap_server_search);
}
