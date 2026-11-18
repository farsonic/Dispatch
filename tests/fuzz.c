/*
 * fuzz.c - a mutation fuzzer for the parsers that read what strangers send: headers (fields,
 * encoded words, addresses, ids, parameters, dates), MIME (trees, bodies, attachments, names),
 * summaries, HTML and plain-text documents, format=flowed, every character set, mbox reading and
 * the search language; and what servers send: IMAP responses (values, FETCH items, BODYSTRUCTURE,
 * UID sets), HTTP answers, clientConfig documents, and whole IMAP, POP3 and SMTP sessions run
 * against the input as the server's side of the conversation (a work bound on the steps too).
 * Built with ASan/UBSan, so any bad read, overflow or undefined behaviour
 * stops it; a work bound fails it too: no input may take more than 2 seconds of CPU.
 *
 *   dispatch_fuzz [iterations] [seed]      (tools/test.sh runs 1000; FUZZ=<n> for more)
 *   dispatch_fuzz -r file                  run one input (a crash kept from before)
 *
 * Each input is written to $TMP/dispatch_fuzz_last.eml before it is tried, so the one a sanitizer
 * stopped on is there afterwards; one over the time bound is kept as $TMP/dispatch_fuzz_crash.eml.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../core/dn.h"
#include "../core/charset.h"
#include "../core/transfer.h"
#include "../core/datetime.h"
#include "../core/header.h"
#include "../core/flowed.h"
#include "../core/mime.h"
#include "../core/html.h"
#include "../core/summary.h"
#include "../core/mailtools.h"
#include "../core/autoreply.h"
#include "../core/smtp.h"
#include "../core/mbox.h"
#include "../core/search.h"
#include "../core/imap.h"
#include "../core/smtp.h"
#include "../core/pop3.h"
#include "../core/http.h"
#include "../core/autoconf.h"
#include "../core/xml.h"
#include "../core/dav.h"
#include "../core/sieve.h"
#include "../core/tnef.h"
#include "../core/smime.h"

static const char *const seeds[] = {
  "From: =?UTF-8?Q?Ada_Lovel=C3=A1ce?= <ada@example.org>\r\nTo: \"Smith, John\" <john@example.com>, bob@example.net (Bob),\r\n"
  " Team: carol@example.com, <@r.example.com:dave@example.com>;\r\nSubject: =?ISO-8859-1?B?SGFsbG8g?= =?utf-8?q?W=C3=B6rld?=\r\n"
  "Date: Wed, 18 Nov 2026 10:30:00 +0100 (CET)\r\nMessage-ID: <a@example.org>\r\nReferences: <r1@x> <r2@x>\r\n"
  "Content-Type: multipart/mixed; boundary=\"outer\"\r\n\r\npre\r\n--outer\r\nContent-Type: multipart/alternative; boundary=alt\r\n\r\n"
  "--alt\r\nContent-Type: text/plain; charset=iso-8859-1; format=flowed\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n"
  "Gr=FC=DFe soft \r\nline=\r\nend\r\n--alt\r\nContent-Type: text/html; charset=utf-8\r\n\r\n<p>Hi <b>there</b><img src=cid:x@y>"
  "<table><tr><td>a<td>b</table><a href=\"javascript:x\">j</a></p>\r\n--alt--\r\n--outer\r\nContent-Type: application/pdf;"
  " name*0*=UTF-8''R%C3%A9; name*1=sum.pdf\r\nContent-Disposition: attachment; filename=\"a.pdf\"\r\nContent-Transfer-Encoding: base64\r\n\r\n"
  "JVBERi0xLjQK\r\n--outer\r\nContent-Type: message/rfc822\r\n\r\nSubject: inner\r\n\r\ninner body\r\n--outer--\r\n",
  "Subject: plain\nContent-Type: text/plain; charset=koi8-r\n\n\360\322\311\327\305\324\n> quoted\n>> deeper\n",
  "Content-Type: text/html\n\n<html><head><style>p{}</style><title>T&amp;x</title></head><body bgcolor=#fff>"
  "<div style=\"display:none\">pre</div><ul><li>one<li>two<ol start=3><li>x</ol></ul><blockquote>q<br>r</blockquote>"
  "<pre>  a\n b</pre><font color=red face=courier>f</font>&eacute;&#x20AC;&#150;<!-- c --><script>bad()</script></body></html>",
  "From ada@example.org Tue Nov 17 10:00:00 2026\nSubject: one\n\n>From x\n\nFrom b@x Wed Nov 18 08:30:00 2026\nSubject: two\n\nbody\n",
  "Content-Type: multipart/signed; boundary=s\nDate: 18-Nov-26 10:30 EST\n\n--s\n\ntext\n--s\nContent-Type: application/pgp-signature\n\nSIG\n--s--\n",
  "Content-Type: text/plain; charset=ISO-2022-JP\nSubject: =?iso-2022-jp?B?GyRCJDMkcyRLJEEkTxsoQg==?=\n\n\033$B$3$s$K$A$O\033(B\n",
  "Content-Type: multipart/digest; boundary=d\n\n--d\n\nSubject: a\n\nx\n--d\nContent-Type: text/plain\n\ny\n--d--\n",
  /* an IMAP server's side of a sync (the client's tags are D1, D2 ...) */
  "* OK [CAPABILITY IMAP4rev1 AUTH=PLAIN SASL-IR UIDPLUS MOVE SPECIAL-USE IDLE CONDSTORE ENABLE X-GM-EXT-1 ESEARCH] hi\r\n"
  "D1 OK [CAPABILITY IMAP4rev1 UIDPLUS MOVE SPECIAL-USE CONDSTORE X-GM-EXT-1 ESEARCH] in\r\n"
  "* LIST (\\HasNoChildren) \"/\" INBOX\r\n* LIST (\\Sent) \"/\" \"Sent\"\r\n* LIST (\\Noselect) \"/\" {8}\r\n[Gmail]/\r\n"
  "* LIST () \"/\" \"[Gmail]/Caf&AOk-\"\r\n* LIST (\\All) NIL \"[Gmail]/All Mail\"\r\nD2 OK\r\n"
  "* 3 EXISTS\r\n* OK [UIDVALIDITY 9] x\r\n* OK [UIDNEXT 20] x\r\n* OK [HIGHESTMODSEQ 12345678901234] x\r\nD3 OK [READ-WRITE] x\r\n"
  "* 1 FETCH (UID 4 RFC822.SIZE 40 INTERNALDATE \"17-Nov-2026 10:00:00 +0000\")\r\n"
  "* 2 FETCH (UID 7 RFC822.SIZE 900000 INTERNALDATE \"18-Nov-2026 10:00:00 -0130\")\r\nD4 OK\r\n"
  "* 1 FETCH (UID 4 FLAGS (\\Seen $Forwarded) X-GM-LABELS (\\Inbox \"Work\" Receipts) BODY[] {22}\r\nSubject: a\r\n\r\nbody\r\n)\r\nD5 OK\r\n"
  "* 2 FETCH (UID 7 FLAGS () BODY[HEADER] {14}\r\nSubject: b\r\n\r\n BODYSTRUCTURE ((\"text\" \"plain\" NIL NIL NIL \"7bit\" 1 1)"
  "(\"image\" \"png\" (\"name\" \"a.png\") NIL NIL \"base64\" 9 NIL (\"attachment\" (\"filename\" \"=?utf-8?q?b=C3=A4r?=\")) NIL NIL) \"mixed\"))\r\n"
  "D6 OK\r\n* ESEARCH (TAG \"D7\") UID ALL 4,7\r\n* VANISHED (EARLIER) 1:3,5\r\nD7 OK\r\n+ go\r\nD8 OK [APPENDUID 9 21]\r\n* OK [COPYUID 9 4 30]\r\n* BYE\r\n",
  /* a POP3 server's side, and an SMTP server's */
  "+OK ready <1.2@example.com>\r\n+OK\r\nUIDL\r\nTOP\r\nSASL PLAIN\r\n.\r\n+OK\r\n+OK\r\n+OK\r\n1 aaa\r\n2 bbb\r\n.\r\n"
  "+OK\r\nSubject: one\r\n\r\n..x\r\n.\r\n+OK\r\nSubject: two\r\n\r\n.\r\n+OK\r\n",
  "220 hi\r\n250-hi\r\n250-AUTH PLAIN LOGIN XOAUTH2\r\n250-SIZE 1000\r\n250-PIPELINING\r\n250-DSN\r\n250 8BITMIME\r\n"
  "235 ok\r\n250 ok\r\n250 ok\r\n550 no\r\n354 go\r\n250 ok\r\n221 bye\r\n",
  "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\n<cli\r\n1a\r\nentConfig><emailProvider>\r\n0\r\n\r\n",
  "<clientConfig><emailProvider><displayName>X &amp; &#xe9;</displayName><incomingServer type=\"imap\"><hostname>imap.%EMAILDOMAIN%</hostname>"
  "<port>993</port><socketType>SSL</socketType><username>%EMAILLOCALPART%</username></incomingServer><outgoingServer type=\"smtp\">"
  "<hostname><![CDATA[smtp.example.org]]></hostname><port>587</port><socketType>STARTTLS</socketType></outgoingServer></emailProvider></clientConfig>"
  "<d:multistatus xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\"><d:response><d:href>/c/h/</d:href><d:propstat><d:prop>"
  "<d:resourcetype><d:collection/><c:calendar/></d:resourcetype><d:current-user-principal><d:href>/p/</d:href></d:current-user-principal>"
  "<c:calendar-home-set><d:href>/c/</d:href></c:calendar-home-set><d:sync-token>t</d:sync-token><d:getetag>\"e\"</d:getetag>"
  "<c:calendar-data><![CDATA[BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:u\r\nDTSTART:20261201T100000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n]]></c:calendar-data>"
  "</d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response><d:response><d:href>/c/h/x.ics</d:href><d:status>HTTP/1.1 404 x</d:status></d:response>"
  "<d:sync-token>t2</d:sync-token></d:multistatus>",
  "HTTP/1.1 207 Multi-Status\r\nContent-Type: application/xml\r\nTransfer-Encoding: chunked\r\nETag: \"x\"\r\n\r\n10\r\n<d:multistatus x\r\n"
  "11\r\nmlns:d=\"DAV:\"/>\r\n\r\n0\r\n\r\nHTTP/1.1 401 No\r\nWWW-Authenticate: Basic realm=x\r\nContent-Length: 0\r\n\r\n",
  "\"IMPLEMENTATION\" \"x\"\r\n\"SASL\" \"PLAIN\"\r\n\"STARTTLS\"\r\n\"SIEVE\" \"vacation date relational\"\r\nOK\r\nOK\r\n"
  "\"SASL\" \"PLAIN\"\r\n\"SIEVE\" \"vacation\"\r\nOK\r\nOK\r\n\"dispatch-vacation\" ACTIVE\r\n{5}\r\nabcde\r\nOK\r\nOK\r\nNO \"x\"\r\nBYE\r\n",
  "Content-Type: multipart/signed; protocol=\"application/pkcs7-signature\"; boundary=s\r\n\r\n--s\r\nContent-Type: text/plain\r\n\r\nx\r\n--s\r\n"
  "Content-Type: application/pkcs7-signature\r\nContent-Transfer-Encoding: base64\r\n\r\nMIIBAgYJKoZIhvcNAQcCoIH0MIHxAgEBMQ0wCwYJYIZIAWUDBAIBMAsGCSqGSIb3DQEHATGB0TCBzgIBATAmMA4xDDAKBgNVBAMMA0FkYQIU\r\n--s--\r\n",
  "<html><head><style>/*x*/ .a{color:red;display:none} p.b,#c{font-weight:bold;font-size:20px} @media x{p{color:blue}} *{} div p{x:y}</style></head><body><p class=\"a b\" id=c>t</p></body></html>",
};
static const char *const tokens[] = {
  "\r\n", "\n", "--", "--outer", "--alt--", "=?", "?=", "=?utf-8?b?", "=?utf-8?q?", "boundary=", "charset=", "name*0*=",
  "<", ">", "\"", "\\", "(", ")", ":", ";", ",", "@", "&", "&#", "&#x", "<p>", "</td>", "<table>", "<tr>", "<td colspan=999>",
  "<li>", "<ol start=-5>", "<img src=http://x/>", "<a href=", "style=\"font-size:0\"", "<!--", "-->", "<script>", "</script",
  "\0", "\377", "\303", "\342\202", "Content-Type: multipart/mixed; boundary=b\n\n--b\n", "Content-Transfer-Encoding: base64\n",
  "\nFrom ", ">From ", " \r\n", "%", "%C3", "''", "*", "=\r\n", "=ZZ", "\033$B", "\033(B", "+0100", "GMT", "Feb 29",
  "from:", "-is:unread", "received:..", "\"phrase", "after:2026-02-30",
  "{5}\r\n", "{99999999}\r\n", "{3+}\r\n", "* ", "D1 OK ", "D3 NO ", "NIL", "(((", ")))", "BODY[", "]<0>", "\\Noselect",
  "+ \r\n", "250-", "354 ", "+OK\r\n", "-ERR\r\n", ".\r\n", "4294967296", "*:*", "</incomingServer>", "<!DOCTYPE"
};

