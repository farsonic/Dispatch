/*
 * fuzz.c - a mutation fuzzer for the parsers that read what strangers send: headers (fields,
 * encoded words, addresses, ids, parameters, dates), MIME (trees, bodies, attachments, names),
 * summaries, HTML and plain-text documents, format=flowed, every character set, mbox reading and
 * the search language. Built with ASan/UBSan, so any bad read, overflow or undefined behaviour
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
#include "../core/mbox.h"
#include "../core/search.h"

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
  "Content-Type: multipart/digest; boundary=d\n\n--d\n\nSubject: a\n\nx\n--d\nContent-Type: text/plain\n\ny\n--d--\n"
};
static const char *const tokens[] = {
  "\r\n", "\n", "--", "--outer", "--alt--", "=?", "?=", "=?utf-8?b?", "=?utf-8?q?", "boundary=", "charset=", "name*0*=",
  "<", ">", "\"", "\\", "(", ")", ":", ";", ",", "@", "&", "&#", "&#x", "<p>", "</td>", "<table>", "<tr>", "<td colspan=999>",
  "<li>", "<ol start=-5>", "<img src=http://x/>", "<a href=", "style=\"font-size:0\"", "<!--", "-->", "<script>", "</script",
  "\0", "\377", "\303", "\342\202", "Content-Type: multipart/mixed; boundary=b\n\n--b\n", "Content-Transfer-Encoding: base64\n",
  "\nFrom ", ">From ", " \r\n", "%", "%C3", "''", "*", "=\r\n", "=ZZ", "\033$B", "\033(B", "+0100", "GMT", "Feb 29",
  "from:", "-is:unread", "received:..", "\"phrase", "after:2026-02-30"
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
    dn_mime_by_cid(&m, "cid:x@y");
    dn_mime_free(&m);
  }
  if (dn_summarize(d, n, &s) == DN_OK) dn_summary_free(&s);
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
  printf("fuzz: %ld inputs (seed %u), slowest %.3f s, nothing found\n", i, seed, worst);
  return 0;
}
