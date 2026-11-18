/* smtp.c - the SMTP client and the Outbox (smtp.h), a protothread like imap.c
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "smtp.h"
#include "datetime.h"
#include "pt.h"
#include "header.h"
#include "imap.h"

#define MAX_MSGS 1000
#define MAX_RCPT 1000

typedef struct {
  char *from;
  char **rcpt; int nrcpt;
  char *raw; size_t n;
  u32 outbox_id;              /* its id in the Outbox, 0 if not from there */
  int state;                  /* 1 sent, -1 refused */
  char text[400];
} SMsg;

struct DnSmtp {
  DnStore *st;
  u32 acc;
  DnNet *net;
  const DnAuth *auth;
  DnSmtpOpts o;
  DnServer sv;
  DnConn *c;
  int lc, mlc, alc;
  u32 caps, maxsize;
  char err[640];
  DnBuf line, reply;
  int code, nlines, rr_done;
  SMsg *m; int nm, cur, ri, accepted, pipelined;
  DnBuf data, cred;
};

/* ---------------------------------------------------------------- pieces */

int dn_smtp_envelope(const char *raw, size_t n, DnBuf *from, DnAddrList *rcpt)
{
  DnFields f;
  size_t body;
  int r, i;
  static const char *const names[] = { "To", "Cc", "Bcc" };
  if ((r = dn_fields_parse(raw, n, &f, &body))) return r;
  {
    char *v = dn_field_raw(&f, "From");
    DnAddrList l = { NULL, 0 };
    if (v) {
      dn_addr_parse(v, strlen(v), &l);
      if (l.n && l.a[0].addr[0]) dn_buf_adds(from, l.a[0].addr);
      dn_addrlist_free(&l);
      dn_free(v);
    }
  }
  for (i = 0; i < 3; i++) {
    int nth;
    const DnField *fd;
    for (nth = 0; (fd = dn_field_find(&f, names[i], nth)) != NULL; nth++) {
      char *v = dn_unfold(fd->value, fd->vlen);
      DnAddrList l = { NULL, 0 };
      int k, j;
      if (!v) { r = DN_ENOMEM; break; }
      dn_addr_parse(v, strlen(v), &l);
      for (k = 0; k < l.n; k++) {
        int dup = 0;
        if (!l.a[k].addr[0] || !strchr(l.a[k].addr, '@')) continue;
        for (j = 0; j < rcpt->n; j++) if (dn_addr_same(rcpt->a[j].addr, l.a[k].addr)) dup = 1;
        if (!dup && rcpt->n < MAX_RCPT && dn_addrlist_add(rcpt, "", l.a[k].addr)) r = DN_ENOMEM;
      }
      dn_addrlist_free(&l);
      dn_free(v);
    }
  }
  dn_fields_free(&f);
  if (from->oom) return DN_ENOMEM;
  return r;
}

