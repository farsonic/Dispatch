/* test_mail2.c - round 3's mail tools: Junk E-mail Options' lists sorting mail as it comes
 * (core/junk.c), Automatic Replies (core/autoreply.c), Delay Delivery in the Outbox (core/smtp.c),
 * Remove Attachment and Save Mailbox As (core/mailtools.c). Needs t_send_store (test_send.c). */
#include "../core/junk.h"
#include "../core/autoreply.h"
#include "../core/mailtools.h"

static u32 t_add_mail(DnStore *s, DnFolder *f, const char *from, const char *to, const char *subject, const char *extra)
{
  char raw[1200];
  u32 id = 0;
  snprintf(raw, sizeof raw, "From: %s\r\nTo: %s\r\nSubject: %s\r\nDate: Wed, 18 Nov 2026 10:00:00 +0000\r\nMessage-ID: <%s.%u@example.org>\r\n%s"
           "\r\nHello there.\r\n", from, to, subject, subject, (unsigned)f->nmsg, extra ? extra : "");
  dn_msg_add(s, f, raw, strlen(raw), 0, dn_time_make(2026, 11, 18, 10, 0, 0, 0), &id);
  return id;
}

TEST(junk_entries)
{
  char e[300];
  CHECK(dn_junk_entry("  Ada@Example.ORG ", e, sizeof e) == DN_OK); CHECK_STR(e, "ada@example.org");
  CHECK(dn_junk_entry("<bob@example.org>", e, sizeof e) == DN_OK); CHECK_STR(e, "bob@example.org");
  CHECK(dn_junk_entry("example.net", e, sizeof e) == DN_OK); CHECK_STR(e, "@example.net");
  CHECK(dn_junk_entry("*@Spam.Example.com.", e, sizeof e) == DN_OK); CHECK_STR(e, "@spam.example.com");
  CHECK(dn_junk_entry("", e, sizeof e) == DN_EINVAL);
  CHECK(dn_junk_entry("two words@example.org", e, sizeof e) == DN_EINVAL);
  CHECK(dn_junk_entry("a@b@", e, sizeof e) == DN_EINVAL);
  CHECK(dn_junk_entry("x@..example", e, sizeof e) == DN_EINVAL);
}

