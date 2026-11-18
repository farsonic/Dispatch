/* pop3.c - the POP3 client (pop3.h), a protothread like imap.c
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "pop3.h"
#include "pt.h"
#include "rules.h"

#define MAX_MSGS 100000
#define MAX_MSG (48u * 1024 * 1024)
#define MAX_LINE (1024 * 1024)

enum { PC_STLS = 1, PC_UIDL = 2, PC_TOP = 4, PC_USER = 8, PC_SASL_PLAIN = 16, PC_SASL_XOAUTH2 = 32 };

typedef struct { char uidl[72]; u32 size; int state; } PMsg;      /* state: 0 new, 1 seen before, 2 deleted */
typedef struct { DnTime t; char uidl[72]; } Seen;

struct DnPop3 {
  DnStore *st;
  u32 acc;
  DnNet *net;
  const DnAuth *auth;
  DnPop3Opts o;
  DnServer sv;
  DnConn *c;
  int lc, mech, have_uidl;
  u32 caps;
  char err[640];
  char stamp[256];            /* the greeting's <...> for APOP */
  DnBuf line, ml, cred;
  int ok;                     /* the last reply was +OK */
  int ml_done;
  PMsg *m; u32 n, i;
  Seen *seen; int nseen, seencap;
  int leave; long days, whole;
  int newmail, deleted;
  u32 done, total, last_id;
  char what[64];
  DnRules rules; int rules_loaded;
};

int dn_pop3_unstuff(const char *line, size_t n, DnBuf *out)
{
  if (n == 1 && line[0] == '.') return 1;
  if (n && line[0] == '.') { line++; n--; }
  dn_buf_add(out, line, n);
  dn_buf_adds(out, "\r\n");
  return 0;
}

static int fail(DnPop3 *p, int r, const char *what)
{
  if (p->c && p->c->err[0] && r != DN_EPROTO) snprintf(p->err, sizeof p->err, "%s", p->c->err);
  else snprintf(p->err, sizeof p->err, "%s: %s", p->sv.host, what ? what : dn_strerror(r));
  return r < 0 ? r : DN_EPROTO;
}

int dn_pop3_new(DnStore *st, u32 account, DnNet *net, const DnAuth *auth, const DnPop3Opts *o, DnPop3 **out)
{
  DnPop3 *p;
  DnAccount *a = dn_account_get(st, account);
  int r;
  *out = NULL;
  if (!a) return DN_EINVAL;
  if (!(p = (DnPop3 *)dn_calloc(1, sizeof *p))) return DN_ENOMEM;
  p->st = st;
  p->acc = account;
  p->net = net;
  p->auth = auth;
  if (o) p->o = *o;
  if ((r = dn_server_of(a, "pop3", &p->sv))) { dn_free(p); return r; }
  p->sv.ca_file = p->o.ca_file;
  p->leave = (int)dn_kv_int(&a->kv, "pop3.leave", 1);
  p->days = dn_kv_int(&a->kv, "pop3.days", 0);
  p->whole = dn_kv_int(&a->kv, "pop3.whole", 0);
  dn_buf_init(&p->line);
  dn_buf_init(&p->ml);
  dn_buf_init(&p->cred);
  *out = p;
  return DN_OK;
}

void dn_pop3_free(DnPop3 *p)
{
  if (!p) return;
  if (p->c) dn_conn_close(p->c);
  dn_buf_free(&p->line);
  dn_buf_free(&p->ml);
  if (p->cred.p) memset(p->cred.p, 0, p->cred.cap);
  dn_buf_free(&p->cred);
  dn_free(p->m);
  dn_free(p->seen);
  if (p->rules_loaded) dn_rules_free(&p->rules);
  dn_free(p);
}

const char *dn_pop3_error(const DnPop3 *p) { return p->err; }
const char *dn_pop3_progress(const DnPop3 *p, u32 *done, u32 *total) { if (done) *done = p->done; if (total) *total = p->total; return p->what; }
int dn_pop3_new_mail(const DnPop3 *p) { return p->newmail; }
int dn_pop3_deleted(const DnPop3 *p) { return p->deleted; }
u32 dn_pop3_last_id(const DnPop3 *p) { return p->last_id; }

