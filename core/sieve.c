/* sieve.c - the vacation script and the ManageSieve client (sieve.h), a protothread like pop3.c
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "sieve.h"
#include "datetime.h"
#include "pt.h"

void dn_sieve_quote(DnBuf *out, const char *s)
{
  dn_buf_addc(out, '"');
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') dn_buf_addc(out, '\\');
    if (*s == '\r') continue;
    dn_buf_addc(out, *s);
  }
  dn_buf_addc(out, '"');
}
static void iso_utc(DnBuf *b, DnTime t)
{
  DnTm tm;
  dn_time_split(t, 0, &tm);
  dn_buf_printf(b, "\"%04d-%02d-%02dT%02d:%02d:%02d+00:00\"", tm.year, tm.month, tm.day, tm.hour, tm.min, tm.sec);
}
int dn_sieve_vacation(const char *text, DnTime start, DnTime end, const char *const *addrs, int naddrs,
                      const char *subject, int days, DnBuf *out)
{
  const char *p;
  int i, timed = start || end;
  dn_buf_clear(out);
  dn_buf_adds(out, "# Dispatch's Automatic Replies (made by Dispatch: changed there, not here)\r\n");
  dn_buf_adds(out, timed ? "require [\"vacation\", \"date\", \"relational\"];\r\n" : "require [\"vacation\"];\r\n");
  if (timed) {
    dn_buf_adds(out, "if allof (");
    if (start) { dn_buf_adds(out, "currentdate :zone \"+0000\" :value \"ge\" \"iso8601\" "); iso_utc(out, start); }
    if (start && end) dn_buf_adds(out, ",\r\n          ");
    if (end) { dn_buf_adds(out, "currentdate :zone \"+0000\" :value \"lt\" \"iso8601\" "); iso_utc(out, end); }
    dn_buf_adds(out, ") {\r\n");
  }
  dn_buf_printf(out, "%svacation :days %d", timed ? "  " : "", days < 1 ? 1 : days > 30 ? 30 : days);
  if (subject && *subject) { dn_buf_adds(out, " :subject "); dn_sieve_quote(out, subject); }
  if (naddrs > 0) {
    dn_buf_adds(out, " :addresses [");
    for (i = 0; i < naddrs; i++) { if (i) dn_buf_adds(out, ", "); dn_sieve_quote(out, addrs[i]); }
    dn_buf_addc(out, ']');
  }
  /* the reply as a multi-line string: lines starting with a dot get another */
  dn_buf_adds(out, " text:\r\n");
  for (p = text ? text : ""; *p;) {
    const char *e = strchr(p, '\n');
    size_t n = e ? (size_t)(e - p) : strlen(p);
    if (n && p[n - 1] == '\r') n--;
    if (*p == '.') dn_buf_addc(out, '.');
    dn_buf_add(out, p, n);
    dn_buf_adds(out, "\r\n");
    p += (e ? (size_t)(e - p) + 1 : n);
  }
  dn_buf_adds(out, ".\r\n;\r\n");
  if (timed) dn_buf_adds(out, "}\r\n");
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* ---------------------------------------------------------------- ManageSieve */
struct DnSieve {
  DnStore *st;
  u32 acc;
  DnNet *net;
  DnServer sv;
  DnConn *c;
  const DnAuth *auth;
  char *script;
  int lc, rl;                 /* the session's place; the response reader's */
  int starttls, plain, tls;   /* the server offers STARTTLS, SASL PLAIN; TLS is on */
  char exts[512];             /* its SIEVE extensions, space-separated */
  int ours_active, other_active, ours_there;
  char other[128];
  int status;                 /* the last response: 1 OK, 0 NO, -1 BYE */
  char text[300];             /* its text */
  DnBuf line, lit;
  long litn;
  char err[640];
};

static int fail(DnSieve *v, int r, const char *what)
{
  if (v->c && v->c->err[0] && r != DN_EPROTO) snprintf(v->err, sizeof v->err, "%s", v->c->err);
  else snprintf(v->err, sizeof v->err, "%s (Sieve): %s", v->sv.host, what ? what : dn_strerror(r));
  return r < 0 ? r : DN_EPROTO;
}

