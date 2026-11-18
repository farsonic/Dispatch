/* test_find.c - core/search.c, core/thread.c (conversations, sorting, groups) and core/rules.c */

static DnMsg fm(u32 id, const char *from_name, const char *from_addr, const char *rcpt, const char *subject, const char *preview, DnTime date, u32 flags)
{
  DnMsg m;
  memset(&m, 0, sizeof m);
  m.id = id;
  m.from_name = from_name; m.from_addr = from_addr; m.rcpt = rcpt; m.subject = subject; m.preview = preview; m.srvid = "";
  m.date = date; m.received = date; m.flags = flags; m.len = 1000 * id;
  return m;
}

static int qm(const char *q, const DnMsg *m, const DnMatchEnv *env)
{
  DnQuery *qq = NULL;
  int hit;
  if (dn_query_parse(q, &qq)) return -1;
  hit = dn_query_match(qq, m, env);
  dn_query_free(qq);
  return hit;
}

TEST(search_language)
{
  DnTime d = dn_time_make(2026, 10, 15, 12, 0, 0, 0), now = dn_time_make(2026, 11, 18, 10, 0, 0, 0);
  DnMsg m = fm(1, "Ada Gvo\305\276\304\221ar", "ada@example.org", "Bob <bob@example.com>, carol@example.net",
               "Meeting about the Budget", "Please find the draft attached", d, MF_ATTACH | (DN_IMP_HIGH << MF_IMP_SHIFT));
  DnMatchEnv env;
  DnQuery *q;
  memset(&env, 0, sizeof env);
  env.now = now;
  env.week_start = 1;
  CHECK(qm("", &m, &env) == 1);
  CHECK(qm("budget", &m, &env) == 1);
  CHECK(qm("meet", &m, &env) == 1);              /* the start of a word */
  CHECK(qm("eting", &m, &env) == 0);             /* not the middle */
  CHECK(qm("BUDGET meeting", &m, &env) == 1);
  CHECK(qm("gvozdar", &m, &env) == 1);           /* accents ignored */
  CHECK(qm("from:ada", &m, &env) == 1);
  CHECK(qm("from:bob", &m, &env) == 0);
  CHECK(qm("to:bob", &m, &env) == 1);
  CHECK(qm("cc:carol", &m, &env) == 1);
  CHECK(qm("from:ADA@example.org", &m, &env) == 1);
  CHECK(qm("from:da@example.org", &m, &env) == 0);   /* a whole address: exactly */
  CHECK(qm("to:bob@example.com", &m, &env) == 1);
  CHECK(qm("to:carol@example.net", &m, &env) == 1);
  CHECK(qm("subject:budget", &m, &env) == 1);
  CHECK(qm("subject:draft", &m, &env) == 0);
  CHECK(qm("body:draft", &m, &env) == 1);         /* the preview stands for the body */
  CHECK(qm("\"about the budget\"", &m, &env) == 1);
  CHECK(qm("\"the about budget\"", &m, &env) == 0);
  CHECK(qm("has:attachment", &m, &env) == 1);
  CHECK(qm("-has:attachment", &m, &env) == 0);
  CHECK(qm("budget -draft", &m, &env) == 0);
  CHECK(qm("budget -invoice", &m, &env) == 1);
  CHECK(qm("is:unread", &m, &env) == 1);
  CHECK(qm("is:read", &m, &env) == 0);
  CHECK(qm("is:important", &m, &env) == 1);
  CHECK(qm("importance:low", &m, &env) == 0);
  CHECK(qm("is:flagged", &m, &env) == 0);
  CHECK(qm("after:2026-10-01", &m, &env) == 1);
  CHECK(qm("after:2026-10-15", &m, &env) == 0);   /* the day itself is not after it */
  CHECK(qm("before:10/16/2026", &m, &env) == 1);
  CHECK(qm("on:15.10.2026", &m, &env) == 1);
  CHECK(qm("on:10/15", &m, &env) == 1);            /* this year's */
  CHECK(qm("received:10/1/2026..10/22/2026", &m, &env) == 1);
  CHECK(qm("received:10/16/2026..10/22/2026", &m, &env) == 0);
  CHECK(qm("received:>=2026-10-15", &m, &env) == 1);
  CHECK(qm("received:>2026-10-15", &m, &env) == 0);
  CHECK(qm("received:<2026-10-16", &m, &env) == 1);
  CHECK(qm("received:\"last month\"", &m, &env) == 1);
  CHECK(qm("received:\"this month\"", &m, &env) == 0);
  CHECK(qm("received:\"this year\"", &m, &env) == 1);
  CHECK(qm("received:today", &m, &env) == 0);
  CHECK(qm("received:2/29", &m, &env) == 0);       /* 2026 hasn't got one */
  CHECK(qm("re: 10:30", &m, &env) == 0);           /* unknown keywords are text */
  CHECK(qm("from: ada", &m, &env) == 1);           /* a space after the colon */
  CHECK(qm("- @", &m, &env) == 1);                 /* nothing to ask for */
  CHECK(qm("is:nonsense", &m, &env) == 0);         /* "is nonsense" as words */
  /* the body, when given */
  CHECK(dn_query_parse("body:secret attachment:invoice", &q) == DN_OK);
  CHECK(dn_query_wants_body(q) && dn_query_terms(q) == 2);
  env.body = "This is the secret plan.";
  env.attnames = "invoice-2026.pdf\nphoto.jpg";
  CHECK(dn_query_match(q, &m, &env) == 1);
  env.attnames = "photo.jpg";
  CHECK(dn_query_match(q, &m, &env) == 0);
  dn_query_free(q);
  /* very long queries are cut, not refused */
  {
    DnBuf b;
    int i;
    dn_buf_init(&b);
    for (i = 0; i < 500; i++) dn_buf_adds(&b, "word ");
    CHECK(dn_query_parse(b.p, &q) == DN_OK && dn_query_terms(q) == 64);
    dn_query_free(q);
    dn_buf_free(&b);
  }
}