TEST(junk_lists_and_sorting)
{
  DnStore *s;
  DnAccount *a;
  DnFolder *in, *junk;
  u32 first, id;
  int moved = -1;
  if (!(s = t_send_store("junkstore", &a, DN_ACC_LOCAL))) { CHECK(0); return; }
  in = dn_folder_of_kind(s, a->id, FK_INBOX); junk = dn_folder_of_kind(s, a->id, FK_JUNK);
  CHECK(dn_junk_add(s, DN_JUNK_BLOCKED, "spam@example.net") == DN_OK);
  CHECK(dn_junk_add(s, DN_JUNK_BLOCKED, "@offers.example.com") == DN_OK);
  CHECK(dn_junk_add(s, DN_JUNK_BLOCKED, "SPAM@example.net") == DN_OK);          /* there already */
  CHECK_INT(dn_junk_count(s, DN_JUNK_BLOCKED), 2);
  CHECK(dn_junk_add(s, DN_JUNK_BLOCKED, "ada@example.com") == DN_EINVAL);       /* the owner's own */
  CHECK(dn_junk_add(s, DN_JUNK_SAFE, "friend@offers.example.com") == DN_OK);
  CHECK(dn_junk_verdict(s, "Spam@Example.NET") == DN_JUNK_BLOCKED);
  CHECK(dn_junk_verdict(s, "deals@offers.example.com") == DN_JUNK_BLOCKED);
  CHECK(dn_junk_verdict(s, "friend@offers.example.com") == DN_JUNK_SAFE);       /* safe wins */
  CHECK(dn_junk_verdict(s, "a@sub.offers.example.com") == DN_JUNK_NONE);       /* not its subdomains */
  CHECK(dn_junk_verdict(s, "bob@example.org") == DN_JUNK_NONE);
  /* an older version's entry: a bare domain, capitals */
  dn_kv_set(&s->kv, "junk.blocked", "spam@example.net\n@offers.example.com\nOld.Example");
  CHECK(dn_junk_verdict(s, "x@old.example") == DN_JUNK_BLOCKED);
  /* moving an entry to the other list */
  CHECK(dn_junk_add(s, DN_JUNK_SAFE, "spam@example.net") == DN_OK);
  CHECK(dn_junk_verdict(s, "spam@example.net") == DN_JUNK_SAFE);
  CHECK(dn_junk_add(s, DN_JUNK_BLOCKED, "spam@example.net") == DN_OK);
  CHECK(dn_junk_verdict(s, "spam@example.net") == DN_JUNK_BLOCKED);
  CHECK(dn_junk_remove(s, DN_JUNK_BLOCKED, "old.example") == DN_OK);
  CHECK(dn_junk_verdict(s, "x@old.example") == DN_JUNK_NONE);
  CHECK(dn_junk_remove(s, DN_JUNK_BLOCKED, "nobody@example.org") == DN_ENOTFOUND);
  /* mail as it comes: only what came after `after`, and the Inbox's existing mail with after = 0 */
  dn_folder_load(s, in);
  first = t_add_mail(s, in, "Spam <spam@example.net>", "ada@example.com", "old1", NULL);
  t_add_mail(s, in, "Bob <bob@example.org>", "ada@example.com", "old2", NULL);
  id = t_add_mail(s, in, "deals@offers.example.com", "ada@example.com", "new1", NULL);
  t_add_mail(s, in, "friend@offers.example.com", "ada@example.com", "new2", NULL);
  t_add_mail(s, in, "Ada <ada@example.com>", "ada@example.com", "new3", NULL);
  CHECK(dn_junk_sort(s, in, id - 1, &moved) == DN_OK);
  CHECK_INT(moved, 1);
  dn_folder_load(s, junk);
  CHECK_INT(junk->total, 1);
  CHECK(dn_msg_get(in, first) != NULL);                                        /* came before: left */
  CHECK(dn_junk_sort(s, in, 0, &moved) == DN_OK);
  CHECK_INT(moved, 1);
  CHECK(dn_msg_get(in, first) == NULL);
  CHECK_INT(junk->total, 2);
  CHECK(dn_junk_sort(s, junk, 0, &moved) == DN_OK && moved == 0);              /* Junk itself isn't sorted */
  dn_store_close(s);
}

