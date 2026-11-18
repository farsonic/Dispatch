/* test_sieve.c - (round 4) Automatic Replies on the server: the vacation script (RFC 5228, 5230,
 * 5260) and ManageSieve (RFC 5804) against scripted servers: put up and made active, an active
 * script of the user's own left alone, turned off, no STARTTLS (refused), a wrong password.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "../core/sieve.h"

static int sieve_run(DnStore *s, u32 acc, const char *script_lines, const char *sieve_script, char *err, size_t cap)
{
  DnNet *net = NULL;
  DnSieve *v = NULL;
  DnAuth au;
  char why[300];
  int r, i;
  memset(&au, 0, sizeof au);
  au.pass = "secret";
  if (dn_memnet_new(script_lines, &net)) return DN_ENOMEM;
  if ((r = dn_sieve_new(s, acc, net, &au, NULL, sieve_script, &v))) { dn_memnet_free(net); return r; }
  for (i = 0; i < 10000 && (r = dn_sieve_step(v, 0)) == DN_EAGAIN; i++) ;
  dn_strlcpy(err, dn_sieve_error(v), cap);
  if (!r && dn_memnet_done(net, why, sizeof why)) { printf("   %s\n", why); r = DN_EPROTO; }
  dn_sieve_free(v);
  dn_memnet_free(net);
  return r;
}

static const char sv_greet[] =
  "S: \"IMPLEMENTATION\" \"Test\"\nS: \"SASL\" \"\"\nS: \"STARTTLS\"\nS: \"SIEVE\" \"fileinto vacation\"\nS: OK \"ready\"\n"
  "C: STARTTLS\nS: OK \"go\"\nT:\n"
  "S: \"IMPLEMENTATION\" \"Test\"\nS: \"SASL\" \"PLAIN LOGIN\"\nS: \"SIEVE\" \"fileinto vacation date relational\"\nS: OK \"ready\"\n"
  "C: AUTHENTICATE \"PLAIN\" \"AGFkYUBleGFtcGxlLmNvbQBzZWNyZXQ=\"\nS: OK \"in\"\n"
  "C: LISTSCRIPTS\n";

TEST(sieve_script)
{
  DnBuf b;
  const char *me[] = { "ada@example.com", "a\"da@example.org" };
  dn_buf_init(&b);
  CHECK_INT(dn_sieve_vacation("Away until Monday.\n.hidden dot\nBye", 0, 0, me, 1, NULL, 3, &b), DN_OK);
  CHECK(strstr(dn_buf_str(&b), "require [\"vacation\"];\r\n"));
  CHECK(strstr(dn_buf_str(&b), "vacation :days 3 :addresses [\"ada@example.com\"] text:\r\nAway until Monday.\r\n..hidden dot\r\nBye\r\n.\r\n;\r\n"));
  CHECK(!strstr(dn_buf_str(&b), "currentdate"));
  CHECK_INT(dn_sieve_vacation("x", 1795000000, 1795600000, me, 2, "Out \"now\"", 1, &b), DN_OK);
  CHECK(strstr(dn_buf_str(&b), "require [\"vacation\", \"date\", \"relational\"];"));
  CHECK(strstr(dn_buf_str(&b), "currentdate :zone \"+0000\" :value \"ge\" \"iso8601\" \"2026-11-18T"));
  CHECK(strstr(dn_buf_str(&b), ":value \"lt\" \"iso8601\" \"2026-11-25T"));
  CHECK(strstr(dn_buf_str(&b), ":subject \"Out \\\"now\\\"\" :addresses [\"ada@example.com\", \"a\\\"da@example.org\"]"));
  CHECK(strstr(dn_buf_str(&b), "  vacation") && strstr(dn_buf_str(&b), "}\r\n"));
  dn_buf_free(&b);
}

TEST(sieve_sessions)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnBuf sc, scr;
  char err[640];
  const char *me[] = { "ada@example.com" };
  const char *p;
  CHECK_INT(dn_store_open(pim_fresh("sieve1"), &s), DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_IMAP, "Work", "ada@example.com");
  dn_kv_set(&a->kv, "imap.host", "imap.example.com");
  dn_buf_init(&sc); dn_buf_init(&scr);
  dn_sieve_vacation("Away.", 0, 0, me, 1, NULL, 1, &scr);
  /* 1. put up and made active: every line of the literal as the client sends it */
  dn_buf_adds(&sc, sv_greet);
  dn_buf_adds(&sc, "S: \"filters\"\nS: OK \"listed\"\n");
  dn_buf_printf(&sc, "C: PUTSCRIPT \"dispatch-vacation\" {%lu+}\n", (unsigned long)scr.n);
  for (p = scr.p; *p;) { const char *e = strstr(p, "\r\n"); dn_buf_adds(&sc, "C: "); dn_buf_add(&sc, p, (size_t)(e - p)); dn_buf_adds(&sc, "\n"); p = e + 2; }
  dn_buf_adds(&sc, "C: \nS: OK \"stored\"\nC: SETACTIVE \"dispatch-vacation\"\nS: OK \"active\"\nC: LOGOUT\nS: OK \"bye\"\n");
  CHECK_INT(sieve_run(s, a->id, sc.p, scr.p, err, sizeof err), DN_OK);
  if (err[0]) printf("   %s\n", err);
  /* 2. the user's own script is active: left alone, said so */
  dn_buf_clear(&sc);
  dn_buf_adds(&sc, sv_greet);
  dn_buf_adds(&sc, "S: \"filters\" ACTIVE\nS: OK \"listed\"\n");
  CHECK_INT(sieve_run(s, a->id, sc.p, scr.p, err, sizeof err), DN_EPROTO);
  CHECK(strstr(err, "\"filters\" is active") != NULL);
  /* 3. off: ours made inactive and deleted */
  dn_buf_clear(&sc);
  dn_buf_adds(&sc, sv_greet);
  dn_buf_adds(&sc, "S: \"dispatch-vacation\" ACTIVE\nS: OK \"listed\"\nC: SETACTIVE \"\"\nS: OK\nC: DELETESCRIPT \"dispatch-vacation\"\nS: OK\nC: LOGOUT\nS: OK\n");
  CHECK_INT(sieve_run(s, a->id, sc.p, NULL, err, sizeof err), DN_OK);
  /* 4. no STARTTLS: no password goes */
  CHECK_INT(sieve_run(s, a->id, "S: \"SASL\" \"PLAIN\"\nS: \"SIEVE\" \"vacation\"\nS: OK\n", scr.p, err, sizeof err), DN_ETLS);
  CHECK(strstr(err, "no STARTTLS") != NULL);
  /* 5. the password refused */
  dn_buf_clear(&sc);
  dn_buf_adds(&sc, sv_greet);
  sc.n -= strlen("C: LISTSCRIPTS\n");
  sc.p[sc.n] = 0;
  dn_buf_adds(&sc, "");
  {
    char *q = strstr(sc.p, "S: OK \"in\"");
    if (q) memcpy(q, "S: NO \"in\"", 10);
  }
  CHECK_INT(sieve_run(s, a->id, sc.p, scr.p, err, sizeof err), DN_EPROTO);
  CHECK(strstr(err, "refused") != NULL);
  dn_buf_free(&sc); dn_buf_free(&scr);
  dn_store_close(s);
}