static size_t mutate(const char *in, size_t n, char *out, size_t cap)
{
  size_t len = n < cap ? n : cap, k;
  int ops = 1 + (int)(dn_random() % 8), i;
  memcpy(out, in, len);
  for (i = 0; i < ops; i++) {
    u32 r = dn_random();
    size_t at = len ? dn_random() % (u32)(len + 1) : 0;
    switch (r % 6) {
    case 0: if (len) out[dn_random() % (u32)len] ^= (char)(1 << (dn_random() % 8)); break;
    case 1: if (len) out[dn_random() % (u32)len] = (char)dn_random(); break;
    case 2: {   /* a token in */
      const char *t = tokens[dn_random() % (sizeof tokens / sizeof tokens[0])];
      size_t tl = strlen(t);
      if (!tl) tl = 1;    /* "\0" */
      if (len + tl < cap) { memmove(out + at + tl, out + at, len - at); memcpy(out + at, t, tl); len += tl; }
      break;
    }
    case 3: {   /* a piece out */
      size_t cut = dn_random() % 64;
      if (at + cut > len) cut = len - at;
      memmove(out + at, out + at + cut, len - at - cut);
      len -= cut;
      break;
    }
    case 4: {   /* a piece repeated (deep nesting, long lines) */
      size_t from = len ? dn_random() % (u32)len : 0, pl = dn_random() % 200, rep = 1 + dn_random() % 50;
      if (from + pl > len) pl = len - from;
      for (k = 0; k < rep && len + pl < cap && pl; k++) {
        memmove(out + at + pl, out + at, len - at);
        memcpy(out + at, out + from, pl);
        len += pl;
      }
      break;
    }
    default: if (len) len = dn_random() % (u32)len + 1; break;   /* cut short */
    }
  }
  return len;
}

