/*
 * proto_ui.c - see proto_ui.h: Send/Receive as a list of jobs (per account: SMTP with its Outbox,
 * then IMAP's sync or POP3's download), the current one stepped a few milliseconds at a time from
 * the MUI loop; passwords asked once a session and kept in memory only.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include "proto_ui.h"
#include "net_amiga.h"
#include "../core/auth.h"
#include "../core/imap.h"
#include "../core/pop3.h"
#include "../core/smtp.h"
#include "../core/junk.h"
#include "../core/autoreply.h"
#include "../core/dav.h"
#include "../core/rules.h"
#include "../core/sieve.h"
#include "../core/datetime.h"
#include "cs_util.h"
#include "cs_lang.h"

#define NPASS 16
static struct { u32 acc; int kind; char pass[128]; } pw[NPASS];   /* kind 0 incoming, 1 outgoing, 2 calendars and contacts (own user name) */
static int npw;
static UiPasswordFn ask;
static void *askctx;
static DnTime (*clock_fn)(void);
static int (*tz_fn)(void);
void ui_proto_set_tz(int (*t)(void)) { tz_fn = t; }

enum { J_SMTP, J_IMAP, J_POP3, J_DAV };
#define NJOBS 32
typedef struct { int kind; u32 acc; DnAuth auth; void *s; int started, state; u32 inbox_before; char err[120]; u32 search_folder; char words[204]; } Job;
static Job jobs[NJOBS];
static int njobs, cur, running, cancelled;
static UiSyncResult acc_res;

void ui_proto_init(UiPasswordFn p, void *ctx, DnTime (*now)(void)) { ask = p; askctx = ctx; clock_fn = now; }
static int (*pim_sets)(DnStore *s, DnCalSet **cals, DnPeople **ppl);
void ui_proto_set_pim(int (*sets)(DnStore *s, DnCalSet **cals, DnPeople **ppl)) { pim_sets = sets; }
/* the calendars and contacts server has a user name of its own (else it takes the mail password) */
static int dav_own_user(const DnAccount *a)
{
  const char *du = dn_kv_get(&a->kv, "dav.user"), *mu = dn_kv_get(&a->kv, "imap.user");
  if (!mu) mu = dn_kv_get(&a->kv, "pop3.user");
  if (!mu) mu = a->address;
  return du && *du && (!mu || strcmp(du, mu));
}
int ui_proto_available(void) { dn_amiga_net(); return dn_amiga_net_ready(); }

