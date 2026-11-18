/* test_mbox.c - core/mbox.c: .mbox and .eml in and out */

typedef struct { int n; char subj[8][64]; DnTime when[8]; char body[8][128]; } MbGot;
static int mb_each(void *ctx, const char *raw, size_t n, DnTime when)
{
  MbGot *g = (MbGot *)ctx;
  if (g->n < 8) {
    const char *s = strstr(raw, "Subject: "), *b = strstr(raw, "\n\n");
    size_t k = 0;
    if (s) { s += 9; while (s[k] && s[k] != '\n' && k < 63) { g->subj[g->n][k] = s[k]; k++; } }
    g->subj[g->n][k] = 0;
    g->when[g->n] = when;
    k = 0;
    if (b) { b += 2; while (b + k < raw + n && k < 127) { g->body[g->n][k] = b[k]; k++; } }
    g->body[g->n][k] = 0;
  }
  g->n++;
  return DN_OK;
}

TEST(mbox_reading)
{
  const char *mb = "From ada@example.org Tue Nov 17 10:00:00 2026\nSubject: one\n\nfirst body\n>From the start\n>>From deeper\n\n"
                   "From bob@example.net Wed Nov 18 08:30:00 2026\r\nSubject: two\r\n\r\nsecond\r\n\r\n"
                   "From someone\nSubject: three\n\nno date and no final newline";
  MbGot g;
  memset(&g, 0, sizeof g);
  CHECK(dn_mbox_read_mem(mb, strlen(mb), mb_each, &g) == DN_OK);
  CHECK_INT(g.n, 3);
  CHECK_STR(g.subj[0], "one");
  CHECK_STR(g.body[0], "first body\nFrom the start\n>From deeper\n");
  CHECK(g.when[0] == dn_time_make(2026, 11, 17, 10, 0, 0, 0));
  CHECK_STR(g.subj[1], "two\r");
  CHECK_STR(g.body[2], "no date and no final newline");
  CHECK(g.when[2] == 0);
  memset(&g, 0, sizeof g);
  CHECK(dn_mbox_read_mem("Subject: lone\n\njust one", 23, mb_each, &g) == DN_OK && g.n == 1);
  CHECK(!dn_mbox_sniff("Subject: x", 10) && dn_mbox_sniff("From x", 6));
}

TEST(mbox_writing_and_store)
{
  DnBuf b;
  DnStore *s;
  DnAccount *a;
  DnFolder *in, *imp;
  const char *raw = "From: ada@example.org\nSubject: quoting\n\nFrom here on\n>From there\nend\n";
  char *p1, *p2, *data;
  size_t n;
  int count;
  u32 id;
  dn_buf_init(&b);
  dn_mbox_write(&b, raw, strlen(raw), "ada@example.org", dn_time_make(2026, 11, 17, 10, 0, 0, 0));
  CHECK_STR(dn_buf_str(&b), "From ada@example.org Tue Nov 17 10:00:00 2026\nFrom: ada@example.org\nSubject: quoting\n\n>From here on\n>>From there\nend\n\n");
  {
    MbGot g;
    memset(&g, 0, sizeof g);
    dn_mbox_read_mem(b.p, b.n, mb_each, &g);
    CHECK(g.n == 1 && !strcmp(g.body[0], "From here on\n>From there\nend\n"));
  }
  dn_buf_free(&b);
  CHECK(dn_store_open(fresh_dir("store4"), &s) == DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "Local", "");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  imp = dn_folder_add(s, a->id, 0, "Imported", FK_CUSTOM);
  {
    int i;
    for (i = 1; i <= 4; i++) { char *m = mkmsg(i, NULL); dn_msg_add(s, in, m, strlen(m), 0, (DnTime)(1000000 * i), NULL); dn_free(m); }
  }
  p1 = dn_strdup(t_path("export.mbox"));
  p2 = dn_strdup(t_path("one.eml"));
  CHECK(dn_mbox_export(s, in, p1, &count) == DN_OK && count == 4);
  CHECK(dn_mbox_import(s, imp, p1, &count) == DN_OK && count == 4);
  CHECK(imp->nmsg == 4 && imp->unread == 0 && !strcmp(imp->msg[3].subject, "Message number 4"));
  CHECK(imp->msg[0].received == 1000000);
  {
    DnBuf x, y;
    dn_buf_init(&x); dn_buf_init(&y);
    dn_msg_read(s, in, 2, &x);
    dn_msg_read(s, imp, 2, &y);
    CHECK(x.n == y.n && !memcmp(x.p, y.p, x.n));     /* the bytes survive the round trip */
    dn_buf_free(&x); dn_buf_free(&y);
  }
  CHECK(dn_eml_export(s, in, 3, p2) == DN_OK);
  data = t_slurp(p2, &n);
  CHECK(data && strstr(data, "Subject: Message number 3"));
  dn_free(data);
  CHECK(dn_eml_import(s, imp, p2, &id) == DN_OK && dn_msg_get(imp, id) && !strcmp(dn_msg_get(imp, id)->subject, "Message number 3"));
  CHECK(dn_mbox_import(s, imp, t_path("nonexistent.mbox"), &count) == DN_ENOTFOUND);
  dn_free(p1);
  dn_free(p2);
  dn_store_close(s);
}

static void mbox_tests(void)
{
  RUN(mbox_reading);
  RUN(mbox_writing_and_store);
}