/* ---- the UIDL list on disk */
static char *seen_path(DnPop3 *p)
{
  char name[32];
  snprintf(name, sizeof name, "pop%u.uidl", p->acc);
  return dn_store_path(p->st, name);
}

static int cmp_seen(const void *a, const void *b) { return strcmp(((const Seen *)a)->uidl, ((const Seen *)b)->uidl); }

static int seen_load(DnPop3 *p)
{
  char *path = seen_path(p), line[128];
  FILE *fp;
  if (!path) return DN_ENOMEM;
  fp = fopen(path, "r");
  dn_free(path);
  p->nseen = 0;
  if (!fp) return DN_OK;
  while (fgets(line, sizeof line, fp) && p->nseen < MAX_MSGS) {
    unsigned long t;
    char u[80];
    if (sscanf(line, "%lu %71s", &t, u) != 2) continue;
    if (p->nseen == p->seencap) {
      int cap = p->seencap ? p->seencap * 2 : 64;
      Seen *n = (Seen *)dn_realloc(p->seen, (size_t)cap * sizeof *n);
      if (!n) { fclose(fp); return DN_ENOMEM; }
      p->seen = n;
      p->seencap = cap;
    }
    p->seen[p->nseen].t = (DnTime)t;
    dn_strlcpy(p->seen[p->nseen].uidl, u, sizeof p->seen[0].uidl);
    p->nseen++;
  }
  fclose(fp);
  if (p->nseen > 1) qsort(p->seen, (size_t)p->nseen, sizeof *p->seen, cmp_seen);
  return DN_OK;
}

static Seen *seen_find(DnPop3 *p, const char *uidl)
{
  Seen key;
  if (!p->nseen) return NULL;
  dn_strlcpy(key.uidl, uidl, sizeof key.uidl);
  return (Seen *)bsearch(&key, p->seen, (size_t)p->nseen, sizeof *p->seen, cmp_seen);
}

/* written with what is still on the server only */
static int seen_save(DnPop3 *p)
{
  char *path = seen_path(p), *tmp;
  FILE *fp;
  u32 i;
  int r = DN_OK;
  if (!path) return DN_ENOMEM;
  if (!(tmp = (char *)dn_alloc(strlen(path) + 5))) { dn_free(path); return DN_ENOMEM; }
  sprintf(tmp, "%s.new", path);
  if (!(fp = fopen(tmp, "w"))) { dn_free(tmp); dn_free(path); return DN_EIO; }
  for (i = 0; i < p->n; i++) {
    Seen *s;
    if (p->m[i].state == 2 || !p->m[i].uidl[0] || !(s = seen_find(p, p->m[i].uidl))) continue;
    fprintf(fp, "%lu %s\n", (unsigned long)s->t, s->uidl);
  }
  if (fclose(fp)) r = DN_EIO;
  if (!r) { remove(path); if (rename(tmp, path)) r = DN_EIO; }
  dn_free(tmp);
  dn_free(path);
  return r;
}

static int seen_add(DnPop3 *p, const char *uidl, DnTime t)
{
  int at;
  if (seen_find(p, uidl)) return DN_OK;
  if (p->nseen == p->seencap) {
    int cap = p->seencap ? p->seencap * 2 : 64;
    Seen *n = (Seen *)dn_realloc(p->seen, (size_t)cap * sizeof *n);
    if (!n) return DN_ENOMEM;
    p->seen = n;
    p->seencap = cap;
  }
  for (at = p->nseen; at > 0 && strcmp(p->seen[at - 1].uidl, uidl) > 0; at--) ;
  memmove(p->seen + at + 1, p->seen + at, (size_t)(p->nseen - at) * sizeof *p->seen);
  p->seen[at].t = t;
  dn_strlcpy(p->seen[at].uidl, uidl, sizeof p->seen[at].uidl);
  p->nseen++;
  return DN_OK;
}

/* ---- the dialogue */
static int send_cmd(DnPop3 *p, const char *s)
{
  int r = dn_conn_puts(p->c, s);
  if (!r) r = dn_conn_puts(p->c, "\r\n");
  return r;
}

