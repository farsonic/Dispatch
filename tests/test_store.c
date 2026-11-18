/* test_store.c - core/model.c, core/summary.c and core/store.c */

static char store_dir[600];

/* a fresh, empty drawer for a store: the files a store makes removed by name (never a recursive
   delete, and no shell, so it works the same on the Amiga) */
static const char *fresh_dir(const char *name)
{
  static const char *const fixed[] = { "store.txt", "store.new", "store.old" };
  static const char *const ext[] = { "mbx", "idx", "mbx.new", "idx.new" };
  char p[700];
  int i, k;
  snprintf(store_dir, sizeof store_dir, "%s/%s", t_tmpdir(), name);
  if (t_mkdir(store_dir) != 0) printf("could not make %s\n", store_dir);
  for (i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s/%s", store_dir, fixed[i]); remove(p); }
  for (i = 0; i < 40; i++)
    for (k = 0; k < 4; k++) { snprintf(p, sizeof p, "%s/f%d.%s", store_dir, i, ext[k]); remove(p); }
  return store_dir;
}

static char *fpath(DnStore *s, DnFolder *f, const char *ext)
{
  char name[40];
  sprintf(name, "f%u.%s", f->id, ext);
  return dn_store_path(s, name);
}
static long file_size(const char *path)
{
  size_t n;
  char *d = t_slurp(path, &n);
  if (!d) return -1;
  dn_free(d);
  return (long)n;
}

static char *mkmsg(int i, const char *extra)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_buf_printf(&b, "From: Sender %d <s%d@example.org>\r\nTo: Ada <ada@example.com>\r\nCc: bob@example.net\r\n"
                "Subject: Message number %d\r\nDate: Tue, 17 Nov 2026 10:%02d:00 +0000\r\nMessage-ID: <m%d@example.org>\r\n%s\r\n"
                "Body of message %d.\r\n", i, i, i, i % 60, i, extra ? extra : "", i);
  return dn_buf_take(&b);
}

TEST(kv_and_kinds)
{
  DnKV kv = { NULL, NULL, 0 };
  CHECK(dn_kv_set(&kv, "imap.host", "mail.example.com") == DN_OK);
  CHECK(dn_kv_setint(&kv, "imap.port", 993) == DN_OK);
  CHECK(dn_kv_set(&kv, "imap.host", "imap.example.com") == DN_OK);
  CHECK_STR(dn_kv_get(&kv, "imap.host"), "imap.example.com");
  CHECK_INT(dn_kv_int(&kv, "imap.port", 143), 993);
  CHECK_INT(dn_kv_int(&kv, "missing", 7), 7);
  CHECK(dn_kv_set(&kv, "imap.host", NULL) == DN_OK && kv.n == 1 && !dn_kv_get(&kv, "imap.host"));
  dn_kv_free(&kv);
  CHECK_INT(dn_folder_kind_id("junk"), FK_JUNK);
  CHECK_STR(dn_folder_kind_title(FK_SENT), "Sent Items");
  CHECK_INT(dn_folder_kind_id("whatever"), FK_CUSTOM);
}

TEST(summaries)
{
  DnSummary s;
  const char *m = "From: =?utf-8?q?Ren=C3=A9e?= <renee@example.org>\r\nTo: a@example.com, \"B\" <b@example.com>\r\n"
                  "Subject: RE: Fw: Budget\r\nDate: Wed, 18 Nov 2026 09:00:00 +0100\r\nMessage-ID: <x1@example.org>\r\n"
                  "In-Reply-To: <p@example.org>\r\nReferences: <root@example.org> <p@example.org>\r\nX-Priority: 1 (Highest)\r\n"
                  "Disposition-Notification-To: renee@example.org\r\nContent-Type: multipart/mixed; boundary=b\r\n\r\n"
                  "--b\r\nContent-Type: text/html\r\n\r\n<p>Hello   <b>there</b>,</p><p>the numbers.</p>\r\n"
                  "--b\r\nContent-Type: application/pdf; name=a.pdf\r\n\r\n%PDF\r\n--b--\r\n";
  CHECK(dn_summarize(m, strlen(m), &s) == DN_OK);
  CHECK_STR(s.from_name, "Ren\303\251e");
  CHECK_STR(s.from_addr, "renee@example.org");
  CHECK_STR(s.rcpt, "a@example.com, B <b@example.com>");
  CHECK_STR(s.subject, "RE: Fw: Budget");
  CHECK_STR(s.preview, "Hello there, the numbers.");
  CHECK_STR(s.msgid, "x1@example.org");
  CHECK(s.date == dn_time_make(2026, 11, 18, 8, 0, 0, 0));
  CHECK(dn_hash_eq(s.id, dn_id_hash("<x1@example.org>")));
  CHECK(dn_hash_eq(s.parent, dn_id_hash("p@example.org")));
  CHECK(dn_hash_eq(s.root, dn_id_hash("root@example.org")));
  CHECK((s.flags & MF_ATTACH) && (s.flags & MF_HTML) && (s.flags & MF_RECEIPT));
  CHECK(((s.flags & MF_IMP_MASK) >> MF_IMP_SHIFT) == DN_IMP_HIGH);
  dn_summary_free(&s);
  CHECK(dn_summarize("", 0, &s) == DN_OK && !strcmp(s.subject, "") && s.date == 0);
  dn_summary_free(&s);
  CHECK_STR(dn_subject_base("RE: Fw: AW:  Budget"), "Budget");
  CHECK_STR(dn_subject_base("Re[2]: Re(3):x"), "x");
  CHECK_STR(dn_subject_base("Reply needed"), "Reply needed");
  CHECK_STR(dn_subject_base("[list] Re: topic"), "[list] Re: topic");
}