TEST(search_categories)
{
  DnStore st;
  DnMatchEnv env;
  DnMsg m = fm(1, "", "a@example.org", "", "x", "", 1000000, 0);
  memset(&st, 0, sizeof st);
  memset(&env, 0, sizeof env);
  st.cat[3].name = (char *)"Project Ren\303\251";
  env.store = &st;
  m.cats = 1u << 3;
  CHECK(qm("category:rene", &m, &env) == 1);
  CHECK(qm("category:project", &m, &env) == 1);
  CHECK(qm("category:other", &m, &env) == 0);
}

TEST(conversations)
{
  DnMsg m[7];
  DnMsg *v[7];
  DnThreads t;
  int i;
  m[0] = fm(1, "Ada", "a@x", "", "Plans", "", 1000, MF_READ);
  m[1] = fm(2, "Bob", "b@x", "", "RE: Plans", "", 2000, 0);
  m[2] = fm(3, "Cat", "c@x", "", "Other", "", 1500, MF_READ);
  m[3] = fm(4, "Ada", "a@x", "", "RE: Plans", "", 3000, MF_READ | MF_FLAGGED);
  m[4] = fm(5, "Dan", "d@x", "", "Re: Other", "", 4000, MF_READ);        /* no references: by subject */
  m[5] = fm(6, "Eve", "e@x", "", "Plans", "", 500, MF_READ);             /* same subject, not a reply: its own */
  m[6] = fm(7, "Fay", "f@x", "", "AW: Plans", "", 5000, 0);              /* refers to m[1] only */
  m[0].msgid = dn_id_hash("p1@x");
  m[1].msgid = dn_id_hash("p2@x"); m[1].parent = dn_id_hash("p1@x"); m[1].root = m[1].parent;
  m[2].msgid = dn_id_hash("o1@x");
  m[3].msgid = dn_id_hash("p3@x"); m[3].parent = dn_id_hash("p2@x"); m[3].root = dn_id_hash("p1@x");
  m[4].msgid = dn_id_hash("o2@x");
  m[5].msgid = dn_id_hash("e1@x");
  m[6].msgid = dn_id_hash("p4@x"); m[6].parent = dn_id_hash("p2@x"); m[6].root = dn_id_hash("p2@x");
  for (i = 0; i < 7; i++) v[i] = &m[i];
  CHECK(dn_thread(v, 7, 1, &t) == DN_OK);
  CHECK_INT(t.nconv, 3);
  CHECK(t.conv[0] == t.conv[1] && t.conv[1] == t.conv[3] && t.conv[3] == t.conv[6]);
  CHECK(t.conv[2] == t.conv[4] && t.conv[2] != t.conv[0]);
  CHECK(t.conv[5] != t.conv[0] && t.conv[5] != t.conv[2]);
  if (t.nconv == 3) {
    DnConv *c = &t.c[0];       /* newest first: the Plans conversation (5000) */
    CHECK(c->n == 4 && c->latest == 5000 && c->unread == 2 && c->flagged == 1);
    CHECK(t.order[c->first] == 0 && t.order[c->first + 3] == 6);
    CHECK(t.conv[0] == 0 && t.conv[2] == 1 && t.conv[5] == 2);
  }
  CHECK(t.depth[0] == 0 && t.depth[1] == 1 && t.depth[3] == 2 && t.depth[6] == 2);
  dn_threads_free(&t);
  CHECK(dn_thread(v, 7, 0, &t) == DN_OK && t.nconv == 4);   /* without the subject rule */
  dn_threads_free(&t);
  CHECK(dn_thread(v, 0, 1, &t) == DN_OK && t.nconv == 0);
}