/* the status line: +OK or -ERR */
static int status(DnPop3 *p, int t)
{
  int r = dn_conn_flush(p->c, t);
  if (r && r != DN_EAGAIN) return fail(p, r, NULL);
  r = dn_conn_line(p->c, &p->line, 4096, t);
  if (r) return r == DN_EAGAIN ? r : fail(p, r, r == DN_ELIMIT ? "a reply was too long" : NULL);
  if (dn_casestarts(dn_buf_str(&p->line), "+OK")) { p->ok = 1; return DN_OK; }
  if (dn_casestarts(dn_buf_str(&p->line), "-ERR")) { p->ok = 0; return DN_OK; }
  if (p->line.n && p->line.p[0] == '+') { p->ok = 2; return DN_OK; }     /* a SASL challenge "+ ..." */
  return fail(p, DN_EPROTO, "the server's reply is not POP3");
}

/* the lines of a multi-line answer, into p->ml */
static int multi(DnPop3 *p, int t)
{
  if (p->ml_done) { dn_buf_clear(&p->ml); p->ml_done = 0; }
  for (;;) {
    int r = dn_conn_line(p->c, &p->line, MAX_LINE, t);
    if (r) return r == DN_EAGAIN ? r : fail(p, r, r == DN_ELIMIT ? "a line was too long" : NULL);
    if (dn_pop3_unstuff(p->line.p ? p->line.p : "", p->line.n, &p->ml)) { p->ml_done = 1; return p->ml.oom ? DN_ENOMEM : DN_OK; }
    if (p->ml.oom) return DN_ENOMEM;
    if (p->ml.n > MAX_MSG) return fail(p, DN_ELIMIT, "a message was too big");
  }
}

#define WAIT_STATUS(lc) PT_CALL(lc, r, status(p, t)); if (r) return r
#define WAIT_MULTI(lc) PT_CALL(lc, r, multi(p, t)); if (r) return r

static void caps_parse(DnPop3 *p)
{
  const char *s = dn_buf_str(&p->ml);
  p->caps = 0;
  while (*s) {
    const char *e = strstr(s, "\r\n");
    size_t len = e ? (size_t)(e - s) : strlen(s);
    if (len >= 4 && !dn_ncasecmp(s, "STLS", 4)) p->caps |= PC_STLS;
    else if (len >= 4 && !dn_ncasecmp(s, "UIDL", 4)) p->caps |= PC_UIDL;
    else if (len >= 3 && !dn_ncasecmp(s, "TOP", 3)) p->caps |= PC_TOP;
    else if (len >= 4 && !dn_ncasecmp(s, "USER", 4)) p->caps |= PC_USER;
    else if (len >= 4 && !dn_ncasecmp(s, "SASL", 4)) {
      const char *q = s + 4, *end = s + len;
      while (q < end) {
        const char *w;
        while (q < end && *q == ' ') q++;
        w = q;
        while (q < end && *q != ' ') q++;
        if (q - w == 5 && !dn_ncasecmp(w, "PLAIN", 5)) p->caps |= PC_SASL_PLAIN;
        if (q - w == 7 && !dn_ncasecmp(w, "XOAUTH2", 7)) p->caps |= PC_SASL_XOAUTH2;
      }
    }
    s += len + (e ? 2 : 0);
  }
}

static DnTime now_of(DnPop3 *p) { return p->o.now ? p->o.now() : 0; }

/* a message that came down into the Inbox (and through the rules) */
static int store_msg(DnPop3 *p, int partial)
{
  DnFolder *in = dn_folder_of_kind(p->st, p->acc, FK_INBOX);
  DnMsg t;
  u32 id;
  int r;
  if (!in) return DN_ENOTFOUND;
  memset(&t, 0, sizeof t);
  t.flags = partial ? MF_PARTIAL : 0;
  t.received = now_of(p);
  t.srvid = p->m[p->i].uidl;
  if ((r = dn_msg_add_ex(p->st, in, p->ml.p ? p->ml.p : "", p->ml.n, &t, &id))) return r;
  p->newmail++;
  if (!p->o.no_rules) {
    if (!p->rules_loaded && dn_rules_load(p->st, &p->rules) == DN_OK) p->rules_loaded = 1;
    if (p->rules_loaded && p->rules.n) {
      DnRuleResult res;
      dn_rules_apply(p->st, &p->rules, in, id, NULL, &res);
    }
  }
  return p->m[p->i].uidl[0] ? seen_add(p, p->m[p->i].uidl, t.received) : DN_OK;
}