/* ---- a network whose server says the input, whatever the client sends */
typedef struct { DnConn c; const char *d; size_t n, at; } Blob;
static int b_poll(DnConn *c) { return DN_OK; }
static int b_send(DnConn *c, const void *p, size_t n) { return (int)n; }
static int b_recv(DnConn *c, void *p, size_t n)
{
  Blob *b = (Blob *)c;
  size_t k = b->n - b->at;
  if (!k) return DN_ECLOSED;
  if (k > n) k = n;
  if (k > 777) k = 777 + (b->at % 3);         /* in pieces, so lines and literals split */
  memcpy(p, b->d + b->at, k);
  b->at += k;
  return (int)k;
}
static int b_starttls(DnConn *c) { c->tls = 1; return DN_OK; }
static int b_wait(DnConn *c, int w, int ms) { return 1; }
static void b_close(DnConn *c) { dn_conn_free_common(c); }
static const DnConnOps blob_ops = { b_poll, b_send, b_recv, b_starttls, b_wait, b_close };
static const char *blob_d;
static size_t blob_n;
static int b_open(DnNet *net, const char *host, u16 port, const DnNetOpts *o, DnConn **out)
{
  Blob *b = (Blob *)dn_conn_new(&blob_ops, host, sizeof *b);
  if (!b) return DN_ENOMEM;
  b->d = blob_d;
  b->n = blob_n;
  b->c.tls = 1;
  *out = &b->c;
  return DN_OK;
}
static DnNet blob_net = { "fuzz", b_open, NULL, 0 };
static DnStore *fz_store;