TEST(sorting_and_groups)
{
  DnTime now = dn_time_make(2026, 11, 18, 15, 0, 0, 0);   /* a Wednesday */
  DnMsg m[6];
  DnMsg *v[6];
  DnGroup g, h;
  int i;
  m[0] = fm(1, "bob", "b@x", "", "RE: zebra", "", dn_time_make(2026, 11, 18, 9, 0, 0, 0), 0);
  m[1] = fm(2, "\303\201da", "a@x", "", "apple", "", dn_time_make(2026, 11, 17, 9, 0, 0, 0), MF_READ | MF_PINNED);
  m[2] = fm(3, "Carl", "c@x", "", "Mango", "", dn_time_make(2026, 11, 16, 9, 0, 0, 0), MF_READ | (DN_IMP_HIGH << MF_IMP_SHIFT));
  m[3] = fm(4, "", "dan@x", "", "kiwi", "", dn_time_make(2026, 11, 10, 9, 0, 0, 0), MF_FLAGGED);
  m[4] = fm(5, "Eve", "e@x", "", "fig", "", dn_time_make(2026, 11, 2, 9, 0, 0, 0), MF_READ | (DN_IMP_LOW << MF_IMP_SHIFT));
  m[5] = fm(6, "Fay", "f@x", "", "date", "", dn_time_make(2026, 9, 1, 9, 0, 0, 0), MF_READ | MF_ATTACH);
  for (i = 0; i < 6; i++) v[i] = &m[i];
  dn_sort(v, 6, DN_SORT_DATE, 1, 0);
  CHECK(v[0]->id == 1 && v[5]->id == 6);
  dn_sort(v, 6, DN_SORT_DATE, 1, 1);
  CHECK(v[0]->id == 2 && v[1]->id == 1);
  dn_sort(v, 6, DN_SORT_FROM, 0, 0);
  CHECK(v[0]->id == 2 && v[1]->id == 1 && v[3]->id == 4);   /* \303\201da as ada; dan@x by its address */
  dn_sort(v, 6, DN_SORT_SUBJECT, 0, 0);
  CHECK(v[0]->id == 2 && v[5]->id == 1);                     /* "RE: zebra" sorts as zebra */
  dn_sort(v, 6, DN_SORT_IMPORTANCE, 1, 0);
  CHECK(v[0]->id == 3 && v[5]->id == 5);
  dn_sort(v, 6, DN_SORT_SIZE, 1, 0);
  CHECK(v[0]->id == 6);
  dn_sort(v, 6, DN_SORT_FLAG, 1, 0);
  CHECK(v[0]->id == 4);
  /* Outlook's date groups, weeks from Monday */
  dn_group_of(&m[0], DN_SORT_DATE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Today");
  dn_group_of(&m[1], DN_SORT_DATE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Yesterday");
  dn_group_of(&m[1], DN_SORT_DATE, 1, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Pinned");
  dn_group_of(&m[2], DN_SORT_DATE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Monday");
  dn_group_of(&m[2], DN_SORT_DATE, 0, now, 0, 0, &g); CHECK_STR(dn_group_label(&g), "Monday");
  dn_group_of(&m[3], DN_SORT_DATE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Last Week");
  dn_group_of(&m[4], DN_SORT_DATE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Two Weeks Ago");
  dn_group_of(&m[5], DN_SORT_DATE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Older");
  {
    DnMsg lm = fm(9, "", "", "", "", "", dn_time_make(2026, 10, 20, 9, 0, 0, 0), 0);
    dn_group_of(&lm, DN_SORT_DATE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Last Month");
    lm.received = lm.date = dn_time_make(2026, 11, 19, 9, 0, 0, 0);
    dn_group_of(&lm, DN_SORT_DATE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Later");
    /* the local zone decides the day: 23:30 UTC is tomorrow at UTC+1 */
    lm.received = dn_time_make(2026, 11, 17, 23, 30, 0, 0);
    dn_group_of(&lm, DN_SORT_DATE, 0, now, 60, 1, &g); CHECK_STR(dn_group_label(&g), "Today");
  }
  dn_group_of(&m[2], DN_SORT_IMPORTANCE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Importance: High");
  dn_group_of(&m[3], DN_SORT_FLAG, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Flagged");
  dn_group_of(&m[5], DN_SORT_SIZE, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "Tiny (< 10 KB)");
  dn_group_of(&m[5], DN_SORT_ATTACH, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "With Attachments");
  dn_group_of(&m[3], DN_SORT_FROM, 0, now, 0, 1, &g); CHECK_STR(dn_group_label(&g), "dan@x");
  dn_group_of(&m[0], DN_SORT_SUBJECT, 0, now, 0, 1, &g);
  {
    DnMsg z = fm(10, "", "", "", "Zebra", "", now, 0);
    dn_group_of(&z, DN_SORT_SUBJECT, 0, now, 0, 1, &h);
    CHECK(dn_group_same(&g, &h));                 /* "RE: zebra" and "Zebra" are one group */
  }
}

TEST(rules)
{
  DnStore *s;
  DnAccount *a;
  DnFolder *in, *boss, *del;
  DnRules rs, back;
  DnRule *r1, *r2, *r3;
  DnRuleResult res;
  char *m, *d;
  u32 id;
  CHECK(dn_store_open(fresh_dir("store5"), &s) == DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "Local", "");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  del = dn_folder_of_kind(s, a->id, FK_DELETED);
  boss = dn_folder_add(s, a->id, in->id, "Boss", FK_CUSTOM);
  rs.r = NULL; rs.n = 0;
  r1 = dn_rule_add(&rs, "Boss");
  dn_rule_cond(r1, DN_RC_FROM, "Sender 7", 0);
  dn_rule_act(r1, DN_RA_MOVE, boss->id, NULL, 0);
  dn_rule_act(r1, DN_RA_CATEGORIZE, 0, "Red category", 0);
  dn_rule_act(r1, DN_RA_FLAG, 0, NULL, 0);
  r2 = dn_rule_add(&rs, "Spam");
  dn_rule_cond(r2, DN_RC_SUBJECT, "number 8", 0);
  dn_rule_cond(r2, DN_RC_BODY, "message 8", 0);
  dn_rule_act(r2, DN_RA_DELETE, 0, NULL, 0);
  r2->stop = 1;
  r3 = dn_rule_add(&rs, "Read all");
  dn_rule_cond(r3, DN_RC_TO, "ada@example.com", 0);
  dn_rule_act(r3, DN_RA_READ, 0, NULL, 0);
  dn_rule_act(r3, DN_RA_IMPORTANCE, 0, NULL, DN_IMP_LOW);
  d = dn_rule_describe(&rs.r[0]);
  CHECK_STR(d, "When from contains \"Sender 7\": move it to a folder, categorize it as \"Red category\", flag it");
  dn_free(d);
  /* through store.txt and back */
  CHECK(dn_rules_save(s, &rs) == DN_OK);
  CHECK(dn_store_save(s) == DN_OK);
  dn_rules_free(&rs);
  dn_store_close(s);
  CHECK(dn_store_open(store_dir, &s) == DN_OK);
  if (!s) return;
  CHECK(dn_rules_load(s, &back) == DN_OK && back.n == 3);
  CHECK(back.n == 3 && back.r[1].stop && back.r[1].nc == 2 && back.r[2].a[1].imp == DN_IMP_LOW && !strcmp(back.r[0].a[1].text, "Red category"));
  a = s->acc[0];
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  del = dn_folder_of_kind(s, a->id, FK_DELETED);
  boss = dn_folder_find(s, a->id, in->id, "Boss");
  m = mkmsg(7, NULL);
  dn_msg_add(s, in, m, strlen(m), 0, 7, &id);
  dn_free(m);
  CHECK(dn_rules_apply(s, &back, in, id, NULL, &res) == DN_OK);
  CHECK(res.matched == 2 && res.folder == boss->id && !res.deleted);
  {
    DnMsg *x = dn_msg_get(boss, res.id);
    CHECK(x && (x->flags & MF_FLAGGED) && (x->flags & MF_READ) && (x->cats & (1u << 4)) && DN_MSG_IMP(x) == DN_IMP_LOW);
    CHECK(in->nmsg == 0);
  }
  m = mkmsg(8, NULL);
  dn_msg_add(s, in, m, strlen(m), 0, 8, &id);
  dn_free(m);
  CHECK(dn_rules_apply(s, &back, in, id, "Body of message 8.", &res) == DN_OK);
  CHECK(res.deleted && res.folder == del->id && res.matched == 1);
  CHECK(!(dn_msg_get(del, res.id)->flags & MF_READ));          /* stopped before "Read all" */
  m = mkmsg(8, NULL);
  dn_msg_add(s, in, m, strlen(m), 0, 8, &id);
  dn_free(m);
  CHECK(dn_rules_apply(s, &back, in, id, "something else", &res) == DN_OK && res.matched == 1 && res.folder == in->id);
  /* a rule for another account, a disabled rule, an unknown condition */
  back.r[2].account = a->id + 1;
  CHECK(!dn_rule_matches(&back.r[2], dn_msg_get(in, res.id), NULL, a->id));
  {
    DnSection *sec = dn_section_add(s, "rule", 99);
    DnRules again;
    dn_kv_set(&sec->kv, "name", "From the future");
    dn_kv_set(&sec->kv, "if.1", "sentiment:happy");
    dn_kv_set(&sec->kv, "then.1", "read");
    CHECK(dn_rules_load(s, &again) == DN_OK && again.n == 4 && !again.r[3].enabled);
    dn_rules_free(&again);
  }
  dn_rules_free(&back);
  dn_store_close(s);
}

static void find_tests(void)
{
  RUN(search_language);
  RUN(search_categories);
  RUN(conversations);
  RUN(sorting_and_groups);
  RUN(rules);
}
