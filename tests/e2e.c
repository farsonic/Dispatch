/*
 * e2e.c - Dispatch's protocols end to end, on host/net_posix.c against the Python servers of
 * tests/servers/mailserver.py (run by tests/servers/run_e2e.py, which starts them, runs this,
 * then checks what the servers were told). With "qresync" the IMAP server offers QRESYNC and
 * LITERAL+ and is reached with TLS from the start instead of STARTTLS. Everything real: TCP, TLS with a certificate made at
 * test time, STARTTLS, the store on disk.
 *
 *   dispatch_e2e <storedir> <cafile> <password> imap=<port> imaps=<port> smtp=<port> pop3s=<port> [qresync]
 *
 * It sets an account up from a clientConfig document, syncs the IMAP folders, changes things
 * here (flags, a deletion, a move, a copy into a new folder, a draft) and syncs again, takes in
 * changes made on the server meanwhile (the harness makes them when this prints "PAUSE"), brings
 * a big message down whole, sends a message through the Outbox while IDLE waits for it to come
 * back to the Inbox, and downloads the POP3 drop. Stepped with 0-ms timeouts where two sessions
 * run at once, as the MUI loop would; blocking elsewhere.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200112L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../core/dn.h"
#include "../core/store.h"
#include "../core/imap.h"
#include "../core/smtp.h"
#include "../core/pop3.h"
#include "../core/autoconf.h"
#include "../core/compose.h"
#include "../host/net_posix.h"

static int run, failed;
#define CHECK(c) do { run++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fflush(stdout); } } while (0)

static DnTime now_clock(void) { return (DnTime)time(NULL); }

static int port_of(int argc, char **argv, const char *name)
{
  int i;
  size_t n = strlen(name);
  for (i = 1; i < argc; i++) if (!strncmp(argv[i], name, n) && argv[i][n] == '=') return atoi(argv[i] + n + 1);
  return 0;
}

static int imap_run(DnImap *im)
{
  int r, i;
  for (i = 0; i < 1000000; i++) if ((r = dn_imap_step(im, 10000)) != DN_EAGAIN) break;
  if (r) printf("imap: %s\n", dn_imap_error(im));
  return r;
}

static void pause_for_harness(const char *what)
{
  char line[64];
  printf("PAUSE %s\n", what);
  fflush(stdout);
  if (!fgets(line, sizeof line, stdin)) exit(3);
}

static DnMsg *by_subject(DnStore *s, DnFolder *f, const char *subj)
{
  int i;
  if (dn_folder_load(s, f)) return NULL;
  for (i = 0; i < f->nmsg; i++) if (!strcmp(f->msg[i].subject, subj)) return &f->msg[i];
  return NULL;
}

static int count_flag(DnFolder *f, u32 flag)
{
  int i, n = 0;
  for (i = 0; i < f->nmsg; i++) if (f->msg[i].flags & flag) n++;
  return n;
}

int main(int argc, char **argv)
{
  DnStore *s = NULL;
  DnAccount *a, *pa;
  DnNet *net = dn_posix_net();
  DnAuth au;
  DnImap *im = NULL;
  DnImapOpts io;
  DnAutoconf conf;
  DnFolder *in, *arch, *drafts, *sent, *cafe, *rec;
  DnMsg *m;
  char xml[2000], cmd[700];
  int r, qresync = argc > 8 && !strcmp(argv[8], "qresync");
  const char *dir, *ca, *pass;
  if (argc < 8) { printf("usage: dispatch_e2e dir cafile password imap= imaps= smtp= pop3s= [qresync]\n"); return 2; }
  dir = argv[1]; ca = argv[2]; pass = argv[3];
  setvbuf(stdout, NULL, _IOLBF, 0);
  snprintf(cmd, sizeof cmd, "mkdir -p '%s'", dir);
  if (system(cmd)) return 2;
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return 1;
  memset(&au, 0, sizeof au);
  au.pass = pass;

  /* ---- the account, from a clientConfig document */
  snprintf(xml, sizeof xml,
    "<clientConfig version=\"1.1\"><emailProvider id=\"example.com\"><displayName>Test</displayName>"
    "<incomingServer type=\"imap\"><hostname>localhost</hostname><port>%d</port><socketType>%s</socketType><username>%%EMAILADDRESS%%</username></incomingServer>"
    "<incomingServer type=\"pop3\"><hostname>localhost</hostname><port>%d</port><socketType>SSL</socketType><username>%%EMAILADDRESS%%</username></incomingServer>"
    "<outgoingServer type=\"smtp\"><hostname>localhost</hostname><port>%d</port><socketType>STARTTLS</socketType><username>%%EMAILADDRESS%%</username></outgoingServer>"
    "</emailProvider></clientConfig>",
    qresync ? port_of(argc, argv, "imaps") : port_of(argc, argv, "imap"), qresync ? "SSL" : "STARTTLS",
    port_of(argc, argv, "pop3s"), port_of(argc, argv, "smtp"));
  CHECK(dn_autoconf_xml(xml, strlen(xml), "ada@example.com", &conf) == DN_OK);
  CHECK(dn_account_setup(s, "Work", "ada@example.com", "Ada Lovelace", &conf, 0, &a) == DN_OK);
  if (!a) return 1;
  dn_kv_set(&a->kv, "imap.whole", "2000");
  memset(&io, 0, sizeof io);
  io.ca_file = ca;
  io.now = now_clock;
  CHECK(dn_imap_new(s, a->id, net, &au, &io, &im) == DN_OK);
  if (!im) return 1;

  /* ---- the first sync */
  dn_imap_queue(im, DN_IMAP_SYNC, 0, 0);
  CHECK(imap_run(im) == DN_OK);
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  arch = dn_folder_of_kind(s, a->id, FK_ARCHIVE);
  drafts = dn_folder_of_kind(s, a->id, FK_DRAFTS);
  sent = dn_folder_of_kind(s, a->id, FK_SENT);
  dn_folder_load(s, in);
  printf("inbox %d messages, %d with headers only\n", in->nmsg, count_flag(in, MF_PARTIAL));
  CHECK(in->nmsg == 30);
  CHECK(count_flag(in, MF_PARTIAL) == 3);
  CHECK(count_flag(in, MF_READ) == 10);
  CHECK(count_flag(in, MF_ATTACH) >= 3);
  CHECK(!strcmp(dn_kv_get(&arch->kv, "server.name"), "Archive"));
  CHECK(!strcmp(dn_kv_get(&sent->kv, "server.name"), "Sent"));
  {
    DnFolder *proj = dn_folder_find(s, a->id, 0, "Projects");
    cafe = proj ? dn_folder_find(s, a->id, proj->id, "Caf\303\251") : NULL;
    CHECK(proj && (proj->fflags & DN_FF_NOSELECT) && cafe);
    if (cafe) { dn_folder_load(s, cafe); CHECK(cafe->nmsg == 2); }
  }
  if (!cafe) return 1;

  /* ---- changes made here */
  m = by_subject(s, in, "Message 1");
  CHECK(m && !(m->flags & MF_READ));
  if (m) CHECK(dn_imap_set_flags(s, in, m->id, MF_READ | MF_FLAGGED, 0) == DN_OK);
  m = by_subject(s, in, "Message 2");
  if (m) CHECK(dn_imap_delete(s, in, m->id) == DN_OK);
  m = by_subject(s, in, "Message 3");
  if (m) CHECK(dn_imap_move(s, in, m->id, arch, NULL) == DN_OK);
  rec = dn_folder_add(s, a->id, 0, "Receipts \342\202\254", FK_CUSTOM);
  m = by_subject(s, in, "Message 4");
  if (m && rec) CHECK(dn_imap_copy(s, in, m->id, rec, NULL) == DN_OK);
  {
    u32 did;
    const char *d = "From: ada@example.com\r\nSubject: My draft\r\n\r\nnot done yet\r\n";
    CHECK(dn_msg_add(s, drafts, d, strlen(d), MF_DRAFT | MF_READ, (DnTime)time(NULL), &did) == DN_OK);
    CHECK(dn_imap_append_later(s, drafts, did) == DN_OK);
  }
  dn_store_save(s);
  pause_for_harness("changes");         /* the harness flags Message 5 and expunges Message 6 on the server */
  dn_imap_queue(im, DN_IMAP_SYNC, 0, 0);
  CHECK(imap_run(im) == DN_OK);
  CHECK(dn_imap_task_errors(im) == 0);
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  dn_folder_load(s, in);
  CHECK(in->nmsg == 27);
  CHECK(by_subject(s, in, "Message 2") == NULL && by_subject(s, in, "Message 3") == NULL && by_subject(s, in, "Message 6") == NULL);
  m = by_subject(s, in, "Message 5");
  CHECK(m && (m->flags & MF_FLAGGED));
  m = by_subject(s, in, "Message 1");
  CHECK(m && (m->flags & MF_READ) && (m->flags & MF_FLAGGED));
  arch = dn_folder_of_kind(s, a->id, FK_ARCHIVE);
  m = by_subject(s, arch, "Message 3");
  CHECK(m && m->uid);
  rec = dn_folder_find(s, a->id, 0, "Receipts \342\202\254");
  CHECK(rec && dn_kv_get(&rec->kv, "server.name") && !strcmp(dn_kv_get(&rec->kv, "server.name"), "Receipts &IKw-"));
  if (rec) { m = by_subject(s, rec, "Message 4"); CHECK(m && m->uid); }
  drafts = dn_folder_of_kind(s, a->id, FK_DRAFTS);
  m = by_subject(s, drafts, "My draft");
  CHECK(m && m->uid);

  /* ---- a big message brought down whole; a part of one */
  m = by_subject(s, in, "Big 28");
  CHECK(m && (m->flags & MF_PARTIAL));
  if (m) {
    DnBuf part, st;
    DnIPart parts[8];
    int np = 0;
    u32 id = m->id;
    dn_buf_init(&part);
    dn_buf_init(&st);
    dn_imap_queue_structure(im, in->id, id, &st);
    dn_imap_queue_part(im, in->id, id, "2", 0, 16, &part);
    dn_imap_queue(im, DN_IMAP_FETCH, in->id, id);
    CHECK(imap_run(im) == DN_OK);
    CHECK(dn_imap_structure(st.p ? st.p : "", st.n, parts, 8, &np) == DN_OK && np == 2 && parts[1].attachment);
    CHECK(part.n == 16);
    m = dn_msg_get(in, dn_imap_last_id(im));
    CHECK(m && !(m->flags & MF_PARTIAL) && m->len > 2000);
    dn_buf_free(&part);
    dn_buf_free(&st);
  }

  /* ---- sending while IDLE waits for the message to come back */
  {
    DnCompose c;
    DnSmtp *sm = NULL;
    DnSmtpOpts so;
    int sr = DN_EAGAIN, ir = DN_EAGAIN, got = 0, i;
    time_t until = time(NULL) + 20;
    dn_compose_init(&c);
    dn_compose_set(&c.from.name, "Ada Lovelace");
    dn_compose_set(&c.from.addr, "ada@example.com");
    dn_addrlist_add(&c.to, "Bob", "bob@example.org");
    dn_addrlist_add(&c.cc, "", "ada@example.com");
    dn_addrlist_add(&c.bcc, "", "carol@example.net");
    dn_addrlist_add(&c.bcc, "", "nobody@example.org");
    dn_compose_set(&c.subject, "Caf\303\251 at noon");
    dn_compose_set(&c.text, "Shall we meet?\n.\nAda");
    c.date = (DnTime)time(NULL);
    CHECK(dn_outbox_add(s, a->id, &c, NULL) == DN_OK);
    dn_compose_free(&c);
    dn_imap_queue(im, DN_IMAP_IDLE, in->id, 0);
    for (i = 0; i < 200 && !dn_imap_idling(im); i++) { ir = dn_imap_step(im, 0); usleep(5000); }
    CHECK(dn_imap_idling(im));
    memset(&so, 0, sizeof so);
    so.ca_file = ca;
    so.dsn = 1;
    CHECK(dn_smtp_new(s, a->id, net, &au, &so, &sm) == DN_OK);
    if (!sm) return 1;
    CHECK(dn_smtp_queue_outbox(sm) == 1);
    dn_imap_new_mail(im);
    while (time(NULL) < until && (sr == DN_EAGAIN || !got)) {
      if (sr == DN_EAGAIN) sr = dn_smtp_step(sm, 0);
      ir = dn_imap_step(im, 0);
      if (ir != DN_EAGAIN && ir != DN_OK) break;
      got += dn_imap_new_mail(im);
      usleep(2000);
    }
    CHECK(sr == DN_OK);
    if (sr) printf("smtp: %s\n", dn_smtp_error(sm));
    CHECK(got == 1);
    {
      const char *txt = NULL;
      CHECK(dn_smtp_result(sm, 0, &txt) == 1 && strstr(txt, "nobody@example.org"));
    }
    dn_smtp_free(sm);
    sent = dn_folder_of_kind(s, a->id, FK_SENT);
    m = by_subject(s, sent, "Caf\303\251 at noon");
    CHECK(m && (m->flags & MF_READ) && strstr(dn_kv_get(&sent->kv, "imap.pending") ? dn_kv_get(&sent->kv, "imap.pending") : "", "A "));
    in = dn_folder_of_kind(s, a->id, FK_INBOX);
    CHECK(by_subject(s, in, "Caf\303\251 at noon") != NULL);
    /* the copy in Sent goes up at the next sync; then the session ends */
    dn_imap_queue(im, DN_IMAP_SYNC_FOLDER, sent->id, 0);
    dn_imap_queue(im, DN_IMAP_LOGOUT, 0, 0);
    CHECK(imap_run(im) == DN_OK);
    m = by_subject(s, sent, "Caf\303\251 at noon");
    CHECK(m && m->uid);
  }
  dn_imap_free(im);

  /* ---- POP3: the drop downloaded and deleted there */
  {
    DnPop3 *p = NULL;
    DnPop3Opts po;
    CHECK(dn_account_setup(s, "Home", "ada@example.com", NULL, &conf, 1, &pa) == DN_OK && pa->kind == DN_ACC_POP3);
    dn_kv_set(&pa->kv, "pop3.leave", "0");
    memset(&po, 0, sizeof po);
    po.ca_file = ca;
    po.now = now_clock;
    CHECK(dn_pop3_new(s, pa->id, net, &au, &po, &p) == DN_OK);
    if (p) {
      for (r = DN_EAGAIN; r == DN_EAGAIN;) r = dn_pop3_step(p, 10000);
      CHECK(r == DN_OK);
      if (r) printf("pop3: %s\n", dn_pop3_error(p));
      printf("pop3: %d came, %d deleted there\n", dn_pop3_new_mail(p), dn_pop3_deleted(p));
      CHECK(dn_pop3_new_mail(p) == 6 && dn_pop3_deleted(p) == 6);
      dn_pop3_free(p);
    }
    in = dn_folder_of_kind(s, pa->id, FK_INBOX);
    dn_folder_load(s, in);
    CHECK(in->nmsg == 6 && by_subject(s, in, "Caf\303\251 at noon"));
  }
  dn_store_close(s);
  printf("e2e: %d checks, %d failed\n", run, failed);
  return failed ? 1 : 0;
}