TEST(store_basics)
{
  DnStore *s;
  DnAccount *a;
  DnFolder *in, *arch, *sub;
  u32 id1, id2, id3;
  char *m;
  DnBuf raw;
  const char *dir = fresh_dir("store1");
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return;
  CHECK(dn_cat_find(s, "red category") == 4);
  a = dn_account_add(s, DN_ACC_IMAP, "Work", "ada@example.com");
  CHECK(a != NULL);
  if (!a) { dn_store_close(s); return; }
  dn_kv_set(&a->kv, "imap.host", "imap.example.com");
  dn_kv_setint(&a->kv, "imap.port", 993);
  a->fullname = (dn_free(a->fullname), dn_strdup("Ada Lovelace"));
  CHECK_INT(dn_store_folder_count(s), 7);
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  arch = dn_folder_of_kind(s, a->id, FK_ARCHIVE);
  CHECK(in && arch && !strcmp(in->name, "Inbox"));
  sub = dn_folder_add(s, a->id, in->id, "Projects \303\251t\303\251", FK_CUSTOM);
  CHECK(sub != NULL);
  m = mkmsg(1, "Importance: low\r\n"); CHECK(dn_msg_add(s, in, m, strlen(m), 0, 1000, &id1) == DN_OK); dn_free(m);
  m = mkmsg(2, NULL); CHECK(dn_msg_add(s, in, m, strlen(m), MF_READ, 2000, &id2) == DN_OK); dn_free(m);
  m = mkmsg(3, NULL); CHECK(dn_msg_add(s, in, m, strlen(m), 0, 3000, &id3) == DN_OK); dn_free(m);
  CHECK(id1 == 1 && id2 == 2 && id3 == 3);
  {
    /* a POP3 message with its UIDL, marks and categories given */
    DnMsg t;
    u32 id4;
    memset(&t, 0, sizeof t);
    t.flags = MF_READ | MF_FLAGGED;
    t.cats = 3;
    t.received = 4000;
    t.srvid = "UIDL-0042";
    m = mkmsg(4, NULL);
    CHECK(dn_msg_add_ex(s, sub, m, strlen(m), &t, &id4) == DN_OK);
    dn_free(m);
    CHECK(dn_msg_get(sub, id4) && !strcmp(dn_msg_get(sub, id4)->srvid, "UIDL-0042") && dn_msg_get(sub, id4)->cats == 3);
  }
  CHECK(in->total == 3 && in->unread == 2);
  CHECK(DN_MSG_IMP(dn_msg_get(in, id1)) == DN_IMP_LOW);
  CHECK(dn_msg_set_flags(s, in, id1, MF_READ | MF_FLAGGED, 0) == DN_OK);
  CHECK(in->unread == 1);
  CHECK(dn_msg_set_cats(s, in, id1, 1u << 4) == DN_OK);
  CHECK(dn_msg_set_due(s, in, id1, 5000) == DN_OK);
  CHECK(dn_msg_set_uid(s, in, id3, 4242) == DN_OK);
  CHECK(dn_msg_set_importance(s, in, id3, DN_IMP_HIGH) == DN_OK);
  CHECK(dn_msg_move(s, in, id2, arch, NULL) == DN_OK);
  CHECK(in->total == 2 && arch->total == 1 && dn_msg_get(in, id2) == NULL);
  CHECK(dn_msg_get(arch, 1) && (dn_msg_get(arch, 1)->flags & MF_READ));
  dn_section_add(s, "signature", 0);
  dn_kv_set(&dn_section_get(s, "signature", 1)->kv, "text", "Ada\nLine two \\ slash");
  CHECK(dn_store_save(s) == DN_OK);
  dn_store_close(s);
  /* again from the files */
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return;
  a = s->nacc ? s->acc[0] : NULL;
  CHECK(a && a->kind == DN_ACC_IMAP && !strcmp(a->fullname, "Ada Lovelace") && dn_kv_int(&a->kv, "imap.port", 0) == 993);
  in = a ? dn_folder_of_kind(s, a->id, FK_INBOX) : NULL;
  CHECK(in && in->total == 2 && in->unread == 0 + 1 && !in->loaded);
  sub = a ? dn_folder_find(s, a->id, in ? in->id : 0, "Projects \303\251t\303\251") : NULL;
  CHECK(sub != NULL);
  if (sub && dn_folder_load(s, sub) == DN_OK) CHECK(sub->nmsg == 1 && !strcmp(sub->msg[0].srvid, "UIDL-0042") && (sub->msg[0].flags & MF_FLAGGED));
  CHECK_STR(dn_kv_get(&dn_section_get(s, "signature", 1)->kv, "text"), "Ada\nLine two \\ slash");
  if (in && dn_folder_load(s, in) == DN_OK) {
    DnMsg *x = dn_msg_get(in, id1), *y = dn_msg_get(in, id3);
    CHECK(x && (x->flags & MF_FLAGGED) && (x->flags & MF_READ) && x->cats == (1u << 4) && x->due == 5000);
    CHECK(x && !strcmp(x->subject, "Message number 1") && !strcmp(x->from_name, "Sender 1") && !strcmp(x->rcpt, "Ada <ada@example.com>, bob@example.net"));
    CHECK(y && y->uid == 4242 && DN_MSG_IMP(y) == DN_IMP_HIGH && y->received == 3000);
    CHECK(y && !strcmp(y->preview, "Body of message 3."));
    dn_buf_init(&raw);
    CHECK(dn_msg_read(s, in, id3, &raw) == DN_OK);
    m = mkmsg(3, NULL);
    CHECK_STR(dn_buf_str(&raw), m);
    dn_free(m);
    dn_buf_free(&raw);
    CHECK(dn_msg_delete(s, in, id1) == DN_OK);
    CHECK(in->total == 1 && in->garbage > 0);
    CHECK(dn_folder_compact(s, in) == DN_OK && in->garbage == 0);
    dn_buf_init(&raw);
    CHECK(dn_msg_read(s, in, id3, &raw) == DN_OK && strstr(dn_buf_str(&raw), "Body of message 3."));
    dn_buf_free(&raw);
    CHECK(dn_msg_set_flags(s, in, id3, MF_PINNED, 0) == DN_OK);
    dn_folder_unload(s, in);
    CHECK(dn_folder_load(s, in) == DN_OK && in->nmsg == 1 && (in->msg[0].flags & MF_PINNED) && in->msg[0].uid == 4242);
  }
  /* folders: no loops, deleting takes subfolders */
  if (in && sub) {
    CHECK(dn_folder_move(s, in, sub->id) == DN_EINVAL);
    CHECK(dn_folder_rename(s, sub, "Later") == DN_OK);
    CHECK(dn_folder_delete(s, in) == DN_OK);
    CHECK(dn_store_folder_count(s) == 6 && !dn_folder_find(s, a->id, 0, "Later"));
  }
  CHECK(a && dn_account_remove(s, a->id) == DN_OK && s->nfold == 0 && s->nacc == 0);
  dn_store_close(s);
}