int dn_sieve_new(DnStore *s, u32 account, DnNet *net, const DnAuth *auth, const char *ca_file, const char *script, DnSieve **out)
{
  DnAccount *a = dn_account_get(s, account);
  DnSieve *v;
  const char *h;
  int r;
  *out = NULL;
  if (!a) return DN_EINVAL;
  if (!(v = (DnSieve *)dn_calloc(1, sizeof *v))) return DN_ENOMEM;
  if ((r = dn_server_of(a, "imap", &v->sv)) && !dn_kv_get(&a->kv, "sieve.host")) { dn_free(v); return r; }
  if ((h = dn_kv_get(&a->kv, "sieve.host")) && *h) dn_strlcpy(v->sv.host, h, sizeof v->sv.host);
  if (!v->sv.user[0]) dn_strlcpy(v->sv.user, a->address ? a->address : "", sizeof v->sv.user);
  v->sv.port = (u16)dn_kv_int(&a->kv, "sieve.port", 4190);
  v->sv.tls = DN_TLS_STARTTLS;
  v->sv.verify = (int)dn_kv_int(&a->kv, "tls.verify", 1);
  v->sv.ca_file = ca_file;
  v->st = s; v->acc = account; v->net = net; v->auth = auth;
  if (script && !(v->script = dn_strdup(script))) { dn_free(v); return DN_ENOMEM; }
  dn_buf_init(&v->line);
  dn_buf_init(&v->lit);
  *out = v;
  return DN_OK;
}
void dn_sieve_free(DnSieve *v)
{
  if (!v) return;
  if (v->c) dn_conn_close(v->c);
  dn_free(v->script);
  dn_buf_free(&v->line);
  if (v->lit.p) memset(v->lit.p, 0, v->lit.n);
  dn_buf_free(&v->lit);
  dn_free(v);
}
const char *dn_sieve_error(const DnSieve *v) { return v->err; }
int dn_sieve_has(const DnSieve *v, const char *ext)
{
  size_t n = strlen(ext);
  const char *p = v->exts;
  while ((p = dn_casestr(p, ext))) {
    if ((p == v->exts || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return 1;
    p += n;
  }
  return 0;
}

/* a quoted string at *p (its text into out, cap bytes): 1, else 0 */
static int qstring(const char **p, char *out, size_t cap)
{
  const char *s = *p;
  size_t k = 0;
  if (*s != '"') return 0;
  for (s++; *s && *s != '"'; s++) {
    if (*s == '\\' && s[1]) s++;
    if (k + 1 < cap) out[k++] = *s;
  }
  out[k] = 0;
  if (*s != '"') return 0;
  *p = s + 1;
  return 1;
}
/* one line of a capability listing or LISTSCRIPTS taken in */
static void take_line(DnSieve *v, int listing)
{
  const char *p = v->line.p;
  char a[512], b[512];
  if (!p) return;
  if (!listing) {
    if (!qstring(&p, a, sizeof a)) return;
    while (*p == ' ') p++;
    b[0] = 0;
    qstring(&p, b, sizeof b);
    if (!dn_casecmp(a, "STARTTLS")) v->starttls = 1;
    else if (!dn_casecmp(a, "SASL")) { if (dn_casestr(b, "PLAIN") && (dn_casestr(b, "PLAIN")[5] == ' ' || !dn_casestr(b, "PLAIN")[5])) v->plain = 1; }
    else if (!dn_casecmp(a, "SIEVE")) dn_strlcpy(v->exts, b, sizeof v->exts);
    return;
  }
  if (!qstring(&p, a, sizeof a)) return;
  while (*p == ' ') p++;
  if (!strcmp(a, DN_SIEVE_NAME)) { v->ours_there = 1; if (!dn_casecmp(p, "ACTIVE")) v->ours_active = 1; }
  else if (!dn_casecmp(p, "ACTIVE")) { v->other_active = 1; dn_strlcpy(v->other, a, sizeof v->other); }
}

/* a response read: lines taken in (listing 0: capabilities, 1: scripts) until OK, NO or BYE */
static int response(DnSieve *v, int listing, int t)
{
  int r;
  PT_BEGIN(v->rl);
  for (;;) {
    PT_CALL(v->rl, r, dn_conn_line(v->c, &v->line, 16384, t));
    if (r) return r;
    if (!v->line.p) continue;
    if (!dn_ncasecmp(v->line.p, "OK", 2) || !dn_ncasecmp(v->line.p, "NO", 2) || !dn_ncasecmp(v->line.p, "BYE", 3)) {
      const char *q = strchr(v->line.p, '"');
      v->status = !dn_ncasecmp(v->line.p, "OK", 2) ? 1 : !dn_ncasecmp(v->line.p, "NO", 2) ? 0 : -1;
      v->text[0] = 0;
      if (q) qstring(&q, v->text, sizeof v->text);
      else dn_strlcpy(v->text, v->line.p, sizeof v->text);
      break;
    }
    /* a literal {n} at the end of a line: its bytes follow (a script's name, rarely) */
    if (v->line.n > 2 && v->line.p[v->line.n - 1] == '}') {
      const char *b = strrchr(v->line.p, '{');
      v->litn = b ? atol(b + 1) : 0;
      if (v->litn > 0 && v->litn < 4096) {
        dn_buf_clear(&v->lit);
        PT_CALL(v->rl, r, dn_conn_read(v->c, &v->lit, (size_t)v->litn, t));
        if (r) return r;
        PT_CALL(v->rl, r, dn_conn_line(v->c, &v->line, 16384, t));
        if (r) return r;
        continue;
      }
    }
    take_line(v, listing);
  }
  PT_END(v->rl);
  return DN_OK;
}

static int step(DnSieve *v, int t)
{
  int r;
  PT_BEGIN(v->lc);
  if ((r = dn_server_connect(v->net, &v->sv, &v->c))) return fail(v, r, NULL);
  PT_CALL(v->lc, r, dn_conn_ready(v->c, t));
  if (r) return fail(v, r, NULL);
  PT_CALL(v->lc, r, response(v, 0, t));
  if (r) return fail(v, r, NULL);
  if (v->status != 1) return fail(v, DN_EPROTO, v->text[0] ? v->text : "it doesn't take connections");
  if (!v->starttls) return fail(v, DN_ETLS, "the server offers no STARTTLS, and Dispatch never sends a password without TLS");
  dn_conn_puts(v->c, "STARTTLS\r\n");
  PT_CALL(v->lc, r, dn_conn_flush(v->c, t));
  if (r) return fail(v, r, NULL);
  PT_CALL(v->lc, r, response(v, 0, t));
  if (r) return fail(v, r, NULL);
  if (v->status != 1) return fail(v, DN_ETLS, v->text);
  PT_CALL(v->lc, r, dn_conn_starttls(v->c, t));
  if (r) return fail(v, r, NULL);
  PT_CALL(v->lc, r, dn_conn_ready(v->c, t));
  if (r) return fail(v, r, NULL);
  /* the capabilities again, under TLS (RFC 5804 2.2) */
  v->starttls = v->plain = 0; v->exts[0] = 0;
  PT_CALL(v->lc, r, response(v, 0, t));
  if (r) return fail(v, r, NULL);
  if (!v->plain) return fail(v, DN_EPROTO, "the server doesn't offer PLAIN sign-in");
  {
    DnBuf b;
    const DnAccount *a = dn_account_get(v->st, v->acc);
    dn_buf_init(&b);
    if (!v->auth || !v->auth->pass || dn_sasl_plain(dn_auth_user(v->auth, &v->sv, a), v->auth->pass, &b)) { dn_buf_free(&b); return fail(v, DN_EINVAL, "no password"); }
    dn_conn_puts(v->c, "AUTHENTICATE \"PLAIN\" \"");
    dn_conn_write(v->c, b.p, b.n);
    dn_conn_puts(v->c, "\"\r\n");
    memset(b.p, 0, b.n);
    dn_buf_free(&b);
  }
  PT_CALL(v->lc, r, dn_conn_flush(v->c, t));
  if (r) return fail(v, r, NULL);
  PT_CALL(v->lc, r, response(v, 0, t));
  if (r) return fail(v, r, NULL);
  if (v->status != 1) return fail(v, DN_EPROTO, "the user name or password was refused");
  if (v->script && !dn_sieve_has(v, "vacation")) return fail(v, DN_EPROTO, "the server's Sieve has no vacation");
  if (v->script && strstr(v->script, "currentdate") && (!dn_sieve_has(v, "date") || !dn_sieve_has(v, "relational")))
    return fail(v, DN_EPROTO, "the server's Sieve can't keep to a time range (no date extension)");
  dn_conn_puts(v->c, "LISTSCRIPTS\r\n");
  PT_CALL(v->lc, r, dn_conn_flush(v->c, t));
  if (r) return fail(v, r, NULL);
  PT_CALL(v->lc, r, response(v, 1, t));
  if (r) return fail(v, r, NULL);
  if (v->status != 1) return fail(v, DN_EPROTO, v->text);
  if (v->script) {
    if (v->other_active) {
      snprintf(v->err, sizeof v->err, "%s (Sieve): your own script \"%.100s\" is active there; Dispatch didn't replace it", v->sv.host, v->other);
      return DN_EPROTO;
    }
    dn_conn_printf(v->c, "PUTSCRIPT \"%s\" {%lu+}\r\n", DN_SIEVE_NAME, (unsigned long)strlen(v->script));
    dn_conn_puts(v->c, v->script);
    dn_conn_puts(v->c, "\r\n");
    PT_CALL(v->lc, r, dn_conn_flush(v->c, t));
    if (r) return fail(v, r, NULL);
    PT_CALL(v->lc, r, response(v, 0, t));
    if (r) return fail(v, r, NULL);
    if (v->status != 1) return fail(v, DN_EPROTO, v->text[0] ? v->text : "the script was refused");
    if (!v->ours_active) {
      dn_conn_printf(v->c, "SETACTIVE \"%s\"\r\n", DN_SIEVE_NAME);
      PT_CALL(v->lc, r, dn_conn_flush(v->c, t));
      if (r) return fail(v, r, NULL);
      PT_CALL(v->lc, r, response(v, 0, t));
      if (r) return fail(v, r, NULL);
      if (v->status != 1) return fail(v, DN_EPROTO, v->text);
    }
  } else if (v->ours_there) {
    if (v->ours_active) {
      dn_conn_puts(v->c, "SETACTIVE \"\"\r\n");
      PT_CALL(v->lc, r, dn_conn_flush(v->c, t));
      if (r) return fail(v, r, NULL);
      PT_CALL(v->lc, r, response(v, 0, t));
      if (r) return fail(v, r, NULL);
      if (v->status != 1) return fail(v, DN_EPROTO, v->text);
    }
    dn_conn_printf(v->c, "DELETESCRIPT \"%s\"\r\n", DN_SIEVE_NAME);
    PT_CALL(v->lc, r, dn_conn_flush(v->c, t));
    if (r) return fail(v, r, NULL);
    PT_CALL(v->lc, r, response(v, 0, t));
    if (r) return fail(v, r, NULL);
    if (v->status != 1) return fail(v, DN_EPROTO, v->text);
  }
  dn_conn_puts(v->c, "LOGOUT\r\n");
  PT_CALL(v->lc, r, dn_conn_flush(v->c, t));
  if (r) return fail(v, r, NULL);
  PT_CALL(v->lc, r, response(v, 0, t));
  dn_conn_close(v->c);
  v->c = NULL;
  PT_END(v->lc);
  return DN_OK;
}
int dn_sieve_step(DnSieve *v, int timeout_ms)
{
  int r = step(v, timeout_ms);
  if (r != DN_OK && r != DN_EAGAIN) {
    if (v->c) { dn_conn_close(v->c); v->c = NULL; }
    v->lc = v->rl = 0;
  }
  return r;
}