TEST(autoreply_rules)
{
  DnStore *s;
  DnAccount *a;
  DnFolder *in, *ob;
  char who[200];
  const char *base = "From: Bob <bob@example.org>\r\nTo: Ada <ada@example.com>\r\nSubject: Lunch?\r\nMessage-ID: <l1@example.org>\r\n";
  char raw[800];
  int queued = -1;
  DnTime now = dn_time_make(2026, 11, 18, 12, 0, 0, 0);
  if (!(s = t_send_store("autoreplystore", &a, DN_ACC_LOCAL))) { CHECK(0); return; }
  snprintf(raw, sizeof raw, "%s\r\nHi\r\n", base);
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 1); CHECK_STR(who, "bob@example.org");
  snprintf(raw, sizeof raw, "%sReply-To: Bob Home <bob@example.net>\r\n\r\nHi\r\n", base);
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 1); CHECK_STR(who, "bob@example.net");
  snprintf(raw, sizeof raw, "%sAuto-Submitted: auto-replied\r\n\r\nHi\r\n", base);
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  snprintf(raw, sizeof raw, "%sAuto-Submitted: no\r\n\r\nHi\r\n", base);
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 1);
  snprintf(raw, sizeof raw, "%sPrecedence: bulk\r\n\r\nHi\r\n", base);
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  snprintf(raw, sizeof raw, "%sList-Id: <news.example.org>\r\n\r\nHi\r\n", base);
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  snprintf(raw, sizeof raw, "%sReturn-Path: <>\r\n\r\nHi\r\n", base);
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  snprintf(raw, sizeof raw, "%sX-Auto-Response-Suppress: OOF, DR\r\n\r\nHi\r\n", base);
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  snprintf(raw, sizeof raw, "From: MAILER-DAEMON@example.org\r\nTo: ada@example.com\r\nSubject: x\r\n\r\nHi\r\n");
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  snprintf(raw, sizeof raw, "From: news-request@example.org\r\nTo: ada@example.com\r\nSubject: x\r\n\r\nHi\r\n");
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  snprintf(raw, sizeof raw, "From: bob@example.org\r\nTo: everyone@example.org\r\nSubject: x\r\n\r\nHi\r\n");   /* not to me */
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  snprintf(raw, sizeof raw, "From: bob@example.org\r\nTo: x@example.org\r\nCc: ADA@example.com\r\nSubject: x\r\n\r\nHi\r\n");
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 1);
  dn_junk_add(s, DN_JUNK_BLOCKED, "bob@example.org");
  CHECK(dn_autoreply_wants(s, raw, strlen(raw), who, sizeof who) == 0);
  dn_junk_remove(s, DN_JUNK_BLOCKED, "bob@example.org");
  /* on, between times; each sender once */
  CHECK(dn_autoreply_active(s, now) == 0);
  CHECK(dn_autoreply_set(s, 1, "I'm away until Monday.", now - 3600, now + 86400) == DN_OK);
  CHECK(dn_autoreply_active(s, now) == 1);
  CHECK(dn_autoreply_active(s, now - 7200) == 0);
  CHECK(dn_autoreply_active(s, now + 90000) == 0);
  in = dn_folder_of_kind(s, a->id, FK_INBOX); ob = dn_folder_of_kind(s, a->id, FK_OUTBOX);
  dn_folder_load(s, in);
  t_add_mail(s, in, "Bob <bob@example.org>", "ada@example.com", "one", NULL);
  t_add_mail(s, in, "Bob <bob@example.org>", "ada@example.com", "two", NULL);
  t_add_mail(s, in, "Carol <carol@example.net>", "ada@example.com", "three", "Precedence: list\r\n");
  t_add_mail(s, in, "Dave <dave@example.net>", "Ada <ada@example.com>", "four", NULL);
  CHECK(dn_autoreply_run(s, in, 0, now, 60, &queued) == DN_OK);
  CHECK_INT(queued, 2);
  CHECK(dn_autoreply_run(s, in, 0, now, 60, &queued) == DN_OK);
  CHECK_INT(queued, 0);                                                        /* answered already */
  dn_folder_load(s, ob);
  CHECK_INT(ob->nmsg, 2);
  if (ob->nmsg == 2) {
    DnBuf r;
    dn_buf_init(&r);
    dn_msg_read(s, ob, ob->msg[0].id, &r);
    CHECK(strstr(dn_buf_str(&r), "Auto-Submitted: auto-replied") != NULL);
    CHECK(strstr(dn_buf_str(&r), "Subject: Automatic reply: one") != NULL);
    CHECK(strstr(dn_buf_str(&r), "To: bob@example.org") != NULL);
    CHECK(strstr(dn_buf_str(&r), "In-Reply-To:") != NULL);
    CHECK(strstr(dn_buf_str(&r), "away until Monday") != NULL);
    CHECK(strstr(dn_buf_str(&r), "Hello there") == NULL);                      /* the original isn't quoted */
    dn_buf_free(&r);
  }
  /* off, then on afresh: answered again */
  dn_autoreply_set(s, 0, NULL, 0, 0);
  CHECK(dn_autoreply_run(s, in, 0, now, 60, &queued) == DN_OK && queued == 0);
  dn_autoreply_set(s, 1, NULL, 0, 0);
  CHECK(dn_autoreply_run(s, in, 0, now, 60, &queued) == DN_OK && queued == 2);
  dn_store_close(s);
}