static void sessions(const char *d, size_t n)
{
  DnAccount *a;
  DnAuth au;
  int i, r;
  if (!fz_store) {
    char dir[600];
    const char *t = getenv("TMP");
    snprintf(dir, sizeof dir, "%s/dispatch_fuzz_store", t && *t ? t : "/tmp");
    { char cmd[700]; snprintf(cmd, sizeof cmd, "mkdir -p '%s'", dir); if (system(cmd)) return; }
    if (dn_store_open(dir, &fz_store)) return;
  }
  while (fz_store->nacc) dn_account_remove(fz_store, fz_store->acc[0]->id);
  memset(&au, 0, sizeof au);
  au.pass = "pw";
  blob_d = d;
  blob_n = n;
  if ((a = dn_account_add(fz_store, DN_ACC_IMAP, "F", "f@example.com")) != NULL) {
    DnImap *im;
    dn_kv_set(&a->kv, "imap.host", "imap.example.com");
    dn_kv_set(&a->kv, "imap.whole", "100");
    if (dn_imap_new(fz_store, a->id, &blob_net, &au, NULL, &im) == DN_OK) {
      DnFolder *in = dn_folder_of_kind(fz_store, a->id, FK_INBOX);
      DnBuf part;
      dn_buf_init(&part);
      dn_imap_queue(im, DN_IMAP_SYNC, 0, 0);
      if (in) { DnMsg t; u32 id; memset(&t, 0, sizeof t); t.uid = 7; t.flags = MF_PARTIAL; dn_kv_set(&in->kv, "server.name", "INBOX");
        if (!dn_msg_add_ex(fz_store, in, "Subject: p\r\n\r\n", 15, &t, &id)) { dn_imap_queue(im, DN_IMAP_FETCH, in->id, id); dn_imap_queue_part(im, in->id, id, "2", 0, 5, &part); } }
      dn_imap_queue(im, DN_IMAP_IDLE, 0, 0);
      dn_imap_queue(im, DN_IMAP_LOGOUT, 0, 0);
      for (i = 0; i < 20000 && (r = dn_imap_step(im, 0)) == DN_EAGAIN; i++) ;
      dn_imap_free(im);
      dn_buf_free(&part);
    }
  }
  if ((a = dn_account_add(fz_store, DN_ACC_POP3, "P", "p@example.com")) != NULL) {
    DnPop3 *p;
    dn_kv_set(&a->kv, "pop3.host", "pop.example.com");
    dn_kv_set(&a->kv, "pop3.whole", "20");
    dn_kv_set(&a->kv, "smtp.host", "smtp.example.com");
    if (dn_pop3_new(fz_store, a->id, &blob_net, &au, NULL, &p) == DN_OK) {
      for (i = 0; i < 20000 && (r = dn_pop3_step(p, 0)) == DN_EAGAIN; i++) ;
      dn_pop3_free(p);
    }
    {
      DnSmtp *sm;
      const char *to[] = { "a@example.org", "b@example.org" };
      if (dn_smtp_new(fz_store, a->id, &blob_net, &au, NULL, &sm) == DN_OK) {
        dn_smtp_queue(sm, "p@example.com", to, 2, "Subject: x\r\n\r\n.dot\r\n", 20);
        for (i = 0; i < 20000 && (r = dn_smtp_step(sm, 0)) == DN_EAGAIN; i++) ;
        dn_smtp_free(sm);
      }
    }
  }
  if ((a = dn_account_add(fz_store, DN_ACC_IMAP, "S", "s@example.com")) != NULL) {
    DnSieve *v;
    dn_kv_set(&a->kv, "imap.host", "imap.example.com");
    if (dn_sieve_new(fz_store, a->id, &blob_net, &au, NULL, (dn_random() & 1) ? "require \"vacation\";\r\nvacation \"x\";\r\n" : NULL, &v) == DN_OK) {
      for (i = 0; i < 20000 && (r = dn_sieve_step(v, 0)) == DN_EAGAIN; i++) ;
      dn_sieve_free(v);
    }
  }
  {
    DnHttp *h;
    if (dn_https_get(&blob_net, "autoconfig.example.org", "/mail/config-v1.1.xml", NULL, &h) == DN_OK) {
      for (i = 0; i < 20000 && (r = dn_http_step(h, 0)) == DN_EAGAIN; i++) ;
      dn_http_free(h);
    }
  }
}

