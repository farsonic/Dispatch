/* test_oom.c - out of memory everywhere: each allocation of the main readers and writers fails in
 * turn (dn_alloc_fail_after), and every one must fail cleanly - no crash, no leak (LeakSanitizer
 * checks at the end), the error passed up */

static void oom_one(const char *raw, size_t n)
{
  DnMime m;
  DnSummary s;
  DnDoc *d;
  DnQuery *q;
  DnCompose c;
  DnBuf b;
  char *t;
  if (dn_mime_parse(raw, n, &m) == DN_OK) {
    dn_buf_init(&b);
    if (m.text >= 0) dn_part_text(&m, m.text, &b);
    dn_buf_free(&b);
    dn_mime_free(&m);
  }
  if (dn_summarize(raw, n, &s) == DN_OK) dn_summary_free(&s);
  if (dn_html_parse(raw, n, &d) == DN_OK) { t = dn_doc_text(d); dn_free(t); dn_doc_free(d); }
  if (dn_query_parse("from:ada budget -is:read received:\"this week\"", &q) == DN_OK) dn_query_free(q);
  dn_compose_init(&c);
  if (dn_compose_respond(&c, raw, n, DN_FORWARD, DN_QUOTE_HEADER, NULL, 0) == DN_OK) {
    dn_buf_init(&b);
    c.date = 1;
    dn_compose_build(&c, 1, &b);
    dn_buf_free(&b);
  }
  dn_compose_free(&c);
}

TEST(out_of_memory)
{
  long k, total;
  int clean = 1;
  /* how many allocations one pass makes */
  dn_alloc_fail_after(-1);
  total = dn_alloc_count();
  oom_one(mime_msg, sizeof mime_msg - 1);
  total = dn_alloc_count() - total;
  CHECK(total > 50);
  for (k = 0; k < total + 5; k++) {
    dn_alloc_fail_after(k);
    oom_one(mime_msg, sizeof mime_msg - 1);
  }
  dn_alloc_fail_after(-1);
  /* the store too: opening, adding, reading back */
  {
    DnStore *s = NULL;
    long before;
    char *m = mkmsg(1, NULL);
    const char *dir = fresh_dir("store_oom");
    before = dn_alloc_count();
    if (dn_store_open(dir, &s) == DN_OK) {
      DnAccount *a = dn_account_add(s, DN_ACC_LOCAL, "L", "");
      if (a) dn_msg_add(s, dn_folder_of_kind(s, a->id, FK_INBOX), m, strlen(m), 0, 1, NULL);
      dn_store_close(s);
    }
    total = dn_alloc_count() - before;
    for (k = 0; k < total + 5; k++) {
      s = NULL;
      fresh_dir("store_oom");
      dn_alloc_fail_after(k);
      if (dn_store_open(dir, &s) == DN_OK) {
        DnAccount *a = dn_account_add(s, DN_ACC_LOCAL, "L", "");
        if (a) {
          DnFolder *f = dn_folder_of_kind(s, a->id, FK_INBOX);
          if (f) dn_msg_add(s, f, m, strlen(m), 0, 1, NULL);
        }
        dn_alloc_fail_after(-1);
        dn_store_close(s);
      }
      dn_alloc_fail_after(-1);
      /* whatever failed, what is on disk opens again */
      if (dn_store_open(dir, &s) == DN_OK) {
        int i;
        for (i = 0; i < s->nfold; i++) if (dn_folder_load(s, s->fold[i])) clean = 0;
        dn_store_close(s);
      } else clean = 0;
    }
    dn_free(m);
  }
  CHECK(clean);
}

static void oom_tests(void)
{
  RUN(out_of_memory);
}