static DnTime t_clock_value;
static DnTime t_clock(void) { return t_clock_value; }
TEST(delay_delivery)
{
  DnStore *s;
  DnAccount *a;
  DnCompose c;
  DnSmtp *sm = NULL;
  DnAuth au;
  DnSmtpOpts o;
  DnBuf raw, out;
  u32 id1, id2;
  DnTime t0 = dn_time_make(2026, 11, 18, 12, 0, 0, 0);
  char iso[40];
  if (!(s = t_send_store("delaystore", &a, DN_ACC_POP3))) { CHECK(0); return; }
  dn_kv_set(&a->kv, "smtp.host", "smtp.example.com");
  dn_compose_init(&c);
  dn_compose_set(&c.from.addr, "ada@example.com");
  dn_addrlist_add(&c.to, "", "bob@example.org");
  dn_compose_set(&c.subject, "Later");
  dn_compose_set(&c.text, "Not yet");
  c.date = t0;
  dn_date_iso(t0 + 3600, iso);
  dn_kv_set(&c.extra, "X-Dispatch-Send-After", iso);
  CHECK(dn_outbox_add(s, a->id, &c, &id1) == DN_OK);
  dn_kv_set(&c.extra, "X-Dispatch-Send-After", NULL);
  dn_compose_set(&c.subject, "Now");
  CHECK(dn_outbox_add(s, a->id, &c, &id2) == DN_OK);
  dn_compose_free(&c);
  dn_buf_init(&raw); dn_buf_init(&out);
  dn_msg_read(s, dn_folder_of_kind(s, a->id, FK_OUTBOX), id1, &raw);
  CHECK(dn_outbox_send_after(raw.p, raw.n) == t0 + 3600);
  CHECK(dn_smtp_strip_bcc(raw.p, raw.n, &out) == DN_OK);
  CHECK(strstr(dn_buf_str(&out), "X-Dispatch-Send-After") == NULL);           /* not sent to the recipients */
  CHECK(dn_outbox_send_after("Subject: x\r\n\r\nX-Dispatch-Send-After: 2026-11-18T12:00:00Z\r\n", 58) == 0);   /* in the body: no */
  CHECK_INT(dn_outbox_released(s, 0, t0, t0 + 1800), 0);
  CHECK_INT(dn_outbox_released(s, 0, t0, t0 + 3600), 1);
  CHECK_INT(dn_outbox_released(s, a->id, t0 + 3600, t0 + 7200), 0);
  memset(&au, 0, sizeof au); au.user = "ada"; au.pass = "x";
  memset(&o, 0, sizeof o);
  o.now = t_clock;
  t_clock_value = t0;
  CHECK(dn_smtp_new(s, a->id, NULL, &au, &o, &sm) == DN_OK);
  if (sm) { CHECK_INT(dn_smtp_queue_outbox(sm), 1); dn_smtp_free(sm); sm = NULL; }
  t_clock_value = t0 + 3601;
  CHECK(dn_smtp_new(s, a->id, NULL, &au, &o, &sm) == DN_OK);
  if (sm) { CHECK_INT(dn_smtp_queue_outbox(sm), 2); dn_smtp_free(sm); sm = NULL; }
  CHECK(dn_smtp_new(s, a->id, NULL, &au, NULL, &sm) == DN_OK);                 /* no clock: nothing held */
  if (sm) { CHECK_INT(dn_smtp_queue_outbox(sm), 2); dn_smtp_free(sm); }
  dn_buf_free(&raw); dn_buf_free(&out);
  dn_store_close(s);
}