int dn_smtp_strip_bcc(const char *raw, size_t n, DnBuf *out)
{
  size_t i = 0;
  int skipping = 0;
  while (i < n) {
    size_t s = i, e;
    while (i < n && raw[i] != '\n') i++;
    e = i < n ? i + 1 : i;
    i = e;
    if (e - s <= 2 && (raw[s] == '\n' || raw[s] == '\r')) { dn_buf_add(out, raw + s, n - s); break; }   /* the body */
    if (raw[s] == ' ' || raw[s] == '\t') { if (!skipping) dn_buf_add(out, raw + s, e - s); continue; }
    skipping = (e - s >= 4 && !dn_ncasecmp(raw + s, "Bcc:", 4)) || (e - s >= 22 && !dn_ncasecmp(raw + s, "X-Dispatch-Send-After:", 22));
    if (!skipping) dn_buf_add(out, raw + s, e - s);
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

int dn_smtp_dotstuff(const char *raw, size_t n, DnBuf *out)
{
  size_t i = 0;
  while (i < n) {
    size_t s = i, e;
    while (i < n && raw[i] != '\n') i++;
    e = i;
    if (e > s && raw[e - 1] == '\r') e--;
    if (raw[s] == '.' && s < n) dn_buf_addc(out, '.');
    dn_buf_add(out, raw + s, e - s);
    dn_buf_adds(out, "\r\n");
    if (i < n) i++;
  }
  dn_buf_adds(out, ".\r\n");
  return out->oom ? DN_ENOMEM : DN_OK;
}

int dn_outbox_add(DnStore *st, u32 account, DnCompose *c, u32 *id)
{
  DnFolder *ob = dn_folder_of_kind(st, account, FK_OUTBOX);
  DnBuf b;
  int r;
  if (!ob) return DN_ENOTFOUND;
  dn_buf_init(&b);
  if ((r = dn_compose_build(c, 1, &b)) == DN_OK) r = dn_msg_add(st, ob, b.p, b.n, MF_READ, c->date, id);
  dn_buf_free(&b);
  return r;
}

/* ---------------------------------------------------------------- the session */

static int fail(DnSmtp *sm, int r, const char *what)
{
  if (sm->c && sm->c->err[0] && r != DN_EPROTO) snprintf(sm->err, sizeof sm->err, "%s", sm->c->err);
  else snprintf(sm->err, sizeof sm->err, "%s: %s", sm->sv.host, what ? what : dn_strerror(r));
  return r < 0 ? r : DN_EPROTO;
}

int dn_smtp_new(DnStore *st, u32 account, DnNet *net, const DnAuth *auth, const DnSmtpOpts *o, DnSmtp **out)
{
  DnSmtp *sm;
  DnAccount *a = dn_account_get(st, account);
  int r;
  *out = NULL;
  if (!a) return DN_EINVAL;
  if (!(sm = (DnSmtp *)dn_calloc(1, sizeof *sm))) return DN_ENOMEM;
  sm->st = st;
  sm->acc = account;
  sm->net = net;
  sm->auth = auth;
  if (o) sm->o = *o;
  if ((r = dn_server_of(a, "smtp", &sm->sv))) { dn_free(sm); return r; }
  sm->sv.ca_file = sm->o.ca_file;
  dn_buf_init(&sm->line);
  dn_buf_init(&sm->reply);
  dn_buf_init(&sm->data);
  dn_buf_init(&sm->cred);
  *out = sm;
  return DN_OK;
}

static void msg_free(SMsg *m)
{
  int i;
  dn_free(m->from);
  for (i = 0; i < m->nrcpt; i++) dn_free(m->rcpt[i]);
  dn_free(m->rcpt);
  dn_free(m->raw);
}

void dn_smtp_free(DnSmtp *sm)
{
  int i;
  if (!sm) return;
  if (sm->c) dn_conn_close(sm->c);
  for (i = 0; i < sm->nm; i++) msg_free(&sm->m[i]);
  dn_free(sm->m);
  dn_buf_free(&sm->line);
  dn_buf_free(&sm->reply);
  dn_buf_free(&sm->data);
  if (sm->cred.p) memset(sm->cred.p, 0, sm->cred.cap);
  dn_buf_free(&sm->cred);
  dn_free(sm);
}

static int add_msg(DnSmtp *sm, const char *from, const char *const *rcpt, int nrcpt, const char *raw, size_t n, u32 obid)
{
  SMsg m, *nm;
  int i;
  if (sm->nm >= MAX_MSGS) return DN_ELIMIT;
  if (nrcpt <= 0 || nrcpt > MAX_RCPT) return DN_EINVAL;
  memset(&m, 0, sizeof m);
  m.outbox_id = obid;
  if (!(m.from = dn_strdup(from ? from : "")) || !(m.rcpt = (char **)dn_calloc((size_t)nrcpt, sizeof *m.rcpt)) || !(m.raw = (char *)dn_alloc(n + 1))) { msg_free(&m); return DN_ENOMEM; }
  for (i = 0; i < nrcpt; i++) { if (!(m.rcpt[i] = dn_strdup(rcpt[i]))) { msg_free(&m); return DN_ENOMEM; } m.nrcpt++; }
  memcpy(m.raw, raw, n);
  m.raw[n] = 0;
  m.n = n;
  if (!(nm = (SMsg *)dn_realloc(sm->m, (size_t)(sm->nm + 1) * sizeof *nm))) { msg_free(&m); return DN_ENOMEM; }
  sm->m = nm;
  sm->m[sm->nm++] = m;
  return DN_OK;
}

int dn_smtp_queue(DnSmtp *sm, const char *from, const char *const *rcpt, int nrcpt, const char *raw, size_t n)
{
  return add_msg(sm, from, rcpt, nrcpt, raw, n, 0);
}

DnTime dn_outbox_send_after(const char *raw, size_t n)
{
  size_t i = 0;
  while (i < n) {
    size_t s = i, e;
    while (i < n && raw[i] != '\n') i++;
    e = i;
    if (i < n) i++;
    if (e - s <= 1 && (e == s || raw[s] == '\r')) break;                /* the body */
    if (e - s > 22 && !dn_ncasecmp(raw + s, "X-Dispatch-Send-After:", 22)) {
      char v[48];
      size_t k = s + 22, l = 0;
      DnTime t = 0;
      while (k < e && (raw[k] == ' ' || raw[k] == '\t')) k++;
      while (k < e && raw[k] != '\r' && l + 1 < sizeof v) v[l++] = raw[k++];
      v[l] = 0;
      return dn_date_iso_parse(v, &t) ? 0 : t;
    }
  }
  return 0;
}
int dn_outbox_released(DnStore *st, u32 account, DnTime from, DnTime to)
{
  int a, i, n = 0;
  for (a = 0; a < st->nacc; a++) {
    DnFolder *ob;
    if (account && st->acc[a]->id != account) continue;
    if (!(ob = dn_folder_of_kind(st, st->acc[a]->id, FK_OUTBOX)) || dn_folder_load(st, ob)) continue;
    for (i = 0; i < ob->nmsg; i++) {
      DnBuf raw;
      DnTime t;
      if (ob->msg[i].flags & MF_GONE) continue;
      dn_buf_init(&raw);
      if (!dn_msg_read(st, ob, ob->msg[i].id, &raw) && (t = dn_outbox_send_after(raw.p, raw.n)) && t > from && t <= to) n++;
      dn_buf_free(&raw);
    }
  }
  return n;
}
int dn_smtp_queue_outbox(DnSmtp *sm)
{
  DnFolder *ob = dn_folder_of_kind(sm->st, sm->acc, FK_OUTBOX);
  int i, r, queued = 0;
  if (!ob) return 0;
  if ((r = dn_folder_load(sm->st, ob))) return r;
  for (i = 0; i < ob->nmsg; i++) {
    DnBuf raw, from, sendable;
    DnAddrList rc = { NULL, 0 };
    const char **list = NULL;
    int k, already = 0;
    for (k = 0; k < sm->nm; k++) if (sm->m[k].outbox_id == ob->msg[i].id) already = 1;
    if (already) continue;
    dn_buf_init(&raw);
    dn_buf_init(&from);
    dn_buf_init(&sendable);
    r = dn_msg_read(sm->st, ob, ob->msg[i].id, &raw);
    if (!r && sm->o.now) {
      /* Delay Delivery: held until its time */
      DnTime t = dn_outbox_send_after(raw.p, raw.n);
      if (t && t > sm->o.now()) { dn_buf_free(&raw); dn_buf_free(&from); dn_buf_free(&sendable); continue; }
    }
    if (!r) r = dn_smtp_envelope(raw.p, raw.n, &from, &rc);
    if (!r) r = dn_smtp_strip_bcc(raw.p, raw.n, &sendable);
    if (!r && rc.n && (list = (const char **)dn_alloc((size_t)rc.n * sizeof *list)) != NULL) {
      for (k = 0; k < rc.n; k++) list[k] = rc.a[k].addr;
      if (!from.n) { DnAccount *a = dn_account_get(sm->st, sm->acc); if (a && a->address) dn_buf_adds(&from, a->address); }
      r = add_msg(sm, dn_buf_str(&from), list, rc.n, sendable.p ? sendable.p : "", sendable.n, ob->msg[i].id);
      if (!r) queued++;
    } else if (!r && !rc.n) r = DN_OK;     /* nobody to send it to: it stays */
    else if (!r) r = DN_ENOMEM;
    dn_free(list);
    dn_addrlist_free(&rc);
    dn_buf_free(&raw);
    dn_buf_free(&from);
    dn_buf_free(&sendable);
    if (r) return r;
  }
  return queued;
}

const char *dn_smtp_error(const DnSmtp *sm) { return sm->err; }
u32 dn_smtp_caps(const DnSmtp *sm) { return sm->caps; }
u32 dn_smtp_max_size(const DnSmtp *sm) { return sm->maxsize; }
int dn_smtp_count(const DnSmtp *sm) { return sm->nm; }
int dn_smtp_result(const DnSmtp *sm, int i, const char **text)
{
  if (i < 0 || i >= sm->nm) return 0;
  if (text) *text = sm->m[i].text;
  return sm->m[i].state;
}

/* one reply (all its lines): DN_OK with sm->code, DN_EAGAIN, or an error */
static int read_reply(DnSmtp *sm, int t)
{
  int fr = dn_conn_flush(sm->c, t);
  if (fr && fr != DN_EAGAIN) return fail(sm, fr, NULL);
  if (sm->rr_done) { dn_buf_clear(&sm->reply); sm->nlines = 0; sm->code = 0; sm->rr_done = 0; }
  for (;;) {
    const char *l;
    int code, r = dn_conn_line(sm->c, &sm->line, 4096, t);
    if (r == DN_EAGAIN) return r;
    if (r) return fail(sm, r, r == DN_ELIMIT ? "a reply was too long" : NULL);
    l = dn_buf_str(&sm->line);
    if (sm->line.n < 3 || l[0] < '2' || l[0] > '5' || l[1] < '0' || l[1] > '9' || l[2] < '0' || l[2] > '9' ||
        (sm->line.n > 3 && l[3] != ' ' && l[3] != '-'))
      return fail(sm, DN_EPROTO, "the server's reply is not SMTP");
    code = (l[0] - '0') * 100 + (l[1] - '0') * 10 + (l[2] - '0');
    if (sm->nlines && code != sm->code) return fail(sm, DN_EPROTO, "the server's reply changed its code midway");
    sm->code = code;
    if (sm->nlines++ > 200 || sm->reply.n > 64 * 1024) return fail(sm, DN_ELIMIT, "a reply was too long");
    if (sm->reply.n) dn_buf_addc(&sm->reply, '\n');
    dn_buf_add(&sm->reply, l, sm->line.n);
    if (sm->reply.oom) return DN_ENOMEM;
    if (sm->line.n == 3 || l[3] == ' ') { sm->rr_done = 1; return DN_OK; }
  }
}

static void ehlo_parse(DnSmtp *sm)
{
  const char *p = dn_buf_str(&sm->reply);
  int first = 1;
  sm->caps = 0;
  sm->maxsize = 0;
  while (*p) {
    const char *e = strchr(p, '\n'), *k = p + 4;
    size_t len = e ? (size_t)(e - p) : strlen(p);
    if (!first && len > 4) {
      if (dn_casestarts(k, "STARTTLS")) sm->caps |= SC_STARTTLS;
      else if (dn_casestarts(k, "8BITMIME")) sm->caps |= SC_8BITMIME;
      else if (dn_casestarts(k, "SMTPUTF8")) sm->caps |= SC_SMTPUTF8;
      else if (dn_casestarts(k, "PIPELINING")) sm->caps |= SC_PIPELINING;
      else if (dn_casestarts(k, "ENHANCEDSTATUSCODES")) sm->caps |= SC_ENHANCED;
      else if (dn_casestarts(k, "DSN") && (len == 7 || k[3] == ' ')) sm->caps |= SC_DSN;
      else if (dn_casestarts(k, "SIZE")) {
        unsigned long v = 0;
        const char *q = k + 4;
        sm->caps |= SC_SIZE;
        while (*q == ' ') q++;
        while (*q >= '0' && *q <= '9' && v < 0x0FFFFFFFul) v = v * 10 + (unsigned long)(*q++ - '0');
        sm->maxsize = (u32)v;
      } else if (dn_casestarts(k, "AUTH") && (k[4] == ' ' || k[4] == '=')) {
        const char *q = k + 5, *end = p + len;
        while (q < end) {
          const char *w = q;
          while (q < end && *q != ' ') q++;
          if (q - w == 5 && !dn_ncasecmp(w, "PLAIN", 5)) sm->caps |= SC_AUTH_PLAIN;
          else if (q - w == 5 && !dn_ncasecmp(w, "LOGIN", 5)) sm->caps |= SC_AUTH_LOGIN;
          else if (q - w == 7 && !dn_ncasecmp(w, "XOAUTH2", 7)) sm->caps |= SC_AUTH_XOAUTH2;
          while (q < end && *q == ' ') q++;
        }
      }
    }
    first = 0;
    p += len + (e ? 1 : 0);
  }
}

static int send_cmd(DnSmtp *sm, const char *s)
{
  int r = dn_conn_puts(sm->c, s);
  if (!r) r = dn_conn_puts(sm->c, "\r\n");
  return r;
}

static int needs_8bit(const char *s, size_t n)
{
  size_t i;
  for (i = 0; i < n; i++) if ((unsigned char)s[i] >= 0x80) return 1;
  return 0;
}

static int is_ascii(const char *s) { for (; *s; s++) if ((unsigned char)*s >= 0x80) return 0; return 1; }

#define WAIT_REPLY(lc) PT_CALL(lc, r, read_reply(sm, t)); if (r) return r

static int do_auth(DnSmtp *sm, int t)
{
  int r;
  PT_BEGIN(sm->alc);
  {
    const char *user = dn_auth_user(sm->auth, &sm->sv, dn_account_get(sm->st, sm->acc));
    const char *pass = sm->auth && sm->auth->pass ? sm->auth->pass : "";
    int mech = sm->auth && sm->auth->mech ? sm->auth->mech : sm->sv.mech;
    if (!sm->auth || (!sm->auth->pass && !sm->auth->token)) PT_EXIT(sm->alc);   /* nothing to log in with */
    if (mech == DN_AUTH_AUTO || mech == DN_AUTH_USER || mech == DN_AUTH_APOP) {
      if (sm->auth->token) mech = DN_AUTH_XOAUTH2;
      else if (sm->caps & SC_AUTH_PLAIN) mech = DN_AUTH_PLAIN;
      else if (sm->caps & SC_AUTH_LOGIN) mech = DN_AUTH_LOGIN;
      else if (!(sm->caps & (SC_AUTH_PLAIN | SC_AUTH_LOGIN | SC_AUTH_XOAUTH2))) PT_EXIT(sm->alc);   /* the server asks for none */
      else return fail(sm, DN_EPROTO, "the server offers no way of logging in that Dispatch knows");
    }
    dn_buf_clear(&sm->cred);
    sm->ri = mech;
    if (mech == DN_AUTH_XOAUTH2) {
      if (!sm->auth->token) return fail(sm, DN_EINVAL, "no OAuth token was given");
      dn_buf_adds(&sm->cred, "AUTH XOAUTH2 ");
      if ((r = dn_sasl_xoauth2(user, sm->auth->token, &sm->cred))) return r;
    } else if (mech == DN_AUTH_PLAIN) {
      dn_buf_adds(&sm->cred, "AUTH PLAIN ");
      if ((r = dn_sasl_plain(user, pass, &sm->cred))) return r;
    } else dn_buf_adds(&sm->cred, "AUTH LOGIN");
    if (sm->cred.oom || (r = send_cmd(sm, sm->cred.p))) return DN_ENOMEM;
    memset(sm->cred.p, 0, sm->cred.cap);
  }
  WAIT_REPLY(sm->alc);
  if (sm->ri == DN_AUTH_LOGIN) {
    if (sm->code != 334) goto refused;
    {
      const char *user = dn_auth_user(sm->auth, &sm->sv, dn_account_get(sm->st, sm->acc));
      dn_buf_clear(&sm->cred);
      if ((r = dn_b64_of(user, &sm->cred)) || (r = send_cmd(sm, sm->cred.p))) return r;
    }
    WAIT_REPLY(sm->alc);
    if (sm->code != 334) goto refused;
    dn_buf_clear(&sm->cred);
    if ((r = dn_b64_of(sm->auth->pass ? sm->auth->pass : "", &sm->cred)) || (r = send_cmd(sm, sm->cred.p))) return r;
    memset(sm->cred.p, 0, sm->cred.cap);
    WAIT_REPLY(sm->alc);
  } else if (sm->code == 334) {             /* XOAUTH2's error, as a challenge: an empty answer ends it */
    if ((r = send_cmd(sm, ""))) return r;
    WAIT_REPLY(sm->alc);
  }
  if (sm->code != 235) goto refused;
  PT_END(sm->alc);
  return DN_OK;
refused:
  snprintf(sm->err, sizeof sm->err, "%s did not accept the user name or password: %.300s", sm->sv.host, dn_buf_str(&sm->reply));
  sm->alc = 0;
  return DN_EPROTO;
}

static void msg_refused(DnSmtp *sm, const char *what)
{
  SMsg *m = &sm->m[sm->cur];
  m->state = -1;
  snprintf(m->text, sizeof m->text, "%s%s", what ? what : "", dn_buf_str(&sm->reply));
}

/* one message, from MAIL to the end of DATA */
static int send_msg(DnSmtp *sm, int t)
{
  int r;
  SMsg *m = &sm->m[sm->cur];
  PT_BEGIN(sm->mlc);
  m = &sm->m[sm->cur];
  if (sm->maxsize && m->n > sm->maxsize) {
    m->state = -1;
    snprintf(m->text, sizeof m->text, "The message is %lu bytes; %.200s takes at most %lu", (unsigned long)m->n, sm->sv.host, (unsigned long)sm->maxsize);
    PT_EXIT(sm->mlc);
  }
  {
    int utf8 = !is_ascii(m->from), i;
    DnBuf c;
    for (i = 0; i < m->nrcpt; i++) if (!is_ascii(m->rcpt[i])) utf8 = 1;
    if (utf8 && !(sm->caps & SC_SMTPUTF8)) {
      m->state = -1;
      snprintf(m->text, sizeof m->text, "An address has letters beyond ASCII and %.200s does not take them (SMTPUTF8)", sm->sv.host);
      PT_EXIT(sm->mlc);
    }
    dn_buf_init(&c);
    dn_buf_printf(&c, "MAIL FROM:<%s>", m->from);
    if (sm->caps & SC_SIZE) dn_buf_printf(&c, " SIZE=%lu", (unsigned long)m->n);
    if ((sm->caps & SC_8BITMIME) && needs_8bit(m->raw, m->n)) dn_buf_adds(&c, " BODY=8BITMIME");
    if (utf8) dn_buf_adds(&c, " SMTPUTF8");
    if (sm->o.dsn && (sm->caps & SC_DSN)) dn_buf_adds(&c, " RET=HDRS");
    r = c.oom ? DN_ENOMEM : send_cmd(sm, c.p);
    sm->pipelined = (sm->caps & SC_PIPELINING) != 0;
    for (i = 0; !r && sm->pipelined && i < m->nrcpt; i++) {
      dn_buf_clear(&c);
      dn_buf_printf(&c, "RCPT TO:<%s>%s", m->rcpt[i], sm->o.dsn && (sm->caps & SC_DSN) ? " NOTIFY=FAILURE,DELAY" : "");
      r = c.oom ? DN_ENOMEM : send_cmd(sm, c.p);
    }
    if (!r && sm->pipelined) r = send_cmd(sm, "DATA");
    dn_buf_free(&c);
    if (r) return fail(sm, r, NULL);
  }
  PT_CALL(sm->mlc, r, dn_conn_flush(sm->c, t));
  if (r) return fail(sm, r, NULL);
  WAIT_REPLY(sm->mlc);
  m = &sm->m[sm->cur];
  sm->accepted = 0;
  if (sm->code != 250) msg_refused(sm, "");
  for (sm->ri = 0; sm->ri < m->nrcpt; sm->ri++) {
    if (!sm->pipelined) {
      if (m->state < 0) break;
      {
        DnBuf c;
        dn_buf_init(&c);
        dn_buf_printf(&c, "RCPT TO:<%s>%s", m->rcpt[sm->ri], sm->o.dsn && (sm->caps & SC_DSN) ? " NOTIFY=FAILURE,DELAY" : "");
        r = c.oom ? DN_ENOMEM : send_cmd(sm, c.p);
        dn_buf_free(&c);
        if (r) return fail(sm, r, NULL);
      }
    }
    WAIT_REPLY(sm->mlc);
    m = &sm->m[sm->cur];
    if (sm->code == 250 || sm->code == 251) sm->accepted++;
    else {
      size_t k = strlen(m->text);
      if (k + 40 < sizeof m->text) snprintf(m->text + k, sizeof m->text - k, "%s%s: %.120s", k ? "; " : "", m->rcpt[sm->ri], dn_buf_str(&sm->reply));
    }
  }
  if (!sm->pipelined && (m->state < 0 || !sm->accepted)) {
    if (!sm->accepted && m->state >= 0) m->state = -1;
    if ((r = send_cmd(sm, "RSET"))) return fail(sm, r, NULL);
    WAIT_REPLY(sm->mlc);
    PT_EXIT(sm->mlc);
  }
  if (!sm->pipelined) { if ((r = send_cmd(sm, "DATA"))) return fail(sm, r, NULL); }
  WAIT_REPLY(sm->mlc);
  m = &sm->m[sm->cur];
  if (sm->code != 354) {
    if (m->state >= 0) { m->state = -1; if (!m->text[0]) msg_refused(sm, ""); }
    if (!sm->accepted || m->state < 0) {
      if ((r = send_cmd(sm, "RSET"))) return fail(sm, r, NULL);
      WAIT_REPLY(sm->mlc);
      PT_EXIT(sm->mlc);
    }
  }
  if (m->state < 0 || !sm->accepted) {
    /* the server said go ahead although nobody was accepted (pipelining): send nothing, end it */
    if ((r = dn_conn_puts(sm->c, ".\r\n"))) return fail(sm, r, NULL);
    if (m->state >= 0) m->state = -1;
    WAIT_REPLY(sm->mlc);
    PT_EXIT(sm->mlc);
  }
  dn_buf_clear(&sm->data);
  if ((r = dn_smtp_dotstuff(m->raw, m->n, &sm->data)) || (r = dn_conn_write(sm->c, sm->data.p, sm->data.n))) return fail(sm, r, NULL);
  dn_buf_free(&sm->data);
  PT_CALL(sm->mlc, r, dn_conn_flush(sm->c, t));
  if (r) return fail(sm, r, NULL);
  WAIT_REPLY(sm->mlc);
  m = &sm->m[sm->cur];
  if (sm->code == 250) {
    size_t k = strlen(m->text);
    m->state = 1;
    if (k) { if (k + 30 < sizeof m->text) strcat(m->text, " (the others were sent)"); }
    else dn_strlcpy(m->text, dn_buf_str(&sm->reply), sizeof m->text);
  } else msg_refused(sm, "");
  PT_END(sm->mlc);
  return DN_OK;
}

/* a message sent from the Outbox goes to Sent Items (and up to the server's Sent folder) */
static void file_sent(DnSmtp *sm, SMsg *m)
{
  DnFolder *ob = dn_folder_of_kind(sm->st, sm->acc, FK_OUTBOX), *sent = dn_folder_of_kind(sm->st, sm->acc, FK_SENT);
  u32 nid;
  if (!m->outbox_id || !ob) return;
  if (!sent) { dn_msg_delete(sm->st, ob, m->outbox_id); return; }
  if (dn_msg_move(sm->st, ob, m->outbox_id, sent, &nid)) return;
  dn_msg_set_flags(sm->st, sent, nid, MF_READ, MF_DRAFT);
  /* Gmail files its own copy of what it sends */
  if (!dn_casestr(sm->sv.host, "gmail.com") && !dn_casestr(sm->sv.host, "googlemail.com")) dn_imap_append_later(sm->st, sent, nid);
}

static int session(DnSmtp *sm, int t)
{
  int r;
  PT_BEGIN(sm->lc);
  sm->err[0] = 0;
  sm->rr_done = 1;
  for (sm->cur = 0; sm->cur < sm->nm && sm->m[sm->cur].state; sm->cur++) ;
  if (sm->cur == sm->nm) PT_EXIT(sm->lc);
  if ((r = dn_server_connect(sm->net, &sm->sv, &sm->c))) return fail(sm, r, NULL);
  PT_CALL(sm->lc, r, dn_conn_ready(sm->c, t));
  if (r) return fail(sm, r, NULL);
  WAIT_REPLY(sm->lc);
  if (sm->code != 220) return fail(sm, DN_EPROTO, dn_buf_str(&sm->reply));
  {
    char b[300];
    snprintf(b, sizeof b, "EHLO %s", sm->o.ehlo ? sm->o.ehlo : "dispatch.localhost");
    if ((r = send_cmd(sm, b))) return fail(sm, r, NULL);
  }
  WAIT_REPLY(sm->lc);
  if (sm->code != 250) return fail(sm, DN_EPROTO, "the server refused EHLO");
  ehlo_parse(sm);
  if (sm->sv.tls == DN_TLS_STARTTLS && !sm->c->tls) {
    if (!(sm->caps & SC_STARTTLS)) return fail(sm, DN_ETLS, "the server does not offer STARTTLS, so the connection would not be secure");
    if ((r = send_cmd(sm, "STARTTLS"))) return fail(sm, r, NULL);
    WAIT_REPLY(sm->lc);
    if (sm->code != 220) return fail(sm, DN_ETLS, "the server refused STARTTLS");
    PT_CALL(sm->lc, r, dn_conn_starttls(sm->c, t));
    if (r) return fail(sm, r, NULL);
    {
      char b[300];
      snprintf(b, sizeof b, "EHLO %s", sm->o.ehlo ? sm->o.ehlo : "dispatch.localhost");
      if ((r = send_cmd(sm, b))) return fail(sm, r, NULL);
    }
    WAIT_REPLY(sm->lc);
    if (sm->code != 250) return fail(sm, DN_EPROTO, "the server refused EHLO");
    ehlo_parse(sm);
  }
  if (!sm->c->tls) return fail(sm, DN_ETLS, "the connection is not encrypted (Dispatch sends no password or mail in the clear)");
  PT_CALL(sm->lc, r, do_auth(sm, t));
  if (r) return r;
  for (; sm->cur < sm->nm; sm->cur++) {
    if (sm->m[sm->cur].state) continue;
    PT_CALL(sm->lc, r, send_msg(sm, t));
    if (r) return r;
    if (sm->m[sm->cur].state > 0) file_sent(sm, &sm->m[sm->cur]);
  }
  if ((r = send_cmd(sm, "QUIT"))) return fail(sm, r, NULL);
  PT_CALL(sm->lc, r, read_reply(sm, t));
  dn_conn_close(sm->c);
  sm->c = NULL;
  dn_store_save(sm->st);
  PT_END(sm->lc);
  return DN_OK;
}

int dn_smtp_step(DnSmtp *sm, int timeout_ms)
{
  int r = session(sm, timeout_ms);
  if (r != DN_OK && r != DN_EAGAIN) {
    if (!sm->err[0]) snprintf(sm->err, sizeof sm->err, "%s: %s", sm->sv.host, dn_strerror(r));
    if (sm->c) { dn_conn_close(sm->c); sm->c = NULL; }
    sm->lc = sm->mlc = sm->alc = 0;
    if (sm->cred.p) memset(sm->cred.p, 0, sm->cred.cap);
    dn_store_save(sm->st);
  }
  return r;
}