/* CalDAV/CardDAV: a whole sync against hostile answers, once as the bytes of a connection
   (the HTTP reader), once as the body of every answer (the engine) */
static const char *dav_body; static size_t dav_n; static int dav_calls;
static int dav_fake(void *ctx, const DnDavReq *rq, DnDavResp *rs)
{
  rs->status = (dav_calls++ % 5) == 4 ? 301 : 207;
  if (rs->status == 301) strcpy(rs->location, "/elsewhere/");
  rs->basic = 1;
  return dn_buf_add(&rs->body, dav_body, dav_n);
}
static void dav_session(const char *d, size_t n)
{
  DnAccount *a;
  DnCalSet cals;
  DnPeople ppl;
  DnAuth au;
  int pass, i, r;
  if (!fz_store) return;
  while (fz_store->nacc) dn_account_remove(fz_store, fz_store->acc[0]->id);
  memset(&au, 0, sizeof au);
  au.pass = "pw";
  if (!(a = dn_account_add(fz_store, DN_ACC_IMAP, "D", "d@example.com"))) return;
  dn_kv_set(&a->kv, "dav.url", "dav.example.com");
  dn_kv_set(&a->kv, "dav.shared", "/c/s/\n../x/");
  if (dn_cals_open(fz_store, &cals)) return;
  if (dn_people_open(fz_store, &ppl)) { dn_cals_close(&cals); return; }
  for (pass = 0; pass < 2; pass++) {
    DnDav *dv;
    DnDavOpts o;
    memset(&o, 0, sizeof o);
    if (pass) { o.fake = dav_fake; dav_body = d; dav_n = n; dav_calls = 0; }
    blob_d = d; blob_n = n;
    if (dn_dav_new(fz_store, a->id, &cals, &ppl, &blob_net, &au, &o, &dv)) continue;
    for (i = 0; i < 20000 && (r = dn_dav_step(dv, 0)) == DN_EAGAIN; i++) ;
    dn_dav_free(dv);
  }
  dn_dav_forget(fz_store, a->id);
  while (cals.ncal) dn_cal_remove(&cals, cals.cal[0]->id);
  while (ppl.nbook) dn_book_remove(&ppl, ppl.book[0]->id);
  dn_cals_close(&cals);
  dn_people_close(&ppl);
}