/* the password for account a (0 incoming, 1 outgoing), asked the first time; NULL if not given */
static const char *password(DnStore *s, u32 acc, int kind)
{
  int i;
  DnAccount *a = dn_account_get(s, acc);
  if (kind == 2 && a && !dav_own_user(a)) kind = 0;
  for (i = 0; i < npw; i++) if (pw[i].acc == acc && pw[i].kind == kind) return pw[i].pass;
  /* the outgoing server usually takes the incoming one's password, and the other way round */
  if (kind != 2) for (i = 0; i < npw; i++) if (pw[i].acc == acc && pw[i].kind != kind && pw[i].kind != 2) return pw[i].pass;
  if (!a || !ask || npw == NPASS) return NULL;
  pw[npw].acc = acc; pw[npw].kind = kind; pw[npw].pass[0] = 0;
  if (!ask(askctx, a, kind == 2 ? "calendars and contacts" : kind ? "outgoing mail" : "incoming mail", pw[npw].pass, sizeof pw[npw].pass)) return NULL;
  return pw[npw++].pass;
}
void ui_forget_password(u32 acc)
{
  int i, k = 0;
  for (i = 0; i < npw; i++) {
    if (pw[i].acc == acc) { memset(pw[i].pass, 0, sizeof pw[i].pass); continue; }
    pw[k++] = pw[i];
  }
  npw = k;
}
static void end_job(Job *j)
{
  if (!j->s) return;
  if (j->kind == J_SMTP) dn_smtp_free((DnSmtp *)j->s);
  else if (j->kind == J_IMAP) dn_imap_free((DnImap *)j->s);
  else if (j->kind == J_DAV) dn_dav_free((DnDav *)j->s);
  else dn_pop3_free((DnPop3 *)j->s);
  j->s = NULL;
}
static void add_job(int kind, u32 acc) { if (njobs < NJOBS) { memset(&jobs[njobs], 0, sizeof jobs[0]); jobs[njobs].kind = kind; jobs[njobs].acc = acc; njobs++; } }
int ui_sync_start(DnStore *s, u32 account, int send_only)
{
  int i;
  if (running) return DN_EAGAIN;
  if (!ui_proto_available()) return DN_ENONET;
  njobs = cur = cancelled = 0;
  memset(&acc_res, 0, sizeof acc_res);
  for (i = 0; i < s->nacc; i++) {
    DnAccount *a = s->acc[i];
    DnFolder *ob;
    if (account && a->id != account) continue;
    if (a->kind == DN_ACC_LOCAL) continue;
    ob = dn_folder_of_kind(s, a->id, FK_OUTBOX);
    if (dn_kv_get(&a->kv, "smtp.host") && ob && (ob->total || !ob->loaded)) add_job(J_SMTP, a->id);
    if (send_only) continue;
    if (a->kind == DN_ACC_IMAP && dn_kv_get(&a->kv, "imap.host")) add_job(J_IMAP, a->id);
    else if (a->kind == DN_ACC_POP3 && dn_kv_get(&a->kv, "pop3.host")) add_job(J_POP3, a->id);
    if (pim_sets && dn_dav_configured(a)) add_job(J_DAV, a->id);
  }
  if (!njobs) return DN_ENOTFOUND;
  running = 1;
  return DN_OK;
}
int ui_sync_running(void) { return running; }
int ui_server_search(DnStore *s, u32 folder, const char *words)
{
  DnFolder *f = dn_folder_get(s, folder);
  if (running) return DN_EAGAIN;
  if (!f || !dn_imap_folder_synced(s, f) || !words || !words[0] || strlen(words) >= sizeof jobs[0].words) return DN_EINVAL;
  if (!ui_proto_available()) return DN_ENONET;
  njobs = cur = cancelled = 0;
  memset(&acc_res, 0, sizeof acc_res);
  add_job(J_IMAP, f->account);
  jobs[0].search_folder = folder;
  strcpy(jobs[0].words, words);
  acc_res.searched = 1;
  running = 1;
  return DN_OK;
}
void ui_sync_cancel(void) { if (running) cancelled = 1; }
static Job *noting;                 /* the job whose failure note() writes down */
static void note(const char *host, const char *err)
{
  acc_res.errors++;
  if (noting && !noting->err[0]) { snprintf(noting->err, sizeof noting->err, "%s", err ? err : ""); noting->state = 3; }
  if (!acc_res.message[0]) snprintf(acc_res.message, sizeof acc_res.message, "%s%s%s", host ? host : "", host ? ": " : "", err ? err : "");
}
/* the job made and started; 0 if it can't run (the reason noted) */
static int begin(DnStore *s, Job *j)
{
  DnNet *net = dn_amiga_net();
  DnAccount *a = dn_account_get(s, j->acc);
  int r = DN_OK;
  j->started = 1;
  j->state = 1;
  noting = j;
  if (!a) return 0;
  if (j->kind == J_DAV) {
    DnCalSet *cals = NULL;
    DnPeople *ppl = NULL;
    DnDav *dv = NULL;
    DnDavOpts o;
    if (!pim_sets || !pim_sets(s, &cals, &ppl)) { note(a->name, tr("the calendars could not be opened")); return 0; }
    j->auth.pass = password(s, j->acc, 2);
    if (!j->auth.pass) { note(a->name, tr("no password given")); return 0; }
    memset(&o, 0, sizeof o);
    o.verify = (int)dn_kv_int(&a->kv, "tls.verify", 1);
    o.now = clock_fn;
    if ((r = dn_dav_new(s, j->acc, cals, ppl, net, &j->auth, &o, &dv))) { note(a->name, dn_strerror(r)); return 0; }
    j->s = dv;
    acc_res.dav = 1;
    return 1;
  }
  if (j->kind != J_SMTP) {
    /* where the Inbox's new mail will start, for the junk lists and automatic replies */
    DnFolder *in = dn_folder_of_kind(s, j->acc, FK_INBOX);
    if (in && !dn_folder_load(s, in)) j->inbox_before = in->nextid ? in->nextid - 1 : 0;
  }
  j->auth.pass = password(s, j->acc, j->kind == J_SMTP);
  if (!j->auth.pass) { note(a->name, tr("no password given")); return 0; }
  if (j->kind == J_SMTP) {
    DnSmtp *sm = NULL;
    DnSmtpOpts so;
    memset(&so, 0, sizeof so);
    so.now = clock_fn;                                           /* Delay Delivery: held messages wait */
    if (!(r = dn_smtp_new(s, j->acc, net, &j->auth, &so, &sm))) {
      int n = dn_smtp_queue_outbox(sm);
      if (n <= 0) { dn_smtp_free(sm); j->state = 2; return 0; }  /* nothing to send (now) */
      j->s = sm;
    }
  } else if (j->kind == J_IMAP) {
    DnImap *im = NULL;
    DnImapOpts o;
    memset(&o, 0, sizeof o);
    o.now = clock_fn;
    if (!(r = dn_imap_new(s, j->acc, net, &j->auth, &o, &im))) {
      if (j->search_folder) dn_imap_queue_search(im, j->search_folder, j->words);
      else dn_imap_queue(im, DN_IMAP_SYNC, 0, 0);
      dn_imap_queue(im, DN_IMAP_LOGOUT, 0, 0);
      j->s = im;
    }
  } else {
    DnPop3 *p = NULL;
    DnPop3Opts o;
    memset(&o, 0, sizeof o);
    o.now = clock_fn;
    if (!(r = dn_pop3_new(s, j->acc, net, &j->auth, &o, &p))) j->s = p;
  }
  if (r) { note(a->name, dn_strerror(r)); return 0; }
  return 1;
}
/* the job's results counted when it ends */
static void finish(DnStore *s, Job *j, int r)
{
  if (j->kind == J_SMTP) {
    DnSmtp *sm = (DnSmtp *)j->s;
    int i, n = dn_smtp_count(sm);
    for (i = 0; i < n; i++) { const char *t; int k = dn_smtp_result(sm, i, &t); if (k > 0) acc_res.sent++; else if (k < 0) { acc_res.refused++; note(NULL, t); } }
    if (r) note(NULL, dn_smtp_error(sm));
  } else if (j->kind == J_IMAP) {
    acc_res.received += dn_imap_new_mail((DnImap *)j->s);
    if (j->search_folder) { u32 fo = 0, br = 0; dn_imap_search_result((DnImap *)j->s, &fo, &br); acc_res.found = (int)fo; acc_res.brought = (int)br; }
    if (r) note(NULL, dn_imap_error((DnImap *)j->s));
  } else if (j->kind == J_DAV) {
    DnDavCounts c;
    dn_dav_counts((DnDav *)j->s, &c);
    acc_res.davdown += c.down; acc_res.davup += c.up; acc_res.davconflicts += c.conflicts;
    if (r || c.errors) note(NULL, dn_dav_error((DnDav *)j->s));
  } else {
    acc_res.received += dn_pop3_new_mail((DnPop3 *)j->s);
    if (r) note(NULL, dn_pop3_error((DnPop3 *)j->s));
  }
  /* a refused login: the password is asked again next time */
  if (r == DN_EPROTO) ui_forget_password(j->acc);
  if (j->state == 1) j->state = r ? 3 : 2;
  end_job(j);
  if (j->kind != J_SMTP && j->kind != J_DAV && !j->search_folder) {
    /* the new mail in the Inbox: blocked senders' to Junk Email, then automatic replies */
    DnFolder *in = dn_folder_of_kind(s, j->acc, FK_INBOX);
    int moved = 0, queued = 0;
    DnAccount *a = dn_account_get(s, j->acc);
    if (in && in->loaded && in->nextid && in->nextid - 1 > j->inbox_before) {
      dn_junk_sort(s, in, j->inbox_before, &moved);
      if (j->kind == J_IMAP) {
        /* (round 4) the rules on the IMAP Inbox's new mail (POP3 runs them as each message comes);
           what they move goes to the server at the next sync (the journal) */
        DnRules rs;
        memset(&rs, 0, sizeof rs);
        if (!dn_rules_load(s, &rs) && rs.n) {
          u32 ids[512];
          int n = 0, q;
          for (q = 0; q < in->nmsg && n < 512; q++) if (in->msg[q].id > j->inbox_before && !(in->msg[q].flags & MF_GONE)) ids[n++] = in->msg[q].id;
          for (q = 0; q < n; q++) { DnRuleResult rr; dn_rules_apply(s, &rs, in, ids[q], NULL, &rr); }
        }
        dn_rules_free(&rs);
      }
      dn_autoreply_run(s, in, j->inbox_before, clock_fn ? clock_fn() : 0, tz_fn ? tz_fn() : 0, &queued);
    }
    acc_res.junked += moved;
    acc_res.autoreplied += queued;
    if (queued && a && dn_kv_get(&a->kv, "smtp.host")) add_job(J_SMTP, j->acc);   /* the answers go now */
  }
}
int ui_sync_step(DnStore *s, UiSyncResult *res)
{
  Job *j;
  int r;
  if (!running) { if (res) *res = acc_res; return DN_OK; }
  if (cancelled) { for (; cur < njobs; cur++) { if (jobs[cur].state < 2) jobs[cur].state = 4; end_job(&jobs[cur]); } }
  while (cur < njobs) {
    j = &jobs[cur];
    if (!j->started && !begin(s, j)) { if (j->state == 1) j->state = 3; cur++; continue; }
    if (!j->s) { cur++; continue; }
    noting = j;
    r = j->kind == J_SMTP ? dn_smtp_step((DnSmtp *)j->s, 20) : j->kind == J_IMAP ? dn_imap_step((DnImap *)j->s, 20)
      : j->kind == J_DAV ? dn_dav_step((DnDav *)j->s, 20) : dn_pop3_step((DnPop3 *)j->s, 20);
    if (r == DN_EAGAIN) return DN_EAGAIN;
    finish(s, j, r);
    cur++;
    if (cur < njobs) return DN_EAGAIN;
  }
  running = 0;
  if (res) *res = acc_res;
  return DN_OK;
}
const char *ui_sync_status(char *buf, int cap)
{
  Job *j = running && cur < njobs ? &jobs[cur] : NULL;
  u32 done = 0, total = 0;
  const char *what = "";
  buf[0] = 0;
  if (!j || !j->s) return buf;
  if (j->kind == J_IMAP) what = dn_imap_progress((DnImap *)j->s, &done, &total);
  else if (j->kind == J_DAV) what = dn_dav_progress((DnDav *)j->s, &done, &total);
  else if (j->kind == J_POP3) what = dn_pop3_progress((DnPop3 *)j->s, &done, &total);
  else what = "Outbox";
  if (total) snprintf(buf, (size_t)cap, "%s %lu/%lu", what ? what : "", (unsigned long)done, (unsigned long)total);
  else snprintf(buf, (size_t)cap, "%s", what ? what : "");
  return buf;
}
int ui_sync_jobs(UiJobInfo *out, int max)
{
  int i, n = 0;
  for (i = 0; i < njobs && n < max; i++) {
    Job *j = &jobs[i];
    UiJobInfo *o = &out[n++];
    memset(o, 0, sizeof *o);
    o->account = j->acc;
    o->kind = j->kind == J_SMTP ? 0 : j->kind == J_IMAP ? 1 : j->kind == J_DAV ? 3 : 2;
    o->state = j->state;
    cs_strlcpy(o->err, j->err, sizeof o->err);
    if (j->s && j->state == 1) {
      const char *w = j->kind == J_IMAP ? dn_imap_progress((DnImap *)j->s, &o->done, &o->total)
                    : j->kind == J_POP3 ? dn_pop3_progress((DnPop3 *)j->s, &o->done, &o->total)
                    : j->kind == J_DAV ? dn_dav_progress((DnDav *)j->s, &o->done, &o->total) : "Outbox";
      if (j->kind == J_SMTP) { int k, m = dn_smtp_count((DnSmtp *)j->s); o->total = (u32)m; for (k = 0; k < m; k++) if (dn_smtp_result((DnSmtp *)j->s, k, NULL)) o->done++; }
      cs_strlcpy(o->what, w ? w : "", sizeof o->what);
    }
  }
  return n;
}
int ui_test_account(DnStore *s, DnAccount *a, char *report, int cap)
{
  DnNet *net = dn_amiga_net();
  DnAuth au;
  int r, k = 0;
  report[0] = 0;
  if (!dn_amiga_net_ready()) { cs_strlcpy(report, tr("No TCP/IP stack is running."), (size_t)cap); return DN_ENONET; }
  memset(&au, 0, sizeof au);
  if (!(au.pass = password(s, a->id, 0))) return DN_EBREAK;
  if (a->kind == DN_ACC_IMAP) {
    DnImap *im = NULL;
    if (!(r = dn_imap_new(s, a->id, net, &au, NULL, &im))) {
      dn_imap_queue(im, DN_IMAP_FOLDERS, 0, 0);
      dn_imap_queue(im, DN_IMAP_LOGOUT, 0, 0);
      while ((r = dn_imap_step(im, 100)) == DN_EAGAIN && !cs_progress(++k % 100, 100)) ;
      snprintf(report, (size_t)cap, r ? tr("Incoming (IMAP): %s\n") : tr("Incoming (IMAP): logged in, folders listed.\n"), r ? dn_imap_error(im) : "");
      dn_imap_free(im);
    } else snprintf(report, (size_t)cap, tr("Incoming (IMAP): %s\n"), dn_strerror(r));
  } else if (a->kind == DN_ACC_POP3) {
    snprintf(report, (size_t)cap, "%s", tr("Incoming (POP3): tried at the next Send/Receive.\n"));
  }
  {
    DnSmtp *sm = NULL;
    size_t n = strlen(report);
    au.pass = password(s, a->id, 1);
    if (!(r = dn_smtp_new(s, a->id, net, &au, NULL, &sm))) {
      /* nothing queued: the session logs in and says QUIT */
      while ((r = dn_smtp_step(sm, 100)) == DN_EAGAIN && !cs_progress(++k % 100, 100)) ;
      snprintf(report + n, (size_t)cap - n, r ? tr("Outgoing (SMTP): %s") : tr("Outgoing (SMTP): logged in.%s"), r ? dn_smtp_error(sm) : "");
      dn_smtp_free(sm);
    } else snprintf(report + n, (size_t)cap - n, tr("Outgoing (SMTP): %s"), dn_strerror(r));
  }
  {
    /* calendars and contacts: the server looked for again, and synced */
    DnCalSet *cals = NULL;
    DnPeople *ppl = NULL;
    DnDav *dv = NULL;
    DnDavOpts o;
    size_t n = strlen(report);
    if (dn_dav_configured(a) && pim_sets && pim_sets(s, &cals, &ppl) && (au.pass = password(s, a->id, 2)) != NULL) {
      memset(&o, 0, sizeof o);
      o.verify = (int)dn_kv_int(&a->kv, "tls.verify", 1);
      o.now = clock_fn;
      o.rediscover = 1;
      if (!(r = dn_dav_new(s, a->id, cals, ppl, net, &au, &o, &dv))) {
        DnDavCounts c;
        while ((r = dn_dav_step(dv, 100)) == DN_EAGAIN && !cs_progress(++k % 100, 100)) ;
        dn_dav_counts(dv, &c);
        if (r || !c.collections) snprintf(report + n, (size_t)cap - n, tr("\nCalendars and contacts: %s"), dn_dav_error(dv)[0] ? dn_dav_error(dv) : dn_strerror(r));
        else snprintf(report + n, (size_t)cap - n, tr("\nCalendars and contacts: %d calendars and address books found."), c.collections);
        dn_dav_free(dv);
      }
    }
  }
  return DN_OK;
}
int ui_sieve_apply(DnStore *s, int on, char *report, int cap)
{
  DnNet *net = dn_amiga_net();
  int i, r, all = DN_OK, k = 0;
  const char *me[16];
  int nme = 0;
  DnBuf script;
  DnTime t0 = 0, t1 = 0;
  const char *v;
  report[0] = 0;
  if (!dn_amiga_net_ready()) { cs_strlcpy(report, tr("No TCP/IP stack is running."), (size_t)cap); return DN_ENONET; }
  for (i = 0; i < s->nacc && nme < 16; i++) if (s->acc[i]->address && s->acc[i]->address[0]) me[nme++] = s->acc[i]->address;
  if ((v = dn_kv_get(&s->kv, "autoreply.start"))) dn_date_iso_parse(v, &t0);
  if ((v = dn_kv_get(&s->kv, "autoreply.end"))) dn_date_iso_parse(v, &t1);
  dn_buf_init(&script);
  if (on && dn_sieve_vacation(dn_kv_get(&s->kv, "autoreply.text"), t0, t1, me, nme, NULL, 1, &script)) { dn_buf_free(&script); return DN_ENOMEM; }
  for (i = 0; i < s->nacc; i++) {
    DnAccount *a = s->acc[i];
    DnSieve *sv = NULL;
    DnAuth au;
    size_t n = strlen(report);
    if (a->kind != DN_ACC_IMAP || !dn_kv_get(&a->kv, "imap.host") || !dn_kv_int(&a->kv, "sieve.on", 1)) continue;
    memset(&au, 0, sizeof au);
    if (!(au.pass = password(s, a->id, 0))) { all = DN_EBREAK; break; }
    if ((r = dn_sieve_new(s, a->id, net, &au, NULL, on ? script.p : NULL, &sv))) { all = r; continue; }
    while ((r = dn_sieve_step(sv, 100)) == DN_EAGAIN && !cs_progress(++k % 100, 100)) ;
    if (r == DN_EAGAIN) r = DN_EBREAK;
    if (r) all = r;
    if (r == DN_EPROTO && strstr(dn_sieve_error(sv), "refused")) ui_forget_password(a->id);
    snprintf(report + n, (size_t)cap - n, r ? tr("%s: %s\n") : (on ? tr("%s: on the server too.\n") : tr("%s: taken off the server.\n")), a->name ? a->name : "", r ? dn_sieve_error(sv) : "");
    dn_sieve_free(sv);
  }
  dn_buf_free(&script);
  return all;
}
void ui_proto_exit(void)
{
  int i;
  for (i = 0; i < njobs; i++) end_job(&jobs[i]);
  njobs = 0; running = 0;
  for (i = 0; i < npw; i++) memset(pw[i].pass, 0, sizeof pw[i].pass);
  npw = 0;
  dn_amiga_net_exit();
}