static int session(DnPop3 *p, int t)
{
  int r;
  PT_BEGIN(p->lc);
  p->err[0] = 0;
  p->newmail = p->deleted = 0;
  dn_strlcpy(p->what, "Inbox", sizeof p->what);
  if ((r = dn_server_connect(p->net, &p->sv, &p->c))) return fail(p, r, NULL);
  PT_CALL(p->lc, r, dn_conn_ready(p->c, t));
  if (r) return fail(p, r, NULL);
  WAIT_STATUS(p->lc);
  if (p->ok != 1) return fail(p, DN_EPROTO, "the server refused the connection");
  {
    const char *g = dn_buf_str(&p->line), *a = strchr(g, '<'), *b = a ? strchr(a, '>') : NULL;
    p->stamp[0] = 0;
    if (a && b && (size_t)(b - a + 1) < sizeof p->stamp && memchr(a, '@', (size_t)(b - a))) { memcpy(p->stamp, a, (size_t)(b - a + 1)); p->stamp[b - a + 1] = 0; }
  }
  if ((r = send_cmd(p, "CAPA"))) return fail(p, r, NULL);
  WAIT_STATUS(p->lc);
  if (p->ok == 1) { WAIT_MULTI(p->lc); caps_parse(p); }
  if (p->sv.tls == DN_TLS_STARTTLS && !p->c->tls) {
    if ((r = send_cmd(p, "STLS"))) return fail(p, r, NULL);
    WAIT_STATUS(p->lc);
    if (p->ok != 1) return fail(p, DN_ETLS, "the server does not offer STLS, so the connection would not be secure");
    PT_CALL(p->lc, r, dn_conn_starttls(p->c, t));
    if (r) return fail(p, r, NULL);
    if ((r = send_cmd(p, "CAPA"))) return fail(p, r, NULL);
    WAIT_STATUS(p->lc);
    if (p->ok == 1) { WAIT_MULTI(p->lc); caps_parse(p); }
  }
  if (!p->c->tls) return fail(p, DN_ETLS, "the connection is not encrypted (Dispatch sends no password in the clear)");
  /* logging in */
  {
    const char *user = dn_auth_user(p->auth, &p->sv, dn_account_get(p->st, p->acc));
    const char *pass = p->auth && p->auth->pass ? p->auth->pass : "";
    int mech = p->auth && p->auth->mech ? p->auth->mech : p->sv.mech;
    if (p->auth && p->auth->token) mech = DN_AUTH_XOAUTH2;
    if (mech == DN_AUTH_APOP && !p->stamp[0]) return fail(p, DN_EPROTO, "the server does not offer APOP");
    if (mech == DN_AUTH_AUTO) mech = (p->caps & PC_SASL_PLAIN) && !(p->caps & PC_USER) ? DN_AUTH_PLAIN : DN_AUTH_USER;
    if (mech == DN_AUTH_LOGIN) mech = DN_AUTH_USER;
    dn_buf_clear(&p->cred);
    p->mech = mech;
    if (mech == DN_AUTH_APOP) {
      char hex[33];
      dn_apop_digest(p->stamp, strlen(p->stamp), pass, hex);
      dn_buf_printf(&p->cred, "APOP %s %s", user, hex);
    } else if (mech == DN_AUTH_XOAUTH2) {
      dn_buf_adds(&p->cred, "AUTH XOAUTH2 ");
      if ((r = dn_sasl_xoauth2(user, p->auth->token, &p->cred))) return r;
    } else if (mech == DN_AUTH_PLAIN) {
      dn_buf_adds(&p->cred, "AUTH PLAIN ");
      if ((r = dn_sasl_plain(user, pass, &p->cred))) return r;
    } else dn_buf_printf(&p->cred, "USER %s", user);
    if (p->cred.oom || (r = send_cmd(p, p->cred.p))) return DN_ENOMEM;
    memset(p->cred.p, 0, p->cred.cap);
  }
  WAIT_STATUS(p->lc);
  if (p->ok == 2) {                      /* XOAUTH2's error challenge: an empty answer ends it */
    if ((r = send_cmd(p, ""))) return fail(p, r, NULL);
    WAIT_STATUS(p->lc);
  }
  if (p->ok == 1 && p->mech == DN_AUTH_USER) {
    dn_buf_clear(&p->cred);
    dn_buf_adds(&p->cred, "PASS ");
    dn_buf_adds(&p->cred, p->auth && p->auth->pass ? p->auth->pass : "");
    if (p->cred.oom || (r = send_cmd(p, p->cred.p))) return DN_ENOMEM;
    memset(p->cred.p, 0, p->cred.cap);
    WAIT_STATUS(p->lc);
  }
  if (p->ok != 1) { snprintf(p->err, sizeof p->err, "%s did not accept the user name or password: %.300s", p->sv.host, dn_buf_str(&p->line)); return DN_EPROTO; }
  /* what is there */
  if ((r = send_cmd(p, "UIDL"))) return fail(p, r, NULL);
  WAIT_STATUS(p->lc);
  p->have_uidl = p->ok == 1;
  if (p->ok != 1) {
    if (p->leave) return fail(p, DN_EPROTO, "the server can't tell its messages apart (no UIDL), so mail can't be left on it");
    if ((r = send_cmd(p, "LIST"))) return fail(p, r, NULL);
    WAIT_STATUS(p->lc);
    if (p->ok != 1) return fail(p, DN_EPROTO, "the server would not list its messages");
  }
  WAIT_MULTI(p->lc);
  {
    const char *s = dn_buf_str(&p->ml);
    dn_free(p->m);
    p->m = NULL;
    p->n = 0;
    while (*s) {
      const char *e = strstr(s, "\r\n");
      size_t len = e ? (size_t)(e - s) : strlen(s);
      unsigned long k;
      char u[80];
      u[0] = 0;
      if (sscanf(s, "%lu %71s", &k, u) >= 1 && k >= 1 && k <= MAX_MSGS) {
        if (k > p->n) {
          PMsg *nm = (PMsg *)dn_realloc(p->m, (size_t)k * sizeof *nm);
          if (!nm) return DN_ENOMEM;
          memset(nm + p->n, 0, (size_t)(k - p->n) * sizeof *nm);
          p->m = nm;
          p->n = (u32)k;
        }
        if (p->have_uidl) dn_strlcpy(p->m[k - 1].uidl, u, sizeof p->m[0].uidl);
        else p->m[k - 1].size = (u32)strtoul(u, NULL, 10);
      }
      s += len + (e ? 2 : 0);
    }
  }
  if (p->whole > 0) {
    if ((r = send_cmd(p, "LIST"))) return fail(p, r, NULL);
    WAIT_STATUS(p->lc);
    if (p->ok == 1) {
      WAIT_MULTI(p->lc);
      {
        const char *s = dn_buf_str(&p->ml);
        while (*s) {
          const char *e = strstr(s, "\r\n");
          size_t len = e ? (size_t)(e - s) : strlen(s);
          unsigned long k, sz;
          if (sscanf(s, "%lu %lu", &k, &sz) == 2 && k >= 1 && k <= p->n) p->m[k - 1].size = (u32)(sz > 0xFFFFFFFFul ? 0xFFFFFFFFul : sz);
          s += len + (e ? 2 : 0);
        }
      }
    }
  }
  if ((r = seen_load(p))) return fail(p, r, NULL);
  {
    u32 k;
    p->total = 0;
    for (k = 0; k < p->n; k++) if (p->m[k].uidl[0] && seen_find(p, p->m[k].uidl)) p->m[k].state = 1; else if (p->m[k].uidl[0] || !p->leave) p->total++;
  }
  p->done = 0;
  for (p->i = 0; p->i < p->n; p->i++) {
    if (!p->m[p->i].uidl[0] && p->leave) continue;
    if (p->m[p->i].state == 1) {
      /* here before: bring it down whole if asked, delete it there if its time has come */
      Seen *s;
      DnTime now;
      if (p->o.fetch_id) {
        DnFolder *in = dn_folder_of_kind(p->st, p->acc, FK_INBOX);
        DnMsg *m = in && !dn_folder_load(p->st, in) ? dn_msg_get(in, p->o.fetch_id) : NULL;
        if (m && !strcmp(m->srvid, p->m[p->i].uidl)) {
          char b[40];
          sprintf(b, "RETR %lu", (unsigned long)p->i + 1);
          if ((r = send_cmd(p, b))) return fail(p, r, NULL);
          WAIT_STATUS(p->lc);
          if (p->ok == 1) {
            WAIT_MULTI(p->lc);
            in = dn_folder_of_kind(p->st, p->acc, FK_INBOX);
            if (in && dn_msg_get(in, p->o.fetch_id)) dn_msg_replace(p->st, in, p->o.fetch_id, p->ml.p ? p->ml.p : "", p->ml.n, &p->last_id);
          }
        }
      }
      s = seen_find(p, p->m[p->i].uidl);
      now = now_of(p);
      if (!p->leave || (p->days > 0 && s && now && s->t && now > s->t && now - s->t > (DnTime)p->days * 86400u)) {
        char b[40];
        sprintf(b, "DELE %lu", (unsigned long)p->i + 1);
        if ((r = send_cmd(p, b))) return fail(p, r, NULL);
        WAIT_STATUS(p->lc);
        if (p->ok == 1) { p->m[p->i].state = 2; p->deleted++; }
      }
      continue;
    }
    {
      char b[40];
      int partial = p->whole > 0 && p->m[p->i].size > (u32)p->whole && p->leave;
      if (partial) sprintf(b, "TOP %lu 0", (unsigned long)p->i + 1);
      else sprintf(b, "RETR %lu", (unsigned long)p->i + 1);
      p->m[p->i].state = partial ? 3 : 0;
      if ((r = send_cmd(p, b))) return fail(p, r, NULL);
    }
    WAIT_STATUS(p->lc);
    if (p->ok != 1) continue;                      /* gone meanwhile */
    WAIT_MULTI(p->lc);
    if ((r = store_msg(p, p->m[p->i].state == 3))) return fail(p, r, NULL);
    p->done++;
    if (!p->leave) {
      char b[40];
      sprintf(b, "DELE %lu", (unsigned long)p->i + 1);
      if ((r = send_cmd(p, b))) return fail(p, r, NULL);
      WAIT_STATUS(p->lc);
      if (p->ok == 1) { p->m[p->i].state = 2; p->deleted++; }
    }
  }
  if ((r = send_cmd(p, "QUIT"))) return fail(p, r, NULL);
  WAIT_STATUS(p->lc);
  if (p->ok != 1) return fail(p, DN_EPROTO, "the server did not close the session properly (messages marked for deletion stay)");
  dn_conn_close(p->c);
  p->c = NULL;
  if ((r = seen_save(p))) return fail(p, r, "the list of messages fetched could not be written");
  dn_store_save(p->st);
  PT_END(p->lc);
  return DN_OK;
}

int dn_pop3_step(DnPop3 *p, int timeout_ms)
{
  int r = session(p, timeout_ms);
  if (r != DN_OK && r != DN_EAGAIN) {
    if (!p->err[0]) snprintf(p->err, sizeof p->err, "%s: %s", p->sv.host, dn_strerror(r));
    if (p->c) { dn_conn_close(p->c); p->c = NULL; }
    /* what came down is remembered even when the session broke (the server keeps it: no QUIT) */
    if (p->n) { u32 k; for (k = 0; k < p->n; k++) if (p->m[k].state == 2) p->m[k].state = 1; seen_save(p); }
    p->lc = 0;
    dn_store_save(p->st);
  }
  return r;
}