/* what servers say, parsed on its own */
static void server_text(const char *d, size_t n)
{
  DnIResp r;
  DnIPart parts[16];
  DnUidSet us;
  DnAutoconf ac;
  DnBuf b;
  int np, st;
  dn_iresp_init(&r);
  if (dn_iresp_parse(d, n, &r) == DN_OK) {
    const DnIVal *v = dn_ival(&r, r.args);
    int k;
    dn_imap_caps_parse(&r, v, 0);
    dn_imap_caps_parse(&r, dn_ival(&r, r.codev), 0);
    dn_imap_flags_read(&r, dn_ifetch_get(&r, "FLAGS"));
    for (k = 0; k < 8; k++) { const DnIVal *x = dn_ikid(&r, v, k); char *t = dn_ival_dup(x); dn_free(t); }
  }
  dn_iresp_free(&r);
  dn_imap_structure(d, n, parts, 16, &np);
  if (dn_uidset_parse(d, n > 200 ? 200 : n, &us) == DN_OK) { dn_uidset_count(&us); dn_uidset_nth(&us, 3); dn_uidset_free(&us); }
  dn_buf_init(&b);
  dn_http_parse(d, n, 1, &st, &b);
  dn_buf_free(&b);
  dn_autoconf_xml(d, n, "a@example.org", &ac);
}