TEST(store_recovery)
{
  DnStore *s;
  DnAccount *a;
  DnFolder *in;
  char *m, *ip, *dp, *data;
  size_t n;
  int i;
  FILE *fp;
  const char *dir = fresh_dir("store2");
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "Local", "");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  for (i = 1; i <= 5; i++) { m = mkmsg(i, NULL); dn_msg_add(s, in, m, strlen(m), i == 2 ? MF_READ : 0, (DnTime)i, NULL); dn_free(m); }
  dn_msg_set_flags(s, in, 3, MF_FLAGGED, 0);
  ip = fpath(s, in, "idx");
  dp = fpath(s, in, "mbx");
  /* 1: the index cut short in the middle of a record, as a crash would leave it */
  dn_folder_unload(s, in);
  data = t_slurp(ip, &n);
  CHECK(data != NULL);
  if (data && (fp = fopen(ip, "wb"))) { fwrite(data, 1, n - 30, fp); fclose(fp); }
  dn_free(data);
  CHECK(dn_folder_load(s, in) == DN_OK);
  CHECK_INT(in->nmsg, 5);
  CHECK(in->nmsg == 5 && !strcmp(in->msg[4].subject, "Message number 5") && in->unread == 4);
  CHECK(dn_msg_get(in, 3) && (dn_msg_get(in, 3)->flags & MF_FLAGGED));
  /* 2: the index gone: made again from the data file (marks as the messages came) */
  dn_folder_unload(s, in);
  remove(ip);
  CHECK(dn_folder_load(s, in) == DN_OK && in->nmsg == 5);
  CHECK(dn_msg_get(in, 2) && (dn_msg_get(in, 2)->flags & MF_READ));
  /* 3: a message appended to the data file whose index record never got written */
  {
    long before = file_size(ip);
    m = mkmsg(6, NULL);
    dn_msg_add(s, in, m, strlen(m), 0, 6, NULL);
    dn_free(m);
    dn_folder_unload(s, in);
    data = t_slurp(ip, &n);
    if (data && (fp = fopen(ip, "wb"))) { fwrite(data, 1, (size_t)before, fp); fclose(fp); }
    dn_free(data);
    CHECK(dn_folder_load(s, in) == DN_OK && in->nmsg == 6 && !strcmp(in->msg[5].subject, "Message number 6"));
  }
  /* 4: a message half-written to the data file: left out, the rest fine */
  dn_folder_unload(s, in);
  if ((fp = fopen(dp, "ab"))) { fwrite("DnM1\000\000\020\000\000\000\000\007", 1, 12, fp); fwrite("partial", 1, 7, fp); fclose(fp); }
  CHECK(dn_folder_load(s, in) == DN_OK && in->nmsg == 6);
  /* 5: garbage for an index */
  dn_folder_unload(s, in);
  if ((fp = fopen(ip, "wb"))) { fwrite("not an index at all", 1, 19, fp); fclose(fp); }
  CHECK(dn_folder_load(s, in) == DN_OK && in->nmsg == 6);
  CHECK(dn_folder_rebuild(s, in) == DN_OK && in->nmsg == 6);
  /* 6: a crash between writing store.new and putting it in place: store.new is read */
  dn_store_save_force(s);
  dn_store_close(s);
  {
    char *p = dn_strdup(t_path("store2/store.txt")), *q = dn_strdup(t_path("store2/store.new"));
    rename(p, q);
    dn_free(p);
    dn_free(q);
  }
  CHECK(dn_store_open(dir, &s) == DN_OK && s && s->nacc == 1 && s->nfold == 7);
  dn_free(ip);
  dn_free(dp);
  dn_store_close(s);
  /* a drawer that isn't there (in the test drawer: "/x" is the parent drawer on the Amiga) */
  CHECK(dn_store_open(t_path("nonexistent/x"), &s) == DN_EIO);
}