/* (round 4) rules on an IMAP folder: what they move reaches the server through the journal */
TEST(rules_on_imap)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnFolder *in, *arch;
  DnRules rs;
  DnRule *ru;
  DnRuleResult rr;
  DnMsg t;
  u32 id;
  const char *raw = "From: Bob <bob@example.org>\r\nTo: ada@example.com\r\nSubject: Invoice 7\r\n\r\nPay.\r\n";
  const char *pend;
  CHECK_INT(dn_store_open(pim_fresh("rules_imap"), &s), DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_IMAP, "Work", "ada@example.com");
  dn_kv_set(&a->kv, "imap.host", "imap.example.com");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  arch = dn_folder_add(s, a->id, 0, "Bills", FK_CUSTOM);
  CHECK(in && arch);
  if (!in || !arch) { dn_store_close(s); return; }
  dn_kv_set(&in->kv, "server.name", "INBOX");
  dn_kv_set(&arch->kv, "server.name", "Bills");
  memset(&t, 0, sizeof t);
  t.uid = 42;
  CHECK_INT(dn_msg_add_ex(s, in, raw, strlen(raw), &t, &id), DN_OK);
  memset(&rs, 0, sizeof rs);
  ru = dn_rule_add(&rs, "Bills");
  dn_rule_cond(ru, DN_RC_SUBJECT, "invoice", 0);
  dn_rule_act(ru, DN_RA_MOVE, arch->id, NULL, 0);
  dn_rule_act(ru, DN_RA_READ, 0, NULL, 0);
  CHECK_INT(dn_rules_apply(s, &rs, in, id, NULL, &rr), DN_OK);
  CHECK(rr.folder == arch->id && rr.matched == 1);
  pend = dn_kv_get(&in->kv, "imap.pending");
  CHECK(pend && strstr(pend, "M 42 "));
  dn_rules_free(&rs);
  dn_store_close(s);
}

static void sieve_tests(void)
{
  RUN(rules_on_imap);
  RUN(sieve_script);
  RUN(sieve_sessions);
}