static int each_count(void *ctx, const char *raw, size_t n, DnTime t) { (void)raw; (void)n; (void)t; (*(int *)ctx)++; return DN_OK; }

/* everything that reads hostile text, on one input */
static void exercise(const char *d, size_t n)
{
  DnFields f;
  DnMime m;
  DnSummary s;
  DnBuf b;
  size_t body;
  int i;
  char *nt = dn_strndup(d, n);    /* NUL-terminated for the string functions */
  if (!nt) return;
  dn_buf_init(&b);
  if (dn_fields_parse(d, n, &f, &body) == DN_OK) {
    for (i = 0; i < f.n && i < 50; i++) {
      char *u = dn_header_decode(f.f[i].value, f.f[i].vlen);
      if (u) {
        DnAddrList l = { NULL, 0 };
        DnIds ids = { NULL, 0 };
        DnParams p;
        DnTime t;
        dn_addr_parse(u, strlen(u), &l);
        dn_addrlist_free(&l);
        dn_ids_parse(u, strlen(u), &ids);
        dn_ids_free(&ids);
        if (dn_params_parse(u, strlen(u), &p) == DN_OK) dn_params_free(&p);
        dn_date_parse(u, &t, NULL);
        dn_date_iso_parse(u, &t);
        dn_free(u);
      }
    }
    dn_fields_free(&f);
  }
  if (dn_mime_parse(d, n, &m) == DN_OK) {
    { DnSigInfo si; dn_smime_check(&m, "20261118000000", &si); }
    int idx[64], inl[64], na;
    for (i = 0; i < m.np && i < 100; i++) {
      dn_buf_clear(&b);
      dn_part_text(&m, i, &b);
      if (!strcmp(m.p[i].type, "text/html")) {
        DnDoc *doc;
        if (dn_html_parse(dn_buf_str(&b), b.n, &doc) == DN_OK) { char *t = dn_doc_text(doc); dn_free(t); dn_doc_free(doc); }
      }
    }
    na = dn_mime_attachments(&m, idx, inl, 64);
    for (i = 0; i < na; i++) { char *fn = dn_part_filename(&m, idx[i]); dn_free(fn); }
    /* Remove Attachment (round 3): the message without each of its first attachments, read again */
    for (i = 0; i < na && i < 3; i++) {
      DnBuf o;
      DnMime m2;
      dn_buf_init(&o);
      if (dn_mime_remove_part(d, n, idx[i], &o) == DN_OK && dn_mime_parse(o.p ? o.p : "", o.n, &m2) == DN_OK) dn_mime_free(&m2);
      dn_buf_free(&o);
    }
    dn_mime_by_cid(&m, "cid:x@y");
    dn_mime_free(&m);
  }
  if (dn_summarize(d, n, &s) == DN_OK) dn_summary_free(&s);
  {
    /* Automatic Replies' and Delay Delivery's readers of a header (round 3), on an empty store */
    static DnStore none;
    char who[100];
    dn_autoreply_wants(&none, d, n, who, sizeof who);
    dn_outbox_send_after(d, n);
  }
  {
    DnDoc *doc;
    if (dn_html_parse(d, n, &doc) == DN_OK) { char *t = dn_doc_text(doc); dn_free(t); dn_doc_free(doc); }
    if (dn_text_doc(d, n, &doc) == DN_OK) { char *t = dn_doc_text(doc); dn_free(t); dn_doc_free(doc); }
  }
  dn_buf_clear(&b);
  dn_flowed_decode(d, n, (int)(n & 1), &b);
  for (i = 0; i < CS_COUNT; i++) { dn_buf_clear(&b); dn_decode_id(i, d, n > 4096 ? 4096 : n, &b); }
  dn_buf_clear(&b); dn_words_decode(d, n > 8192 ? 8192 : n, &b);
  dn_buf_clear(&b); dn_utf8_to_latin1(d, n, &b);
  dn_buf_clear(&b); dn_fold(d, n, &b);
  dn_buf_clear(&b); dn_mutf7_decode(d, n, &b);
  dn_buf_clear(&b); dn_cte_decode(CTE_QP, d, n, &b);
  dn_buf_clear(&b); dn_cte_decode(CTE_BASE64, d, n, &b);
  dn_buf_clear(&b); dn_cte_decode(CTE_UUENCODE, d, n, &b);
  {
    int count = 0;
    dn_mbox_read_mem(d, n, each_count, &count);
  }
  {
    DnQuery *q;
    char qs[300];
    size_t ql = n < sizeof qs - 1 ? n : sizeof qs - 1;
    memcpy(qs, d, ql);
    qs[ql] = 0;
    if (dn_query_parse(qs, &q) == DN_OK) {
      DnMsg msg;
      DnMatchEnv env;
      memset(&msg, 0, sizeof msg);
      memset(&env, 0, sizeof env);
      msg.from_name = msg.from_addr = msg.rcpt = msg.subject = msg.preview = msg.srvid = nt;
      env.now = 1800000000u;
      env.body = nt;
      dn_query_match(q, &msg, &env);
      dn_query_free(q);
    }
  }
  dn_buf_free(&b);
  dn_free(nt);
  server_text(d, n);
  sessions(d, n);
  dav_session(d, n);
  {
    DnDavProps *pp;
    int np;
    DnUrl u, v;
    if (dn_dav_multistatus(d, n, &pp, &np, NULL, 0) == DN_OK) dn_dav_props_free(pp, np);
    {
      DnTnefFile *tf;
      int nt;
      char *t = (char *)dn_alloc(n + 6);
      if (t) {
        memcpy(t, "\x78\x9F\x3E\x22\x01\x00", 6);   /* the input as TNEF behind its signature */
        memcpy(t + 6, d, n);
        if (dn_tnef_files(t, n + 6, &tf, &nt) == DN_OK) dn_tnef_free(tf, nt);
        dn_free(t);
      }
    }
    char *z = dn_strndup(d, n);
    if (z && dn_url_parse(z, &u) == DN_OK) dn_url_resolve(&u, z, &v);
    dn_free(z);
  }
}