TEST(remove_attachment)
{
  const char *msg =
    "From: bob@example.org\r\nTo: ada@example.com\r\nSubject: Files\r\nMIME-Version: 1.0\r\n"
    "Content-Type: multipart/mixed; boundary=\"b1\"\r\n\r\n"
    "--b1\r\nContent-Type: text/plain\r\n\r\nSee the files.\r\n"
    "--b1\r\nContent-Type: application/pdf; name=\"report.pdf\"\r\nContent-Disposition: attachment; filename=\"report.pdf\"\r\n"
    "Content-Transfer-Encoding: base64\r\n\r\nJVBERi0xLjQKJcfsj6IK\r\n"
    "--b1\r\nContent-Type: text/csv; name=\"data.csv\"\r\nContent-Disposition: attachment; filename=\"data.csv\"\r\n\r\na,b\r\n1,2\r\n"
    "--b1--\r\n";
  DnMime m, m2;
  int idx[8], n, n2, i, found = 0;
  DnBuf out, t;
  dn_buf_init(&out);
  CHECK(dn_mime_parse(msg, strlen(msg), &m) == DN_OK);
  n = dn_mime_attachments(&m, idx, NULL, 8);
  CHECK_INT(n, 2);
  CHECK(dn_mime_remove_part(msg, strlen(msg), 0, &out) == DN_EINVAL);
  if (n == 2) CHECK(dn_mime_remove_part(msg, strlen(msg), idx[0], &out) == DN_OK);
  CHECK(dn_mime_parse(out.p, out.n, &m2) == DN_OK);
  n2 = dn_mime_attachments(&m2, idx, NULL, 8);
  CHECK_INT(n2, 1);
  for (i = 0; i < n2; i++) { char *fn = dn_part_filename(&m2, idx[i]); if (fn && !strcmp(fn, "data.csv")) found = 1; dn_free(fn); }
  CHECK(found);
  CHECK(strstr(dn_buf_str(&out), "JVBERi0") == NULL);
  CHECK(strstr(dn_buf_str(&out), "report.pdf") == NULL);
  CHECK(strstr(dn_buf_str(&out), "--b1\r\nContent-Type: text/csv") != NULL);
  CHECK(strstr(dn_buf_str(&out), "Subject: Files") != NULL);
  dn_buf_init(&t);
  if (m2.text >= 0) dn_part_text(&m2, m2.text, &t);
  CHECK(strstr(dn_buf_str(&t), "See the files.") != NULL);
  dn_buf_free(&t);
  dn_mime_free(&m); dn_mime_free(&m2);
  dn_buf_free(&out);
}

TEST(save_mailbox_as)
{
  DnStore *s;
  DnAccount *a;
  DnFolder *in, *sub;
  char nm[128], dir[600];
  char *p;
  int folders = 0, msgs = 0;
  size_t len;
  p = dn_path_join("RAM:", "x.mbox"); CHECK_STR(p, "RAM:x.mbox"); dn_free(p);
  p = dn_path_join("Work:Mail", "x.mbox"); CHECK_STR(p, "Work:Mail/x.mbox"); dn_free(p);
  p = dn_path_join("Work:Mail/", "x.mbox"); CHECK_STR(p, "Work:Mail/x.mbox"); dn_free(p);
  if (!(s = t_send_store("saveasstore", &a, DN_ACC_LOCAL))) { CHECK(0); return; }
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  sub = dn_folder_add(s, a->id, in->id, "Bills: 2026/Q4", FK_CUSTOM);
  dn_folder_file_name(s, sub, nm, sizeof nm);
  CHECK(strstr(nm, " - Bills_ 2026_Q4.mbox") != NULL && !strchr(nm, ':') && !strchr(nm, '/'));
  dn_folder_load(s, in); dn_folder_load(s, sub);
  t_add_mail(s, in, "bob@example.org", "ada@example.com", "a", NULL);
  t_add_mail(s, in, "bob@example.org", "ada@example.com", "b", NULL);
  t_add_mail(s, sub, "carol@example.net", "ada@example.com", "c", NULL);
  snprintf(dir, sizeof dir, "%s", t_path("saveas_out"));
  t_mkdir(dir);
  CHECK(dn_mbox_export_all(s, dir, &folders, &msgs) == DN_OK);
  CHECK_INT(msgs, 3);
  CHECK(folders >= 8);
  dn_folder_file_name(s, sub, nm, sizeof nm);
  p = dn_path_join(dir, nm);
  {
    char *d = t_slurp(p, &len);
    CHECK(d && strstr(d, "Subject: c") && !strncmp(d, "From ", 5));
    dn_free(d);
    remove(p);
  }
  dn_free(p);
  {
    int i;
    for (i = 0; i < s->nfold; i++) { dn_folder_file_name(s, s->fold[i], nm, sizeof nm); p = dn_path_join(dir, nm); if (p) remove(p); dn_free(p); }
  }
  dn_store_close(s);
}

static void mail2_tests(void)
{
  RUN(junk_entries);
  RUN(junk_lists_and_sorting);
  RUN(autoreply_rules);
  RUN(delay_delivery);
  RUN(remove_attachment);
  RUN(save_mailbox_as);
}