TEST(store_categories_and_many)
{
  DnStore *s;
  DnAccount *a;
  DnFolder *in;
  int i, k;
  char *m;
  const char *dir = fresh_dir("store3");
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "Local", "");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  k = dn_cat_add(s, "Travel", 0x123456);
  CHECK(k == 6 && dn_cat_add(s, "travel", 0) == 6);
  for (i = 1; i <= 2000; i++) {
    m = mkmsg(i, NULL);
    if (dn_msg_add(s, in, m, strlen(m), i % 3 ? MF_READ : 0, (DnTime)i, NULL)) { dn_free(m); CHECK(0); break; }
    dn_free(m);
  }
  dn_msg_set_cats(s, in, 10, (1u << 6) | 1);
  CHECK(dn_cat_rename(s, 6, "Trips") == DN_OK && dn_cat_find(s, "Trips") == 6);
  dn_folder_unload(s, in);
  CHECK(dn_cat_remove(s, 6) == DN_OK && dn_cat_find(s, "Trips") == -1);
  CHECK(dn_folder_load(s, in) == DN_OK && in->nmsg == 2000 && dn_msg_get(in, 10)->cats == 1);
  CHECK_INT(in->unread, 666);
  CHECK(dn_msg_get(in, 1999) && !strcmp(dn_msg_get(in, 1999)->subject, "Message number 1999"));
  for (i = 1; i <= 2000; i += 2) dn_msg_delete(s, in, (u32)i);
  CHECK(dn_folder_compact(s, in) == DN_OK && in->nmsg == 1000);
  dn_folder_unload(s, in);
  CHECK(dn_folder_load(s, in) == DN_OK && in->nmsg == 1000 && in->msg[0].id == 2 && in->nextid == 2001);
  dn_store_close(s);
}