static void keep(const char *name, const char *d, size_t n, int say)
{
  char path[600];
  const char *t = getenv("TMP");
  FILE *fp;
  snprintf(path, sizeof path, "%s/%s", t && *t ? t : "/tmp", name);
  if ((fp = fopen(path, "wb"))) { fwrite(d, 1, n, fp); fclose(fp); if (say) printf("fuzz: the input is in %s\n", path); }
}

int main(int argc, char **argv)
{
  long iters = argc > 1 ? atol(argv[1]) : 3000, i;
  u32 seed = argc > 2 ? (u32)atol(argv[2]) : (u32)time(NULL);
  static char buf[65536];
  double worst = 0;
  clock_t start = clock();
  if (argc > 2 && !strcmp(argv[1], "-r")) {
    FILE *fp = fopen(argv[2], "rb");
    size_t n;
    if (!fp) { printf("fuzz: can't read %s\n", argv[2]); return 2; }
    n = fread(buf, 1, sizeof buf, fp);
    fclose(fp);
    exercise(buf, n);
    printf("fuzz: %s read without trouble\n", argv[2]);
    return 0;
  }
  dn_random_seed(seed);
  for (i = 0; i < (long)(sizeof seeds / sizeof seeds[0]); i++) exercise(seeds[i], strlen(seeds[i]));
  for (i = 0; i < iters; i++) {
    const char *s = seeds[dn_random() % (sizeof seeds / sizeof seeds[0])];
    size_t n = mutate(s, strlen(s), buf, sizeof buf);
    clock_t t0;
    double dt;
    keep("dispatch_fuzz_last.eml", buf, n, 0);
    t0 = clock();
    exercise(buf, n);
    dt = (double)(clock() - t0) / CLOCKS_PER_SEC;
    if (dt > worst) worst = dt;
    if (dt > 2.0) { printf("fuzz: an input took %.1f s (the bound is 2 s)\n", dt); keep("dispatch_fuzz_crash.eml", buf, n, 1); return 1; }
    if ((double)(clock() - start) / CLOCKS_PER_SEC > 600) break;
  }
  if (fz_store) dn_store_close(fz_store);
  printf("fuzz: %ld inputs (seed %u), slowest %.3f s, nothing found\n", i, seed, worst);
  return 0;
}