/* a folder's files that can't be opened for update (another program has them, or vamos) are left as
   they are: adding and marking fail, nothing is made again empty */
TEST(store_update_fails)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnFolder *in;
  u32 id1 = 0, id2 = 0;
  char *m, *dpath, *ipath;
  long dsize, isize;
  const char *dir = fresh_dir("store6");
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "Local", "");
  in = a ? dn_folder_of_kind(s, a->id, FK_INBOX) : NULL;
  CHECK(in != NULL);
  if (!in) { dn_store_close(s); return; }
  m = mkmsg(1, NULL); CHECK(dn_msg_add(s, in, m, strlen(m), 0, 1000, &id1) == DN_OK); dn_free(m);
  dpath = fpath(s, in, "mbx");
  ipath = fpath(s, in, "idx");
  dsize = file_size(dpath);
  isize = file_size(ipath);
  CHECK(dsize > 0 && isize > 0);
  dn_store_test_update_fails(1);
  m = mkmsg(2, NULL); CHECK_INT(dn_msg_add(s, in, m, strlen(m), 0, 2000, &id2), DN_EIO); dn_free(m);
  CHECK(dn_msg_set_flags(s, in, id1, MF_READ, 0) == DN_EIO);
  dn_store_test_update_fails(0);
  CHECK_INT(file_size(dpath), dsize);
  CHECK_INT(file_size(ipath), isize);
  CHECK(in->total == 1 && in->nmsg == 1 && dn_msg_get(in, id1) && !(dn_msg_get(in, id1)->flags & MF_READ));
  dn_store_close(s);
  s = NULL;
  /* from the files again: the first message is still there */
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (s) {
    in = s->nacc ? dn_folder_of_kind(s, s->acc[0]->id, FK_INBOX) : NULL;
    CHECK(in && dn_folder_load(s, in) == DN_OK && in->nmsg == 1 && dn_msg_get(in, id1) && !strcmp(dn_msg_get(in, id1)->subject, "Message number 1"));
    dn_store_close(s);
  }
  dn_free(dpath);
  dn_free(ipath);
}

/* section heads read by hand: types with digits, dots and hyphens, ids, and heads that aren't ones */
TEST(store_section_heads)
{
  DnStore *s = NULL;
  FILE *fp;
  DnSection *x;
  const char *dir = fresh_dir("store7");
  char path[700];
  snprintf(path, sizeof path, "%s/store.txt", dir);
  fp = fopen(path, "wb");
  CHECK(fp != NULL);
  if (!fp) return;
  fputs("[store]\nnext.account=5\nfuture.key=kept\n"
        "[account 4]\nkind=pop3\nname=Home\n"
        "[folder 9]\naccount=4\nkind=inbox\nname=Inbox\n"
        "[category 2]\nname=Two\ncolor=00ff00\n"
        "[x-cal.v2 17]\nurl=file\n"
        "[rule\t3]\nname=tabbed\n"
        "[Upper 1]\nname=not a head\n"
        "[]\nname=nothing\n"
        "[folder]\nname=no id\n", fp);
  fclose(fp);
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return;
  CHECK(s->nacc == 1 && s->acc[0]->id == 4 && s->acc[0]->kind == DN_ACC_POP3 && !strcmp(s->acc[0]->name, "Home"));
  CHECK(s->nfold == 1 && s->fold[0]->id == 9 && s->fold[0]->account == 4 && !strcmp(s->fold[0]->name, "Inbox"));
  CHECK_STR(s->cat[2].name, "Two");
  CHECK_STR(dn_kv_get(&s->kv, "future.key"), "kept");
  CHECK(s->next_account == 5 && s->next_folder == 10);
  x = dn_section_get(s, "x-cal.v2", 17);
  CHECK(x && !strcmp(dn_kv_get(&x->kv, "url"), "file"));
  x = dn_section_get(s, "rule", 3);
  CHECK(x && !strcmp(dn_kv_get(&x->kv, "name"), "tabbed"));
  CHECK_INT(s->nsec, 2);
  /* written and read again the same */
  CHECK(dn_store_save_force(s) == DN_OK);
  dn_store_close(s);
  s = NULL;
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return;
  CHECK(s->nacc == 1 && s->nfold == 1 && s->nsec == 2 && dn_section_get(s, "x-cal.v2", 17));
  dn_store_close(s);
}

static void store_tests(void)
{
  RUN(kv_and_kinds);
  RUN(summaries);
  RUN(store_basics);
  RUN(store_recovery);
  RUN(store_categories_and_many);
  RUN(store_update_fails);
  RUN(store_section_heads);
}
