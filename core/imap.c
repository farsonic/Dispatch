/*
 * imap.c - the IMAP client and its sync with the store (imap.h). Written as protothreads
 * (core/pt.h): each routine below keeps its place in its own lc field of DnImap, so any of them
 * can return DN_EAGAIN in the middle and carry on at the next dn_imap_step. Nothing a routine
 * needs after a wait lives in a local variable.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "imap.h"
#include "pt.h"
#include "charset.h"
#include "datetime.h"
#include "header.h"
#include "transfer.h"

#define IM_NO 1               /* a command's NO or BAD (not fatal) */
#define MAX_QUEUE 32
#define MAX_LIST 10000
#define MAX_NEW 500000
#define MAX_OPS 20000

enum { FM_NONE, FM_FLAGS, FM_META, FM_BODY, FM_WHOLE, FM_PART, FM_STRUCT };
enum { LA_NOSELECT = 1, LA_SENT = 2, LA_DRAFTS = 4, LA_TRASH = 8, LA_JUNK = 16, LA_ARCHIVE = 32,
       LA_ALL = 64, LA_FLAGGED = 128, LA_SUBSCRIBED = 256, LA_SPECIAL = LA_SENT | LA_DRAFTS | LA_TRASH | LA_JUNK | LA_ARCHIVE | LA_ALL | LA_FLAGGED };

typedef struct { int kind; u32 folder, msg; char section[32]; u32 off, len; DnBuf *out; char words[204]; } Task;
typedef struct { u32 uid, id; } UidId;
typedef struct { u32 uid, size; DnTime date; } NewMsg;
typedef struct { char *name; u32 attrs; char delim; } ListEnt;
typedef struct { char kind; u32 uid, a, b; char *s; } Op;

struct DnImap {
  DnStore *st;
  u32 acc;
  DnNet *net;
  const DnAuth *auth;
  DnImapOpts o;
  DnServer sv;
  DnConn *c;
  DnIRead rd;
  DnIResp resp;
  int lc, tlc, llc, flc, slc, olc, nlc;
  u32 caps;
  int qresync_on, greeted_preauth, logged_out, auth_failed;
  char err[640];
  /* the command going on */
  u32 tagn;
  char tag[16];
  DnBuf cmd;
  size_t brk[8]; int nbrk, brki;
  DnBuf cont[2]; int ncont, conti, cont_empty;
  int status;
  char text[200];
  int fm;                     /* what FETCH responses are for: FM_ */
  int list_mode;              /* 1 LIST, 2 LSUB */
  int search_on;
  /* response codes */
  int appenduid_ok; u32 appenduid_v, appenduid;
  int copyuid_ok; u32 copyuid_v; u32 copyuid_dst;
  /* the selected folder */
  u32 sel;
  u32 exists, uidvalidity, uidnext;
  char modseq[24];
  int nomodseq;
  /* the queue */
  Task q[MAX_QUEUE]; int nq;
  /* a folder's sync */
  DnFolder *f;
  u32 fid;
  UidId *map; int nmap, mapcap;
  u32 *seen; int nseen, seencap;
  NewMsg *nw; int nnw, nwcap, bi, bj;
  Op *ops; int nops, opi;
  u32 *dels; int ndels, delcap;
  u32 old_uv, lastuid, maxuid;
  char old_modseq[24];
  int did_full;
  /* the folder list */
  ListEnt *le; int nle, lecap;
  int any_special;
  u32 *fids; int nfids, fi;
  u32 *mk; int nmk, mki, mkcap;
  char delim;
  /* progress and results */
  u32 done, total;
  char what[128];
  u32 last_id;
  int newmail;
  u32 refused;
  u32 found, brought;         /* (round 3) the last server search's matches, and those brought down */
  /* IDLE */
  int idling, done_sent, changed;
  DnTime idle_since, last_noop;
  DnBuf tmp, tmp2;
};

/* ================================================================ small helpers */

static int fail(DnImap *im, int r, const char *what)
{
  if (im->c && im->c->err[0] && r != DN_EPROTO && r != DN_EFORMAT) snprintf(im->err, sizeof im->err, "%s", im->c->err);
  else if (what) snprintf(im->err, sizeof im->err, "%s: %s", im->sv.host, what);
  else snprintf(im->err, sizeof im->err, "%s: %s", im->sv.host, dn_strerror(r));
  return r < 0 ? r : DN_EPROTO;
}

static u32 cap_bit(const char *s, u32 n)
{
  static const struct { const char *name; u32 bit; } t[] = {
    { "IMAP4REV1", IC_REV1 }, { "IMAP4REV2", IC_REV2 }, { "STARTTLS", IC_STARTTLS },
    { "LOGINDISABLED", IC_LOGINDISABLED }, { "AUTH=PLAIN", IC_AUTH_PLAIN }, { "AUTH=LOGIN", IC_AUTH_LOGIN },
    { "AUTH=XOAUTH2", IC_AUTH_XOAUTH2 }, { "SASL-IR", IC_SASL_IR }, { "LITERAL+", IC_LITERALPLUS },
    { "LITERAL-", IC_LITERALMINUS }, { "IDLE", IC_IDLE }, { "UIDPLUS", IC_UIDPLUS }, { "MOVE", IC_MOVE },
    { "CONDSTORE", IC_CONDSTORE }, { "QRESYNC", IC_QRESYNC }, { "SPECIAL-USE", IC_SPECIAL_USE },
    { "ENABLE", IC_ENABLE }, { "X-GM-EXT-1", IC_GMAIL }, { "ESEARCH", IC_ESEARCH }, { "LIST-EXTENDED", IC_LIST_EXTENDED } };
  size_t i;
  for (i = 0; i < sizeof t / sizeof t[0]; i++) if (strlen(t[i].name) == n && !dn_ncasecmp(s, t[i].name, n)) return t[i].bit;
  return 0;
}

u32 dn_imap_caps_parse(const DnIResp *r, const DnIVal *list, int from)
{
  u32 caps = 0;
  const DnIVal *v;
  int k;
  for (k = from; (v = dn_ikid(r, list, k)) != NULL; k++)
    if (v->type == IV_ATOM || v->type == IV_NUM) caps |= cap_bit(v->s, v->len);
  /* IMAP4rev2 has what these extensions gave rev1 */
  if (caps & IC_REV2) caps |= IC_ENABLE | IC_IDLE | IC_LITERALMINUS | IC_MOVE | IC_UIDPLUS | IC_SPECIAL_USE | IC_ESEARCH | IC_SASL_IR | IC_LIST_EXTENDED;
  return caps;
}

static const struct { const char *name; u32 flag; } flagnames[] = {
  { "\\Seen", MF_READ }, { "\\Answered", MF_ANSWERED }, { "\\Flagged", MF_FLAGGED }, { "\\Draft", MF_DRAFT },
  { "\\Deleted", MF_DELETED }, { "$Forwarded", MF_FORWARDED }, { "$Junk", MF_JUNK }, { "Junk", MF_JUNK } };

int dn_imap_flags_write(u32 flags, DnBuf *out)
{
  size_t i;
  int first = 1;
  for (i = 0; i < 7; i++)        /* not the second Junk */
    if (flags & flagnames[i].flag) { if (!first) dn_buf_addc(out, ' '); dn_buf_adds(out, flagnames[i].name); first = 0; }
  return out->oom ? DN_ENOMEM : DN_OK;
}

u32 dn_imap_flags_read(const DnIResp *r, const DnIVal *list)
{
  u32 f = 0;
  const DnIVal *v;
  size_t i;
  int k;
  for (k = 0; (v = dn_ikid(r, list, k)) != NULL; k++)
    for (i = 0; i < sizeof flagnames / sizeof flagnames[0]; i++)
      if (v->type == IV_ATOM && dn_ival_is(v, flagnames[i].name)) f |= flagnames[i].flag;
  return f;
}

static const char *const months[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

/* INTERNALDATE: "17-Jul-1996 02:44:25 -0700" */
static DnTime internaldate(const DnIVal *v)
{
  char b[40];
  int d, y, h, mi, s, m, tz;
  char mon[4], sign;
  if (!v || v->type != IV_STR || v->len >= sizeof b) return 0;
  memcpy(b, v->s, v->len);
  b[v->len] = 0;
  if (sscanf(b, " %d-%3s-%d %d:%d:%d %c%4d", &d, mon, &y, &h, &mi, &s, &sign, &tz) != 8) return 0;
  for (m = 0; m < 12; m++) if (!dn_casecmp(mon, months[m])) break;
  if (m == 12 || tz < 0 || tz > 2400) return 0;
  tz = (tz / 100) * 60 + tz % 100;
  if (sign == '-') tz = -tz;
  return dn_time_make(y, m + 1, d, h, mi, s, tz);
}

static void internaldate_write(DnTime t, char *buf)
{
  DnTm tm;
  dn_time_split(t, 0, &tm);
  sprintf(buf, "\"%02d-%s-%04d %02d:%02d:%02d +0000\"", tm.day, months[tm.month - 1], tm.year, tm.hour, tm.min, tm.sec);
}

/* a server name in the folder pane's UTF-8 */
static int name_to_utf8(const DnImap *im, const char *s, size_t n, DnBuf *out)
{
  if ((im->caps & IC_REV2) && !(im->caps & IC_REV1) && dn_utf8_valid(s, n)) return dn_buf_add(out, s, n);
  return dn_mutf7_decode(s, n, out);
}
static int name_from_utf8(const DnImap *im, const char *s, DnBuf *out)
{
  if ((im->caps & IC_REV2) && !(im->caps & IC_REV1)) return dn_buf_adds(out, s);
  return dn_mutf7_encode(s, strlen(s), out);
}

/* ================================================================ commands */

static void cmd_begin(DnImap *im)
{
  dn_buf_clear(&im->cmd);
  im->nbrk = im->brki = 0;
  im->ncont = im->conti = 0;
  im->cont_empty = 0;
  im->fm = FM_NONE;
  im->list_mode = 0;
  im->search_on = 0;
  im->appenduid_ok = im->copyuid_ok = 0;
  im->text[0] = 0;
  snprintf(im->tag, sizeof im->tag, "D%u", ++im->tagn);
  dn_buf_adds(&im->cmd, im->tag);
  dn_buf_addc(&im->cmd, ' ');
}
static void cmd_add(DnImap *im, const char *s) { dn_buf_adds(&im->cmd, s); }

static void cmd_lit(DnImap *im, const char *s, size_t n)
{
  char h[24];
  int plus = (im->caps & IC_LITERALPLUS) || ((im->caps & IC_LITERALMINUS) && n <= 4096);
  sprintf(h, "{%lu%s}\r\n", (unsigned long)n, plus ? "+" : "");
  dn_buf_adds(&im->cmd, h);
  if (!plus && im->nbrk < 8) im->brk[im->nbrk++] = im->cmd.n;
  dn_buf_add(&im->cmd, s, n);
}

/* a string argument: an atom-safe or quoted string where it can be, else a literal */
static void cmd_str(DnImap *im, const char *s)
{
  const char *p;
  int lit = 0;
  for (p = s; *p; p++) if ((unsigned char)*p >= 0x80 || *p == '\r' || *p == '\n') lit = 1;
  if (lit || strlen(s) > 1000) { cmd_lit(im, s, strlen(s)); return; }
  dn_buf_addc(&im->cmd, '"');
  for (p = s; *p; p++) { if (*p == '"' || *p == '\\') dn_buf_addc(&im->cmd, '\\'); dn_buf_addc(&im->cmd, *p); }
  dn_buf_addc(&im->cmd, '"');
}

/* send the command (its first part, up to a literal waiting for the server's go-ahead) */
static int cmd_go(DnImap *im)
{
  size_t upto;
  dn_buf_adds(&im->cmd, "\r\n");
  if (im->cmd.oom) return DN_ENOMEM;
  upto = im->nbrk ? im->brk[0] : im->cmd.n;
  im->status = IS_NONE;
  return dn_conn_write(im->c, im->cmd.p, upto);
}

static int send_next_part(DnImap *im)
{
  size_t from = im->brk[im->brki], upto = im->brki + 1 < im->nbrk ? im->brk[im->brki + 1] : im->cmd.n;
  im->brki++;
  return dn_conn_write(im->c, im->cmd.p + from, upto - from);
}

static int map_find(const DnImap *im, u32 uid)
{
  int lo = 0, hi = im->nmap - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    if (im->map[mid].uid == uid) return mid;
    if (im->map[mid].uid < uid) lo = mid + 1; else hi = mid - 1;
  }
  return -1;
}
static int map_insert(DnImap *im, u32 uid, u32 id)
{
  int at = im->nmap;
  if (im->nmap == im->mapcap) {
    int cap = im->mapcap ? im->mapcap * 2 : 256;
    UidId *n = (UidId *)dn_realloc(im->map, (size_t)cap * sizeof *n);
    if (!n) return DN_ENOMEM;
    im->map = n;
    im->mapcap = cap;
  }
  while (at > 0 && im->map[at - 1].uid > uid) at--;
  memmove(im->map + at + 1, im->map + at, (size_t)(im->nmap - at) * sizeof *im->map);
  im->map[at].uid = uid;
  im->map[at].id = id;
  im->nmap++;
  if (uid > im->maxuid) im->maxuid = uid;
  return DN_OK;
}
static int cmp_uidid(const void *a, const void *b)
{
  u32 x = ((const UidId *)a)->uid, y = ((const UidId *)b)->uid;
  return x < y ? -1 : x > y;
}
static int cmp_u32(const void *a, const void *b)
{
  u32 x = *(const u32 *)a, y = *(const u32 *)b;
  return x < y ? -1 : x > y;
}

static int u32_push(u32 **a, int *n, int *cap, u32 v, int max)
{
  if (*n >= max) return DN_ELIMIT;
  if (*n == *cap) {
    int nc = *cap ? *cap * 2 : 256;
    u32 *p = (u32 *)dn_realloc(*a, (size_t)nc * sizeof *p);
    if (!p) return DN_ENOMEM;
    *a = p;
    *cap = nc;
  }
  (*a)[(*n)++] = v;
  return DN_OK;
}

/* Gmail's labels as categories */
static u32 labels_to_cats(DnImap *im, const DnIVal *list)
{
  u32 cats = 0;
  const DnIVal *v;
  int k;
  for (k = 0; (v = dn_ikid(&im->resp, list, k)) != NULL && k < 64; k++) {
    int i;
    if (v->type == IV_LIST || v->type == IV_NIL || !v->len || v->s[0] == '\\') continue;   /* \Inbox, \Important ... */
    dn_buf_clear(&im->tmp2);
    if (dn_mutf7_decode(v->s, v->len, &im->tmp2) || !im->tmp2.n || im->tmp2.n > 200) continue;
    if ((i = dn_cat_add(im->st, im->tmp2.p, 0x8080A0)) >= 0) cats |= 1u << i;
  }
  return cats;
}

/* the first FETCH item whose name starts with BODY[ */
static const DnIVal *fetch_body(const DnIResp *r)
{
  const DnIVal *list = dn_ikid(r, dn_ival(r, r->args), 0);
  int i;
  if (!list || list->type != IV_LIST) return NULL;
  for (i = list->first; i >= 0; i = r->v[i].next) {
    int vi = r->v[i].next;
    if (vi < 0) break;
    if (r->v[i].type == IV_ATOM && r->v[i].len >= 5 && !dn_ncasecmp(r->v[i].s, "BODY[", 5)) return &r->v[vi];
    i = vi;
  }
  return NULL;
}

static int structure_has_attachments(const char *raw, size_t n)
{
  DnIPart parts[32];
  int np = 0, i;
  if (dn_imap_structure(raw, n, parts, 32, &np)) return 0;
  for (i = 0; i < np; i++) if (parts[i].attachment) return 1;
  return 0;
}

static void on_fetch(DnImap *im)
{
  DnIResp *r = &im->resp;
  const DnIVal *uv = dn_ifetch_get(r, "UID"), *fl = dn_ifetch_get(r, "FLAGS");
  u32 uid = 0;
  int at;
  if (im->idling) im->changed = 1;
  if (!uv || dn_ival_u32(uv, &uid) || !uid) return;
  switch (im->fm) {
  case FM_FLAGS:
  case FM_NONE:               /* changes the server tells about while doing something else (QRESYNC's SELECT) */
    if (!im->f || !fl) return;
    if (im->fm == FM_FLAGS && u32_push(&im->seen, &im->nseen, &im->seencap, uid, MAX_NEW)) return;
    if ((at = map_find(im, uid)) >= 0) {
      DnMsg *m = dn_msg_get(im->f, im->map[at].id);
      u32 sf = dn_imap_flags_read(r, fl);
      if (m && (m->flags & DN_IMAP_SYNCED) != sf) dn_msg_set_flags(im->st, im->f, m->id, sf, DN_IMAP_SYNCED & ~sf);
      if (m && (im->caps & IC_GMAIL)) {
        const DnIVal *lb = dn_ifetch_get(r, "X-GM-LABELS");
        if (lb) { u32 cats = labels_to_cats(im, lb); if (cats != m->cats) dn_msg_set_cats(im->st, im->f, m->id, cats); }
      }
    }
    return;
  case FM_META: {
    const DnIVal *sz = dn_ifetch_get(r, "RFC822.SIZE");
    NewMsg nm;
    if (uid <= im->lastuid || uid <= im->maxuid) return;     /* "n:*" answers with the last one even if older */
    nm.uid = uid;
    nm.size = 0;
    if (sz) dn_ival_u32(sz, &nm.size);
    nm.date = internaldate(dn_ifetch_get(r, "INTERNALDATE"));
    if (im->nnw >= MAX_NEW) return;
    if (im->nnw == im->nwcap) {
      int cap = im->nwcap ? im->nwcap * 2 : 256;
      NewMsg *p = (NewMsg *)dn_realloc(im->nw, (size_t)cap * sizeof *p);
      if (!p) return;
      im->nw = p;
      im->nwcap = cap;
    }
    im->nw[im->nnw++] = nm;
    return;
  }
  case FM_BODY: {
    const DnIVal *b = fetch_body(r), *bs = dn_ifetch_get(r, "BODYSTRUCTURE");
    DnMsg t;
    u32 id;
    if (!b || b->type == IV_LIST || !im->f || map_find(im, uid) >= 0) return;
    memset(&t, 0, sizeof t);
    t.uid = uid;
    t.flags = fl ? dn_imap_flags_read(r, fl) : 0;
    if (bs) t.flags |= MF_PARTIAL;
    t.received = internaldate(dn_ifetch_get(r, "INTERNALDATE"));
    if (im->caps & IC_GMAIL) { const DnIVal *lb = dn_ifetch_get(r, "X-GM-LABELS"); if (lb) t.cats = labels_to_cats(im, lb); }
    t.srvid = "";
    if (dn_msg_add_ex(im->st, im->f, b->s, b->len, &t, &id) == DN_OK) {
      if (bs && structure_has_attachments(im->rd.raw.p, im->rd.raw.n)) dn_msg_set_flags(im->st, im->f, id, MF_ATTACH, 0);
      map_insert(im, uid, id);
      if (!(t.flags & MF_READ)) im->newmail++;
    }
    im->done++;
    return;
  }
  case FM_WHOLE: {
    const DnIVal *b = fetch_body(r);
    if (b && b->type != IV_LIST && im->f && uid == im->q[0].msg) dn_msg_replace(im->st, im->f, im->last_id, b->s, b->len, &im->last_id);
    return;
  }
  case FM_PART: {
    const DnIVal *b = fetch_body(r);
    if (b && b->type != IV_LIST && im->q[0].out) dn_buf_add(im->q[0].out, b->s, b->len);
    return;
  }
  case FM_STRUCT:
    if (im->q[0].out) dn_buf_add(im->q[0].out, im->rd.raw.p, im->rd.raw.n);
    return;
  }
}

static u32 list_attrs(const DnIResp *r, const DnIVal *list)
{
  static const struct { const char *n; u32 a; } t[] = {
    { "\\Noselect", LA_NOSELECT }, { "\\NonExistent", LA_NOSELECT }, { "\\Sent", LA_SENT }, { "\\Drafts", LA_DRAFTS },
    { "\\Trash", LA_TRASH }, { "\\Junk", LA_JUNK }, { "\\Archive", LA_ARCHIVE }, { "\\All", LA_ALL },
    { "\\Flagged", LA_FLAGGED }, { "\\Subscribed", LA_SUBSCRIBED } };
  const DnIVal *v;
  u32 a = 0;
  size_t i;
  int k;
  for (k = 0; (v = dn_ikid(r, list, k)) != NULL; k++)
    for (i = 0; i < sizeof t / sizeof t[0]; i++) if (dn_ival_is(v, t[i].n)) a |= t[i].a;
  return a;
}

static void on_list(DnImap *im)
{
  DnIResp *r = &im->resp;
  const DnIVal *args = dn_ival(r, r->args), *at = dn_ikid(r, args, 0), *dl = dn_ikid(r, args, 1), *nm = dn_ikid(r, args, 2);
  ListEnt e;
  int i;
  if (!at || at->type != IV_LIST || !dl || !nm || nm->type == IV_LIST || nm->type == IV_NIL || !nm->len || nm->len > 1000) return;
  if (memchr(nm->s, 0, nm->len)) return;
  if (im->list_mode == 2) {     /* LSUB: mark what LIST found */
    for (i = 0; i < im->nle; i++)
      if (strlen(im->le[i].name) == nm->len && !memcmp(im->le[i].name, nm->s, nm->len)) im->le[i].attrs |= LA_SUBSCRIBED;
    return;
  }
  if (im->nle >= MAX_LIST) return;
  e.attrs = list_attrs(r, at);
  e.delim = dl->type == IV_STR && dl->len == 1 ? dl->s[0] : 0;
  if (!(e.name = dn_strndup(nm->s, nm->len))) return;
  if (im->nle == im->lecap) {
    int cap = im->lecap ? im->lecap * 2 : 32;
    ListEnt *p = (ListEnt *)dn_realloc(im->le, (size_t)cap * sizeof *p);
    if (!p) { dn_free(e.name); return; }
    im->le = p;
    im->lecap = cap;
  }
  if (e.attrs & LA_SPECIAL) im->any_special = 1;
  im->le[im->nle++] = e;
}

static void on_search(DnImap *im)
{
  DnIResp *r = &im->resp;
  const DnIVal *args = dn_ival(r, r->args), *v;
  int k;
  if (!strcmp(r->key, "SEARCH")) {
    for (k = 0; (v = dn_ikid(r, args, k)) != NULL; k++) {
      u32 u;
      if (!dn_ival_u32(v, &u) && u32_push(&im->seen, &im->nseen, &im->seencap, u, MAX_NEW)) return;
    }
  } else {                       /* ESEARCH (TAG "x") UID ALL 1:4,7 */
    for (k = 0; (v = dn_ikid(r, args, k)) != NULL; k++) {
      if (dn_ival_is(v, "ALL") && (v = dn_ikid(r, args, k + 1)) != NULL) {
        DnUidSet us;
        u32 n, i;
        if (dn_uidset_parse(v->s, v->len, &us)) return;
        n = dn_uidset_count(&us);
        for (i = 0; i < n && i < MAX_NEW; i++) if (u32_push(&im->seen, &im->nseen, &im->seencap, dn_uidset_nth(&us, i), MAX_NEW)) break;
        dn_uidset_free(&us);
        return;
      }
    }
  }
}

/* response codes, in untagged OKs and the tagged answer */
static void on_code(DnImap *im)
{
  DnIResp *r = &im->resp;
  const DnIVal *cv = dn_ival(r, r->codev), *a = dn_ikid(r, cv, 0), *b = dn_ikid(r, cv, 1), *c = dn_ikid(r, cv, 2);
  if (!r->code[0]) return;
  if (!strcmp(r->code, "CAPABILITY")) im->caps = dn_imap_caps_parse(r, cv, 0);
  else if (!strcmp(r->code, "UIDVALIDITY")) dn_ival_u32(a, &im->uidvalidity);
  else if (!strcmp(r->code, "UIDNEXT")) dn_ival_u32(a, &im->uidnext);
  else if (!strcmp(r->code, "HIGHESTMODSEQ")) {
    if (a && a->type == IV_NUM && a->len < sizeof im->modseq) { memcpy(im->modseq, a->s, a->len); im->modseq[a->len] = 0; }
  } else if (!strcmp(r->code, "NOMODSEQ")) im->nomodseq = 1;
  else if (!strcmp(r->code, "APPENDUID")) {
    if (!dn_ival_u32(a, &im->appenduid_v) && b && b->type == IV_NUM && !dn_ival_u32(b, &im->appenduid)) im->appenduid_ok = 1;
  } else if (!strcmp(r->code, "COPYUID")) {
    /* one message at a time is copied, so the destination set is one UID */
    if (!dn_ival_u32(a, &im->copyuid_v) && c && (c->type == IV_NUM || c->type == IV_ATOM)) {
      DnUidSet us;
      if (!dn_uidset_parse(c->s, c->len, &us)) {
        if (us.n >= 1) { im->copyuid_dst = us.r[0][0]; im->copyuid_ok = 1; }
        dn_uidset_free(&us);
      }
    }
  }
}

static void on_vanished(DnImap *im)
{
  DnIResp *r = &im->resp;
  const DnIVal *args = dn_ival(r, r->args), *v = dn_ikid(r, args, 0);
  DnUidSet us;
  int i;
  if (v && v->type == IV_LIST) v = dn_ikid(r, args, 1);    /* (EARLIER) */
  if (!v || !im->f || dn_uidset_parse(v->s, v->len, &us)) return;
  /* local messages with those UIDs are gone there */
  for (i = im->nmap - 1; i >= 0; i--)
    if (dn_uidset_has(&us, im->map[i].uid)) {
      dn_msg_delete(im->st, im->f, im->map[i].id);
      memmove(im->map + i, im->map + i + 1, (size_t)(im->nmap - i - 1) * sizeof *im->map);
      im->nmap--;
    }
  dn_uidset_free(&us);
  if (im->idling) im->changed = 1;
}

static void on_untagged(DnImap *im)
{
  DnIResp *r = &im->resp;
  if (r->status != IS_NONE) {
    on_code(im);
    if (r->status == IS_BYE) dn_strlcpy(im->text, r->text ? r->text : "", sizeof im->text);
    return;
  }
  if (!strcmp(r->key, "CAPABILITY")) im->caps = dn_imap_caps_parse(r, dn_ival(r, r->args), 0);
  else if (r->has_num && !strcmp(r->key, "EXISTS")) { if (im->idling && r->num != im->exists) im->changed = 1; im->exists = r->num; }
  else if (r->has_num && !strcmp(r->key, "EXPUNGE")) { if (im->exists) im->exists--; if (im->idling) im->changed = 1; }
  else if (r->has_num && !strcmp(r->key, "FETCH")) on_fetch(im);
  else if (!strcmp(r->key, "VANISHED")) on_vanished(im);
  else if ((!strcmp(r->key, "LIST") || !strcmp(r->key, "LSUB")) && im->list_mode) on_list(im);
  else if ((!strcmp(r->key, "SEARCH") || !strcmp(r->key, "ESEARCH")) && im->search_on) on_search(im);
}

/* read responses until the command's tagged answer: DN_OK, IM_NO, DN_EAGAIN, or an error */
static int cmd_poll(DnImap *im, int t)
{
  for (;;) {
    int r = dn_conn_flush(im->c, t);
    if (r && r != DN_EAGAIN) return fail(im, r, NULL);
    if ((r = dn_iread(im->c, &im->rd, t)) == DN_EAGAIN) return r;
    if (r) {
      if (r == DN_ECLOSED && im->text[0]) { snprintf(im->err, sizeof im->err, "%s closed the connection: %s", im->sv.host, im->text); return DN_ECLOSED; }
      if (r == DN_ELIMIT) return fail(im, r, "an answer from the server was too long");
      return fail(im, r, NULL);
    }
    if ((r = dn_iresp_parse(im->rd.raw.p, im->rd.raw.n, &im->resp))) {
      dn_iread_next(&im->rd);
      return fail(im, r == DN_ENOMEM ? r : DN_EPROTO, "the server's answer is not IMAP");
    }
    if (im->resp.kind == IR_CONT) {
      if (im->brki < im->nbrk) r = send_next_part(im);
      else if (im->tag[0] == 'I' && !im->done_sent) im->idling = 1;
      else if (im->conti < im->ncont) { r = dn_conn_write(im->c, im->cont[im->conti].p, im->cont[im->conti].n); if (!r) r = dn_conn_puts(im->c, "\r\n"); im->conti++; }
      else r = dn_conn_puts(im->c, im->cont_empty ? "\r\n" : "*\r\n");
      if (r) { dn_iread_next(&im->rd); return fail(im, r, NULL); }
    } else if (im->resp.kind == IR_UNTAGGED) on_untagged(im);
    else if (!strcmp(im->resp.tag, im->tag)) {
      on_code(im);
      im->status = im->resp.status;
      dn_strlcpy(im->text, im->resp.text ? im->resp.text : "", sizeof im->text);
      dn_iread_next(&im->rd);
      return im->status == IS_OK ? DN_OK : IM_NO;
    }
    dn_iread_next(&im->rd);
  }
}

#define WAIT_CMD(lc) PT_CALL(lc, r, cmd_poll(im, t)); if (r < 0) return r

/* ================================================================ the journal */

int dn_imap_folder_synced(const DnStore *s, const DnFolder *f)
{
  const DnAccount *a = dn_account_get(s, f->account);
  const char *n = dn_kv_get(&f->kv, "server.name");
  return a && a->kind == DN_ACC_IMAP && n && *n;
}

static int journal_add(DnStore *s, DnFolder *f, const char *line)
{
  const char *old = dn_kv_get(&f->kv, "imap.pending");
  DnBuf b;
  int r;
  dn_buf_init(&b);
  if (old && *old) { dn_buf_adds(&b, old); dn_buf_addc(&b, '\n'); }
  dn_buf_adds(&b, line);
  if (b.oom) return DN_ENOMEM;
  if (b.n > 1024 * 1024) { dn_buf_free(&b); return DN_ELIMIT; }
  r = dn_kv_set(&f->kv, "imap.pending", b.p);
  dn_buf_free(&b);
  dn_store_touch(s);
  return r;
}

/* take out lines starting with prefix (an "A 12" for a message that never went up) */
static int journal_drop(DnStore *s, DnFolder *f, const char *prefix)
{
  const char *old = dn_kv_get(&f->kv, "imap.pending"), *p;
  DnBuf b;
  size_t pl = strlen(prefix);
  int r, found = 0;
  if (!old) return 0;
  dn_buf_init(&b);
  for (p = old; *p;) {
    const char *e = strchr(p, '\n');
    size_t len = e ? (size_t)(e - p) : strlen(p);
    if ((len == pl || (len > pl && p[pl] == ' ')) && !strncmp(p, prefix, pl)) found = 1;
    else { if (b.n) dn_buf_addc(&b, '\n'); dn_buf_add(&b, p, len); }
    p += len + (e ? 1 : 0);
  }
  if (b.oom) return DN_ENOMEM;
  r = dn_kv_set(&f->kv, "imap.pending", b.n ? b.p : NULL);
  dn_buf_free(&b);
  dn_store_touch(s);
  return r ? r : found;
}

int dn_imap_set_flags(DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear)
{
  DnMsg *m;
  u32 uid, before;
  int r;
  if ((r = dn_folder_load(s, f))) return r;
  if (!(m = dn_msg_get(f, id))) return DN_ENOTFOUND;
  uid = m->uid;
  before = m->flags;
  if ((r = dn_msg_set_flags(s, f, id, set, clear))) return r;
  m = dn_msg_get(f, id);
  set = (m->flags & ~before) & DN_IMAP_SYNCED;
  clear = (before & ~m->flags) & DN_IMAP_SYNCED;
  if (uid && (set || clear) && dn_imap_folder_synced(s, f)) {
    char line[64];
    snprintf(line, sizeof line, "F %u %x %x", uid, set, clear);
    return journal_add(s, f, line);
  }
  return DN_OK;
}

int dn_imap_delete(DnStore *s, DnFolder *f, u32 id)
{
  DnMsg *m;
  u32 uid;
  int r;
  if ((r = dn_folder_load(s, f))) return r;
  if (!(m = dn_msg_get(f, id))) return DN_ENOTFOUND;
  uid = m->uid;
  if ((r = dn_msg_delete(s, f, id))) return r;
  if (dn_imap_folder_synced(s, f)) {
    char line[40];
    if (uid) { snprintf(line, sizeof line, "D %u", uid); return journal_add(s, f, line); }
    snprintf(line, sizeof line, "A %u", id);
    r = journal_drop(s, f, line);
    return r < 0 ? r : DN_OK;
  }
  return DN_OK;
}

static int move_or_copy(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid, int move)
{
  DnMsg *m;
  u32 uid, nid;
  int r, from_s, to_s, pending = 0;
  char line[64];
  if ((r = dn_folder_load(s, from))) return r;
  if (!(m = dn_msg_get(from, id))) return DN_ENOTFOUND;
  if (from == to) { if (newid) *newid = id; return DN_OK; }
  uid = m->uid;
  from_s = dn_imap_folder_synced(s, from);
  to_s = dn_imap_folder_synced(s, to);
  if (from_s && !uid && move) {           /* it hadn't gone up yet: it goes up from where it is now */
    snprintf(line, sizeof line, "A %u", id);
    if ((r = journal_drop(s, from, line)) < 0) return r;
    pending = r;
  }
  if ((r = move ? dn_msg_move(s, from, id, to, &nid) : dn_msg_copy(s, from, id, to, &nid))) return r;
  if (newid) *newid = nid;
  if (from_s && uid && to_s && from->account == to->account) {
    snprintf(line, sizeof line, "%c %u %u %u", move ? 'M' : 'C', uid, to->id, nid);
    return journal_add(s, from, line);
  }
  if (from_s && uid && move) { snprintf(line, sizeof line, "D %u", uid); if ((r = journal_add(s, from, line))) return r; }
  /* a folder of an IMAP account that the server hasn't got yet (made here, made there at the
     next sync) gets its messages by APPEND too */
  if (!to_s) {
    const DnAccount *ta = dn_account_get(s, to->account);
    to_s = ta && ta->kind == DN_ACC_IMAP && to->kind == FK_CUSTOM && !(to->fflags & (DN_FF_NOSYNC | DN_FF_NOSELECT));
  }
  if (to_s && (uid || pending || !from_s)) { snprintf(line, sizeof line, "A %u", nid); return journal_add(s, to, line); }
  return DN_OK;
}
int dn_imap_move(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid) { return move_or_copy(s, from, id, to, newid, 1); }
int dn_imap_copy(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid) { return move_or_copy(s, from, id, to, newid, 0); }

int dn_imap_append_later(DnStore *s, DnFolder *f, u32 id)
{
  char line[40];
  const DnAccount *a = dn_account_get(s, f->account);
  if (!dn_imap_folder_synced(s, f) && !(a && a->kind == DN_ACC_IMAP && f->kind == FK_CUSTOM && !(f->fflags & DN_FF_NOSYNC))) return DN_OK;
  snprintf(line, sizeof line, "A %u", id);
  return journal_add(s, f, line);
}

static int account_journal_add(DnStore *s, DnAccount *a, const char *line)
{
  const char *old = dn_kv_get(&a->kv, "imap.pending");
  DnBuf b;
  int r;
  dn_buf_init(&b);
  if (old && *old) { dn_buf_adds(&b, old); dn_buf_addc(&b, '\n'); }
  dn_buf_adds(&b, line);
  if (b.oom) return DN_ENOMEM;
  r = dn_kv_set(&a->kv, "imap.pending", b.p);
  dn_buf_free(&b);
  dn_store_touch(s);
  return r;
}

int dn_imap_folder_rename(DnStore *s, DnFolder *f, const char *name)
{
  DnAccount *a = dn_account_get(s, f->account);
  const char *sn = dn_kv_get(&f->kv, "server.name");
  int r;
  if (sn && *sn && a && a->kind == DN_ACC_IMAP && f->kind != FK_INBOX) {
    DnBuf l;
    dn_buf_init(&l);
    dn_buf_printf(&l, "R %u ", f->id);
    dn_buf_adds(&l, sn);
    if (l.oom) return DN_ENOMEM;
    r = account_journal_add(s, a, l.p);
    dn_buf_free(&l);
    if (r) return r;
  }
  return dn_folder_rename(s, f, name);
}

int dn_imap_folder_delete(DnStore *s, DnFolder *f)
{
  DnAccount *a = dn_account_get(s, f->account);
  const char *sn = dn_kv_get(&f->kv, "server.name");
  int r;
  if (sn && *sn && a && a->kind == DN_ACC_IMAP) {
    DnBuf l;
    int i;
    if (f->kind == FK_INBOX) return DN_EINVAL;
    dn_buf_init(&l);
    /* subfolders first (the server may refuse to delete a folder that has some) */
    for (i = 0; i < s->nfold; i++) {
      const char *cn = dn_kv_get(&s->fold[i]->kv, "server.name");
      if (s->fold[i] != f && s->fold[i]->account == f->account && cn && strlen(cn) > strlen(sn) && !strncmp(cn, sn, strlen(sn))) {
        dn_buf_clear(&l);
        dn_buf_adds(&l, "X ");
        dn_buf_adds(&l, cn);
        if (l.oom || (r = account_journal_add(s, a, l.p))) { dn_buf_free(&l); return l.oom ? DN_ENOMEM : r; }
      }
    }
    dn_buf_clear(&l);
    dn_buf_adds(&l, "X ");
    dn_buf_adds(&l, sn);
    if (l.oom) return DN_ENOMEM;
    r = account_journal_add(s, a, l.p);
    dn_buf_free(&l);
    if (r) return r;
  }
  return dn_folder_delete(s, f);
}

static void ops_free(DnImap *im)
{
  int i;
  for (i = 0; i < im->nops; i++) dn_free(im->ops[i].s);
  dn_free(im->ops);
  im->ops = NULL;
  im->nops = im->opi = 0;
}

/* a journal's text into im->ops */
static int ops_parse(DnImap *im, const char *text)
{
  const char *p = text;
  ops_free(im);
  if (!text) return DN_OK;
  while (*p && im->nops < MAX_OPS) {
    const char *e = strchr(p, '\n');
    size_t len = e ? (size_t)(e - p) : strlen(p);
    Op o;
    char line[1100];
    memset(&o, 0, sizeof o);
    if (len < sizeof line) {
      unsigned long a = 0, b = 0, c = 0;
      int ok = 0;
      memcpy(line, p, len);
      line[len] = 0;
      o.kind = line[0];
      switch (o.kind) {
      case 'F': ok = sscanf(line + 1, "%lu %lx %lx", &a, &b, &c) == 3; break;
      case 'M': case 'C': ok = sscanf(line + 1, "%lu %lu %lu", &a, &b, &c) == 3; break;
      case 'D': case 'A': ok = sscanf(line + 1, "%lu", &a) == 1; break;
      case 'R': ok = sscanf(line + 1, "%lu", &a) == 1 && strchr(line + 2, ' ') && (o.s = dn_strdup(strchr(line + 2, ' ') + 1)) != NULL; break;
      case 'X': ok = len > 2 && (o.s = dn_strdup(line + 2)) != NULL; break;
      }
      o.uid = (u32)a; o.a = (u32)b; o.b = (u32)c;
      if (ok) {
        Op *n = (Op *)dn_realloc(im->ops, (size_t)(im->nops + 1) * sizeof *n);
        if (!n) { dn_free(o.s); return DN_ENOMEM; }
        im->ops = n;
        im->ops[im->nops++] = o;
      } else dn_free(o.s);
    }
    p += len + (e ? 1 : 0);
  }
  return DN_OK;
}

/* ================================================================ session */

int dn_imap_new(DnStore *st, u32 account, DnNet *net, const DnAuth *auth, const DnImapOpts *o, DnImap **out)
{
  DnImap *im;
  DnAccount *a = dn_account_get(st, account);
  int r;
  *out = NULL;
  if (!a || a->kind != DN_ACC_IMAP) return DN_EINVAL;
  if (!(im = (DnImap *)dn_calloc(1, sizeof *im))) return DN_ENOMEM;
  im->st = st;
  im->acc = account;
  im->net = net;
  im->auth = auth;
  if (o) im->o = *o;
  if (!im->o.whole_max) im->o.whole_max = (u32)dn_kv_int(&a->kv, "imap.whole", 65536);
  if (!im->o.batch) im->o.batch = 50;
  if (!im->o.subscribed) im->o.subscribed = (int)dn_kv_int(&a->kv, "imap.subscribed", 0);
  if ((r = dn_server_of(a, "imap", &im->sv))) { dn_free(im); return r; }
  im->sv.ca_file = im->o.ca_file;
  dn_iread_init(&im->rd);
  dn_iresp_init(&im->resp);
  dn_buf_init(&im->cmd);
  dn_buf_init(&im->cont[0]);
  dn_buf_init(&im->cont[1]);
  dn_buf_init(&im->tmp);
  dn_buf_init(&im->tmp2);
  *out = im;
  return DN_OK;
}

static void folder_state_free(DnImap *im)
{
  dn_free(im->map); im->map = NULL; im->nmap = im->mapcap = 0;
  dn_free(im->seen); im->seen = NULL; im->nseen = im->seencap = 0;
  dn_free(im->nw); im->nw = NULL; im->nnw = im->nwcap = 0;
  dn_free(im->dels); im->dels = NULL; im->ndels = im->delcap = 0;
  ops_free(im);
}

static void list_free(DnImap *im)
{
  int i;
  for (i = 0; i < im->nle; i++) dn_free(im->le[i].name);
  dn_free(im->le);
  im->le = NULL;
  im->nle = im->lecap = 0;
}

static void wipe(DnBuf *b) { if (b->p) memset(b->p, 0, b->cap); dn_buf_clear(b); }

static void teardown(DnImap *im)
{
  if (im->c) { dn_conn_close(im->c); im->c = NULL; }
  im->lc = im->tlc = im->llc = im->flc = im->slc = im->olc = im->nlc = 0;
  im->sel = 0;
  im->idling = im->done_sent = im->changed = 0;
  im->qresync_on = 0;
  im->caps = 0;
  im->f = NULL;
  dn_iread_next(&im->rd);
  wipe(&im->cont[0]);
  wipe(&im->cont[1]);
  wipe(&im->cmd);
  folder_state_free(im);
  list_free(im);
  dn_free(im->fids); im->fids = NULL; im->nfids = 0;
  dn_free(im->mk); im->mk = NULL; im->nmk = im->mkcap = 0;
}

void dn_imap_free(DnImap *im)
{
  if (!im) return;
  teardown(im);
  dn_iread_free(&im->rd);
  dn_iresp_free(&im->resp);
  dn_buf_free(&im->cmd);
  dn_buf_free(&im->cont[0]);
  dn_buf_free(&im->cont[1]);
  dn_buf_free(&im->tmp);
  dn_buf_free(&im->tmp2);
  dn_free(im);
}

int dn_imap_queue(DnImap *im, int task, u32 folder, u32 msg)
{
  Task *k;
  if (im->nq >= MAX_QUEUE) return DN_ELIMIT;
  k = &im->q[im->nq++];
  memset(k, 0, sizeof *k);
  k->kind = task;
  k->folder = folder;
  k->msg = msg;
  return DN_OK;
}

int dn_imap_queue_search(DnImap *im, u32 folder, const char *words)
{
  int r;
  if (!words || !words[0] || strlen(words) >= sizeof im->q[0].words) return DN_EINVAL;
  if ((r = dn_imap_queue(im, DN_IMAP_SEARCH, folder, 0))) return r;
  strcpy(im->q[im->nq - 1].words, words);
  return DN_OK;
}
void dn_imap_search_result(const DnImap *im, u32 *matches, u32 *brought) { if (matches) *matches = im->found; if (brought) *brought = im->brought; }
int dn_imap_queue_structure(DnImap *im, u32 folder, u32 msg, DnBuf *out)
{
  int r = dn_imap_queue(im, DN_IMAP_STRUCTURE, folder, msg);
  if (!r) im->q[im->nq - 1].out = out;
  return r;
}

int dn_imap_queue_part(DnImap *im, u32 folder, u32 msg, const char *section, u32 off, u32 len, DnBuf *out)
{
  const char *p;
  int r;
  for (p = section; *p; p++) if (!((*p >= '0' && *p <= '9') || *p == '.' || (*p >= 'A' && *p <= 'Z'))) return DN_EINVAL;
  if (strlen(section) >= sizeof im->q[0].section) return DN_EINVAL;
  if ((r = dn_imap_queue(im, DN_IMAP_PART, folder, msg))) return r;
  strcpy(im->q[im->nq - 1].section, section);
  im->q[im->nq - 1].off = off;
  im->q[im->nq - 1].len = len;
  im->q[im->nq - 1].out = out;
  return DN_OK;
}

const char *dn_imap_error(const DnImap *im) { return im->err; }
u32 dn_imap_caps(const DnImap *im) { return im->caps; }
int dn_imap_idling(const DnImap *im) { return im->idling && im->nq == 1; }
const char *dn_imap_progress(const DnImap *im, u32 *done, u32 *total) { if (done) *done = im->done; if (total) *total = im->total; return im->what; }
u32 dn_imap_last_id(const DnImap *im) { return im->last_id; }
int dn_imap_new_mail(DnImap *im) { int n = im->newmail; im->newmail = 0; return n; }
u32 dn_imap_task_errors(const DnImap *im) { return im->refused; }

static DnFolder *folder_by_server_name(DnImap *im, const char *name)
{
  int i;
  for (i = 0; i < im->st->nfold; i++) {
    DnFolder *f = im->st->fold[i];
    const char *n;
    if (f->account != im->acc || !(n = dn_kv_get(&f->kv, "server.name"))) continue;
    if (!strcmp(n, name) || (!dn_casecmp(name, "INBOX") && !dn_casecmp(n, "INBOX"))) return f;
  }
  return NULL;
}

/* ---- logging in */
static int choose_auth(DnImap *im, int *mech)
{
  int m = im->auth && im->auth->mech ? im->auth->mech : im->sv.mech;
  if (m == DN_AUTH_AUTO) {
    if (im->auth && im->auth->token) m = DN_AUTH_XOAUTH2;
    else if (im->caps & IC_AUTH_PLAIN) m = DN_AUTH_PLAIN;
    else if (!(im->caps & IC_LOGINDISABLED)) m = DN_AUTH_USER;
    else if (im->caps & IC_AUTH_LOGIN) m = DN_AUTH_LOGIN;
    else return fail(im, DN_EPROTO, "the server offers no way of logging in that Dispatch knows");
  }
  if (m == DN_AUTH_USER && (im->caps & IC_LOGINDISABLED)) return fail(im, DN_EPROTO, "the server does not allow LOGIN");
  if (m == DN_AUTH_XOAUTH2 && !(im->auth && im->auth->token)) return fail(im, DN_EINVAL, "no OAuth token was given");
  if (m == DN_AUTH_APOP) m = DN_AUTH_PLAIN;
  *mech = m;
  return DN_OK;
}

static int start_auth(DnImap *im)
{
  int mech, r;
  const char *user = dn_auth_user(im->auth, &im->sv, dn_account_get(im->st, im->acc));
  const char *pass = im->auth && im->auth->pass ? im->auth->pass : "";
  if ((r = choose_auth(im, &mech))) return r;
  cmd_begin(im);
  wipe(&im->cont[0]);
  wipe(&im->cont[1]);
  switch (mech) {
  case DN_AUTH_USER:
    cmd_add(im, "LOGIN ");
    cmd_str(im, user);
    cmd_add(im, " ");
    cmd_str(im, pass);
    break;
  case DN_AUTH_PLAIN:
  case DN_AUTH_XOAUTH2:
    if (mech == DN_AUTH_PLAIN) r = dn_sasl_plain(user, pass, &im->cont[0]);
    else { r = dn_sasl_xoauth2(user, im->auth->token, &im->cont[0]); im->cont_empty = 1; }
    if (r) return r;
    cmd_add(im, mech == DN_AUTH_PLAIN ? "AUTHENTICATE PLAIN" : "AUTHENTICATE XOAUTH2");
    if (im->caps & IC_SASL_IR) { cmd_add(im, " "); dn_buf_add(&im->cmd, im->cont[0].p, im->cont[0].n); }
    else im->ncont = 1;
    break;
  case DN_AUTH_LOGIN:
    if ((r = dn_b64_of(user, &im->cont[0])) || (r = dn_b64_of(pass, &im->cont[1]))) return r;
    cmd_add(im, "AUTHENTICATE LOGIN");
    im->ncont = 2;
    break;
  }
  return cmd_go(im);
}

static int session_open(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->slc);
  im->err[0] = 0;
  im->logged_out = 0;
  im->text[0] = 0;
  im->tag[0] = 0;
  if ((r = dn_server_connect(im->net, &im->sv, &im->c))) return fail(im, r, NULL);
  PT_CALL(im->slc, r, dn_conn_ready(im->c, t));
  if (r) return fail(im, r, NULL);
  /* the greeting */
  PT_CALL(im->slc, r, dn_iread(im->c, &im->rd, t));
  if (r) return fail(im, r, NULL);
  if (dn_iresp_parse(im->rd.raw.p, im->rd.raw.n, &im->resp) || im->resp.kind != IR_UNTAGGED ||
      (im->resp.status != IS_OK && im->resp.status != IS_PREAUTH)) {
    snprintf(im->err, sizeof im->err, "%s is not an IMAP server or refused the connection: %.200s", im->sv.host, im->resp.text ? im->resp.text : "");
    dn_iread_next(&im->rd);
    return DN_EPROTO;
  }
  on_code(im);
  im->greeted_preauth = im->resp.status == IS_PREAUTH;
  dn_iread_next(&im->rd);
  if (!im->caps) {
    cmd_begin(im); cmd_add(im, "CAPABILITY");
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    WAIT_CMD(im->slc);
  }
  if (im->sv.tls == DN_TLS_STARTTLS && !im->c->tls) {
    if (im->greeted_preauth) return fail(im, DN_ETLS, "the server logged in before STARTTLS (refused: the connection would not be secure)");
    if (!(im->caps & IC_STARTTLS)) return fail(im, DN_ETLS, "the server does not offer STARTTLS, so the connection would not be secure");
    cmd_begin(im); cmd_add(im, "STARTTLS");
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    WAIT_CMD(im->slc);
    if (r) return fail(im, DN_ETLS, "the server refused STARTTLS");
    PT_CALL(im->slc, r, dn_conn_starttls(im->c, t));
    if (r) return fail(im, r, NULL);
    im->caps = 0;
    cmd_begin(im); cmd_add(im, "CAPABILITY");
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    WAIT_CMD(im->slc);
  }
  if (!im->c->tls) return fail(im, DN_ETLS, "the connection is not encrypted (Dispatch sends no password in the clear)");
  if (!im->greeted_preauth) {
    if ((r = start_auth(im))) { im->auth_failed = 1; return r < 0 ? r : DN_EPROTO; }
    WAIT_CMD(im->slc);
    wipe(&im->cont[0]);
    wipe(&im->cont[1]);
    wipe(&im->cmd);
    if (r) {
      im->auth_failed = 1;
      snprintf(im->err, sizeof im->err, "%s did not accept the user name or password: %.200s", im->sv.host, im->text);
      return DN_EPROTO;
    }
    if (im->resp.code[0] == 0 || strcmp(im->resp.code, "CAPABILITY")) {
      cmd_begin(im); cmd_add(im, "CAPABILITY");
      if ((r = cmd_go(im))) return fail(im, r, NULL);
      WAIT_CMD(im->slc);
    }
  }
  if ((im->caps & IC_QRESYNC) && (im->caps & IC_ENABLE)) {
    cmd_begin(im); cmd_add(im, "ENABLE QRESYNC");
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    WAIT_CMD(im->slc);
    im->qresync_on = r == DN_OK;
  }
  PT_END(im->slc);
  return DN_OK;
}

/* ---- SELECT of im->f, with UIDVALIDITY checked against what the folder kept */
static int select_folder(DnImap *im, int t, int qresync)
{
  int r;
  PT_BEGIN(im->olc);
  {
    const char *sn = dn_kv_get(&im->f->kv, "server.name");
    const char *ms = dn_kv_get(&im->f->kv, "imap.modseq");
    im->old_uv = (u32)dn_kv_int(&im->f->kv, "imap.uidvalidity", 0);
    dn_strlcpy(im->old_modseq, ms ? ms : "", sizeof im->old_modseq);
    im->uidvalidity = im->uidnext = 0;
    im->exists = 0;
    im->modseq[0] = 0;
    im->nomodseq = 0;
    im->sel = 0;
    cmd_begin(im);
    cmd_add(im, "SELECT ");
    cmd_str(im, sn ? sn : "INBOX");
    if (qresync && im->qresync_on && im->old_uv && im->old_modseq[0]) {
      char b[80];
      snprintf(b, sizeof b, " (QRESYNC (%u %s))", im->old_uv, im->old_modseq);
      cmd_add(im, b);
    } else if ((im->caps & IC_CONDSTORE) && !im->qresync_on) cmd_add(im, " (CONDSTORE)");
    im->fm = FM_NONE;
    if ((r = cmd_go(im))) return fail(im, r, NULL);
  }
  WAIT_CMD(im->olc);
  if (r == IM_NO) { snprintf(im->err, sizeof im->err, "%s could not open %s: %.200s", im->sv.host, im->f->name, im->text); im->refused++; im->olc = 0; return IM_NO; }
  im->sel = im->f->id;
  PT_END(im->olc);
  return DN_OK;
}

/* the folder's UIDs ready to look up */
static int build_map(DnImap *im)
{
  int i, r;
  im->nmap = 0;
  im->maxuid = 0;
  if ((r = dn_folder_load(im->st, im->f))) return r;
  for (i = 0; i < im->f->nmsg; i++) {
    DnMsg *m = &im->f->msg[i];
    if (!m->uid) continue;
    if (im->nmap == im->mapcap) {
      int cap = im->mapcap ? im->mapcap * 2 : 256;
      UidId *n = (UidId *)dn_realloc(im->map, (size_t)cap * sizeof *n);
      if (!n) return DN_ENOMEM;
      im->map = n;
      im->mapcap = cap;
    }
    im->map[im->nmap].uid = m->uid;
    im->map[im->nmap].id = m->id;
    im->nmap++;
    if (m->uid > im->maxuid) im->maxuid = m->uid;
  }
  if (im->nmap > 1) qsort(im->map, (size_t)im->nmap, sizeof *im->map, cmp_uidid);
  return DN_OK;
}

/* local messages whose UIDs are not in im->seen are gone from the server */
static void drop_unseen(DnImap *im)
{
  int i;
  if (im->nseen > 1) qsort(im->seen, (size_t)im->nseen, sizeof *im->seen, cmp_u32);
  for (i = im->nmap - 1; i >= 0; i--) {
    u32 key = im->map[i].uid;
    if (!im->nseen || !bsearch(&key, im->seen, (size_t)im->nseen, sizeof *im->seen, cmp_u32)) {
      dn_msg_delete(im->st, im->f, im->map[i].id);
      memmove(im->map + i, im->map + i + 1, (size_t)(im->nmap - i - 1) * sizeof *im->map);
      im->nmap--;
    }
  }
}

static void forget_server_copies(DnImap *im)
{
  int i;
  /* a new UIDVALIDITY: the UIDs kept mean nothing now; the copies go and come down again */
  for (i = im->nmap - 1; i >= 0; i--) dn_msg_delete(im->st, im->f, im->map[i].id);
  im->nmap = 0;
  im->maxuid = 0;
  im->lastuid = 0;
  im->old_modseq[0] = 0;
  dn_kv_set(&im->f->kv, "imap.modseq", NULL);
  dn_kv_set(&im->f->kv, "imap.lastuid", NULL);
}

/* ---- the journal sent */
static int push_ops(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->nlc);
  for (im->opi = 0; im->opi < im->nops; im->opi++) {
    if (im->ops[im->opi].kind == 'F') {
      if (im->ops[im->opi].a) {
        char b[40];
        cmd_begin(im);
        snprintf(b, sizeof b, "UID STORE %u +FLAGS.SILENT (", im->ops[im->opi].uid);
        cmd_add(im, b);
        dn_imap_flags_write(im->ops[im->opi].a, &im->cmd);
        cmd_add(im, ")");
        if ((r = cmd_go(im))) return fail(im, r, NULL);
        WAIT_CMD(im->nlc);
        if (r) im->refused++;
      }
      if (im->ops[im->opi].b) {
        char b[40];
        cmd_begin(im);
        snprintf(b, sizeof b, "UID STORE %u -FLAGS.SILENT (", im->ops[im->opi].uid);
        cmd_add(im, b);
        dn_imap_flags_write(im->ops[im->opi].b, &im->cmd);
        cmd_add(im, ")");
        if ((r = cmd_go(im))) return fail(im, r, NULL);
        WAIT_CMD(im->nlc);
        if (r) im->refused++;
      }
    } else if (im->ops[im->opi].kind == 'D') {
      if ((r = u32_push(&im->dels, &im->ndels, &im->delcap, im->ops[im->opi].uid, MAX_OPS))) return r;
    } else if (im->ops[im->opi].kind == 'M' || im->ops[im->opi].kind == 'C') {
      DnFolder *to = dn_folder_get(im->st, im->ops[im->opi].a);
      const char *tn = to ? dn_kv_get(&to->kv, "server.name") : NULL;
      if (!tn) {
        if (im->ops[im->opi].kind == 'M' && (r = u32_push(&im->dels, &im->ndels, &im->delcap, im->ops[im->opi].uid, MAX_OPS))) return r;
        continue;
      }
      {
        char b[40];
        int mv = im->ops[im->opi].kind == 'M' && (im->caps & IC_MOVE);
        cmd_begin(im);
        snprintf(b, sizeof b, "UID %s %u ", mv ? "MOVE" : "COPY", im->ops[im->opi].uid);
        cmd_add(im, b);
        cmd_str(im, tn);
        if ((r = cmd_go(im))) return fail(im, r, NULL);
      }
      WAIT_CMD(im->nlc);
      if (r) { im->refused++; continue; }
      {
        DnFolder *to2 = dn_folder_get(im->st, im->ops[im->opi].a);
        if (to2 && dn_folder_load(im->st, to2) == DN_OK && dn_msg_get(to2, im->ops[im->opi].b)) {
          u32 tuv = (u32)dn_kv_int(&to2->kv, "imap.uidvalidity", 0);
          if (im->copyuid_ok && (!tuv || tuv == im->copyuid_v)) dn_msg_set_uid(im->st, to2, im->ops[im->opi].b, im->copyuid_dst);
          else dn_msg_delete(im->st, to2, im->ops[im->opi].b);     /* its server copy comes down at that folder's sync */
        }
      }
      if (im->ops[im->opi].kind == 'M' && !(im->caps & IC_MOVE) && (r = u32_push(&im->dels, &im->ndels, &im->delcap, im->ops[im->opi].uid, MAX_OPS))) return r;
    } else if (im->ops[im->opi].kind == 'A') {
      DnMsg *m = dn_msg_get(im->f, im->ops[im->opi].uid);
      if (!m || m->uid) continue;
      dn_buf_clear(&im->tmp);
      if (dn_msg_read(im->st, im->f, m->id, &im->tmp)) { im->refused++; continue; }
      {
        char d[40];
        cmd_begin(im);
        cmd_add(im, "APPEND ");
        cmd_str(im, dn_kv_get(&im->f->kv, "server.name"));
        cmd_add(im, " (");
        dn_imap_flags_write(m->flags & DN_IMAP_SYNCED, &im->cmd);
        cmd_add(im, ") ");
        if (m->received) { internaldate_write(m->received, d); cmd_add(im, d); cmd_add(im, " "); }
        cmd_lit(im, im->tmp.p ? im->tmp.p : "", im->tmp.n);
        if ((r = cmd_go(im))) return fail(im, r, NULL);
      }
      WAIT_CMD(im->nlc);
      if (r) { im->refused++; continue; }
      if (im->appenduid_ok && im->appenduid_v == im->uidvalidity && dn_msg_get(im->f, im->ops[im->opi].uid)) {
        dn_msg_set_uid(im->st, im->f, im->ops[im->opi].uid, im->appenduid);
        map_insert(im, im->appenduid, im->ops[im->opi].uid);
        if (im->appenduid > im->lastuid) im->lastuid = im->appenduid;
      } else dn_msg_delete(im->st, im->f, im->ops[im->opi].uid);   /* the server's copy comes down below */
    }
  }
  if (im->ndels) {
    im->bi = 0;
    qsort(im->dels, (size_t)im->ndels, sizeof *im->dels, cmp_u32);
    while (im->bi < im->ndels) {
      im->bj = im->bi;
      cmd_begin(im);
      cmd_add(im, "UID STORE ");
      if ((r = dn_uidset_write(im->dels, im->ndels, &im->bi, 900, &im->cmd))) return r;
      cmd_add(im, " +FLAGS.SILENT (\\Deleted)");
      if ((r = cmd_go(im))) return fail(im, r, NULL);
      WAIT_CMD(im->nlc);
      if (r) { im->refused++; continue; }
      cmd_begin(im);
      if (im->caps & IC_UIDPLUS) {
        int from = im->bj;
        cmd_add(im, "UID EXPUNGE ");
        if ((r = dn_uidset_write(im->dels, im->ndels, &from, 900, &im->cmd))) return r;
      } else cmd_add(im, "EXPUNGE");
      if ((r = cmd_go(im))) return fail(im, r, NULL);
      WAIT_CMD(im->nlc);
      if (r) im->refused++;
    }
    im->ndels = 0;
  }
  PT_END(im->nlc);
  return DN_OK;
}

/* ---- one folder in step with the server */
static int sync_folder(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->flc);
  if (!(im->f = dn_folder_get(im->st, im->fid))) PT_EXIT(im->flc);
  dn_strlcpy(im->what, im->f->name, sizeof im->what);
  im->done = im->total = 0;
  im->nseen = im->nnw = 0;
  im->did_full = 0;
  if ((r = build_map(im))) return fail(im, r, NULL);
  im->lastuid = (u32)dn_kv_int(&im->f->kv, "imap.lastuid", 0);
  PT_CALL(im->flc, r, select_folder(im, t, 1));
  if (r < 0) return r;
  if (r == IM_NO) PT_EXIT(im->flc);
  if (!(im->f = dn_folder_get(im->st, im->fid))) PT_EXIT(im->flc);
  if (im->old_uv && im->uidvalidity != im->old_uv) {
    /* what the journal says about the old UIDs can't be done; messages waiting to go up still go */
    const char *pend = dn_kv_get(&im->f->kv, "imap.pending");
    if ((r = ops_parse(im, pend))) return r;
    {
      int i, k = 0;
      for (i = 0; i < im->nops; i++) if (im->ops[i].kind == 'A') im->ops[k++] = im->ops[i]; else dn_free(im->ops[i].s);
      im->nops = k;
    }
    forget_server_copies(im);
  } else if ((r = ops_parse(im, dn_kv_get(&im->f->kv, "imap.pending")))) return r;
  dn_kv_setint(&im->f->kv, "imap.uidvalidity", (long)im->uidvalidity);
  dn_kv_set(&im->f->kv, "imap.pending", NULL);
  dn_store_touch(im->st);
  /* our changes first */
  PT_CALL(im->flc, r, push_ops(im, t));
  if (r) return r;
  ops_free(im);
  if (!(im->f = dn_folder_get(im->st, im->fid))) PT_EXIT(im->flc);
  /* the server's changes to what we have */
  if (im->nmap && !(im->qresync_on && im->old_modseq[0] && im->old_uv == im->uidvalidity)) {
    char b[120];
    cmd_begin(im);
    if ((im->caps & IC_CONDSTORE) && im->old_modseq[0] && !im->nomodseq && im->old_uv == im->uidvalidity) {
      snprintf(b, sizeof b, "UID FETCH 1:%u (UID FLAGS%s) (CHANGEDSINCE %s)", im->maxuid, (im->caps & IC_GMAIL) ? " X-GM-LABELS" : "", im->old_modseq);
      im->fm = FM_NONE;
    } else {
      snprintf(b, sizeof b, "UID FETCH 1:%u (UID FLAGS%s)", im->maxuid, (im->caps & IC_GMAIL) ? " X-GM-LABELS" : "");
      im->fm = FM_FLAGS;
      im->did_full = 1;
    }
    cmd_add(im, b);
    {
      int fm = im->fm;
      if ((r = cmd_go(im))) return fail(im, r, NULL);
      im->fm = fm;
    }
    WAIT_CMD(im->flc);
    if (im->did_full && r == DN_OK) drop_unseen(im);
    if (r) im->refused++;
  }
  /* what is new */
  {
    char b[100];
    u32 from = DN_MAX(im->lastuid, im->maxuid) + 1;
    cmd_begin(im);
    snprintf(b, sizeof b, "UID FETCH %u:* (UID RFC822.SIZE INTERNALDATE)", from);
    cmd_add(im, b);
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    im->fm = FM_META;
    im->nnw = 0;
  }
  WAIT_CMD(im->flc);
  {
    /* sync.days: older ones stay on the server only */
    DnAccount *a = dn_account_get(im->st, im->acc);
    long days = a ? dn_kv_int(&a->kv, "sync.days", 0) : 0;
    DnTime now = im->o.now ? im->o.now() : 0;
    int i, k = 0;
    for (i = 0; i < im->nnw; i++) {
      if (im->nw[i].uid > im->lastuid) im->lastuid = im->nw[i].uid;
      if (days > 0 && now && im->nw[i].date && im->nw[i].date + (DnTime)days * 86400u < now) continue;
      im->nw[k++] = im->nw[i];
    }
    im->nnw = k;
    im->total = (u32)k;
  }
  /* small ones whole, then big ones' headers */
  for (im->bi = 0; im->bi < im->nnw;) {
    {
      u32 uids[64];
      int n = 0, whole = im->nw[im->bi].size <= im->o.whole_max, from = 0;
      while (im->bi < im->nnw && n < im->o.batch && n < 64 && (im->nw[im->bi].size <= im->o.whole_max) == whole) uids[n++] = im->nw[im->bi++].uid;
      qsort(uids, (size_t)n, sizeof *uids, cmp_u32);
      cmd_begin(im);
      cmd_add(im, "UID FETCH ");
      if ((r = dn_uidset_write(uids, n, &from, 100000, &im->cmd))) return r;
      cmd_add(im, whole ? " (UID FLAGS INTERNALDATE BODY.PEEK[]" : " (UID FLAGS INTERNALDATE BODY.PEEK[HEADER] BODYSTRUCTURE");
      if (im->caps & IC_GMAIL) cmd_add(im, " X-GM-LABELS");
      cmd_add(im, ")");
      if ((r = cmd_go(im))) return fail(im, r, NULL);
      im->fm = FM_BODY;
    }
    WAIT_CMD(im->flc);
    if (r) im->refused++;
    if (!(im->f = dn_folder_get(im->st, im->fid))) PT_EXIT(im->flc);
  }
  /* messages gone, when nothing above could tell */
  if (!im->did_full && im->exists != (u32)im->nmap && im->nmap) {
    cmd_begin(im);
    cmd_add(im, (im->caps & IC_ESEARCH) ? "UID SEARCH RETURN (ALL) ALL" : "UID SEARCH ALL");
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    im->search_on = 1;
    im->nseen = 0;
    WAIT_CMD(im->flc);
    if (r == DN_OK) drop_unseen(im);
  }
  if (!(im->f = dn_folder_get(im->st, im->fid))) PT_EXIT(im->flc);
  dn_kv_setint(&im->f->kv, "imap.uidnext", (long)im->uidnext);
  dn_kv_setint(&im->f->kv, "imap.lastuid", (long)im->lastuid);
  dn_kv_set(&im->f->kv, "imap.modseq", im->modseq[0] && !im->nomodseq ? im->modseq : NULL);
  dn_store_touch(im->st);
  dn_store_save(im->st);
  PT_END(im->flc);
  return DN_OK;
}

/* ---- the folder list */
static int cmp_le(const void *a, const void *b) { return strcmp(((const ListEnt *)a)->name, ((const ListEnt *)b)->name); }

static int kind_by_name(const char *last)
{
  static const struct { const char *n; int k; } t[] = {
    { "Sent", FK_SENT }, { "Sent Items", FK_SENT }, { "Sent Messages", FK_SENT }, { "Sent Mail", FK_SENT },
    { "Drafts", FK_DRAFTS }, { "Draft", FK_DRAFTS }, { "Trash", FK_DELETED }, { "Deleted Items", FK_DELETED },
    { "Deleted Messages", FK_DELETED }, { "Bin", FK_DELETED }, { "Junk", FK_JUNK }, { "Spam", FK_JUNK },
    { "Junk E-mail", FK_JUNK }, { "Junk Email", FK_JUNK }, { "Bulk Mail", FK_JUNK }, { "Archive", FK_ARCHIVE }, { "Archives", FK_ARCHIVE } };
  size_t i;
  for (i = 0; i < sizeof t / sizeof t[0]; i++) if (!dn_casecmp(last, t[i].n)) return t[i].k;
  return FK_CUSTOM;
}

static int apply_list(DnImap *im)
{
  DnStore *st = im->st;
  int i, r;
  u32 *listed = NULL;
  int nlisted = 0, cap = 0;
  if (im->nle > 1) qsort(im->le, (size_t)im->nle, sizeof *im->le, cmp_le);
  for (i = 0; i < im->nle; i++) if (!dn_casecmp(im->le[i].name, "INBOX") && im->le[i].delim) im->delim = im->le[i].delim;
  if (!im->delim) for (i = 0; i < im->nle; i++) if (im->le[i].delim) { im->delim = im->le[i].delim; break; }
  {
    DnAccount *a = dn_account_get(st, im->acc);
    char d[2];
    d[0] = im->delim ? im->delim : '/';
    d[1] = 0;
    if (a) dn_kv_set(&a->kv, "imap.delim", d);
  }
  for (i = 0; i < im->nle; i++) {
    ListEnt *e = &im->le[i];
    const char *last = e->name, *p;
    DnFolder *f;
    int kind = FK_CUSTOM;
    if (im->o.subscribed && !(e->attrs & LA_SUBSCRIBED) && dn_casecmp(e->name, "INBOX")) continue;
    if (e->delim) for (p = e->name; *p; p++) if (*p == e->delim && p[1]) last = p + 1;
    if (!dn_casecmp(e->name, "INBOX")) kind = FK_INBOX;
    else if (e->attrs & LA_SENT) kind = FK_SENT;
    else if (e->attrs & LA_DRAFTS) kind = FK_DRAFTS;
    else if (e->attrs & LA_TRASH) kind = FK_DELETED;
    else if (e->attrs & LA_JUNK) kind = FK_JUNK;
    else if (e->attrs & LA_ARCHIVE) kind = FK_ARCHIVE;
    else if (!im->any_special && (last == e->name || (!dn_ncasecmp(e->name, "INBOX", 5) && last == e->name + 6))) {
      dn_buf_clear(&im->tmp);
      if (!name_to_utf8(im, last, strlen(last), &im->tmp) && im->tmp.n) kind = kind_by_name(im->tmp.p);
    }
    f = folder_by_server_name(im, e->name);
    if (!f && kind != FK_CUSTOM) {
      DnFolder *std = dn_folder_of_kind(st, im->acc, kind);
      if (std && !dn_kv_get(&std->kv, "server.name")) f = std;
    }
    if (!f) {
      u32 parent = 0;
      if (last != e->name) {
        char *pn = dn_strndup(e->name, (size_t)(last - e->name - 1));
        DnFolder *pf = pn ? folder_by_server_name(im, pn) : NULL;
        dn_free(pn);
        if (pf) parent = pf->id;
      }
      dn_buf_clear(&im->tmp);
      if (name_to_utf8(im, last, strlen(last), &im->tmp) || !im->tmp.n) { dn_buf_clear(&im->tmp); dn_buf_adds(&im->tmp, last); }
      if (im->tmp.oom) { r = DN_ENOMEM; goto done; }
      if (kind != FK_CUSTOM && dn_folder_of_kind(st, im->acc, kind)) kind = FK_CUSTOM;
      if (!(f = dn_folder_add(st, im->acc, parent, im->tmp.p, kind))) { r = DN_ENOMEM; goto done; }
      if (e->attrs & (LA_ALL | LA_FLAGGED)) f->fflags |= DN_FF_NOSYNC;   /* Gmail's All Mail would be every message again */
    }
    if (dn_kv_set(&f->kv, "server.name", e->name)) { r = DN_ENOMEM; goto done; }
    if (e->attrs & LA_NOSELECT) f->fflags |= DN_FF_NOSELECT; else f->fflags &= ~(u32)DN_FF_NOSELECT;
    if ((r = u32_push(&listed, &nlisted, &cap, f->id, MAX_LIST + 10))) goto done;
  }
  /* folders the server no longer has; folders made here that it hasn't got yet */
  im->nmk = 0;
  {
    u32 *gone = NULL;
    int ngone = 0, gcap = 0, k;
    for (i = 0; i < st->nfold; i++) {
      DnFolder *f = st->fold[i];
      const char *sn;
      int found = 0;
      if (f->account != im->acc) continue;
      sn = dn_kv_get(&f->kv, "server.name");
      for (k = 0; k < nlisted; k++) if (listed[k] == f->id) found = 1;
      if (found) continue;
      if (sn) {
        if (f->kind == FK_CUSTOM) u32_push(&gone, &ngone, &gcap, f->id, MAX_LIST + 10);
        else {
          dn_kv_set(&f->kv, "server.name", NULL);
          dn_kv_set(&f->kv, "imap.uidvalidity", NULL);
          dn_kv_set(&f->kv, "imap.lastuid", NULL);
          dn_kv_set(&f->kv, "imap.modseq", NULL);
        }
      } else if (f->kind == FK_CUSTOM && !(f->fflags & DN_FF_NOSYNC)) u32_push(&im->mk, &im->nmk, &im->mkcap, f->id, MAX_LIST);
    }
    for (k = 0; k < ngone; k++) { DnFolder *f = dn_folder_get(st, gone[k]); if (f) dn_folder_delete(st, f); }
    dn_free(gone);
  }
  r = DN_OK;
done:
  dn_free(listed);
  dn_store_touch(st);
  return r;
}

/* the name a folder made here gets on the server */
static int server_name_for(DnImap *im, DnFolder *f, DnBuf *out)
{
  DnFolder *p = f->parent ? dn_folder_get(im->st, f->parent) : NULL;
  const char *pn = p ? dn_kv_get(&p->kv, "server.name") : NULL;
  dn_buf_clear(out);
  if (pn) { dn_buf_adds(out, pn); dn_buf_addc(out, im->delim ? im->delim : '/'); }
  if (name_from_utf8(im, f->name, out)) return DN_ENOMEM;
  return out->oom ? DN_ENOMEM : DN_OK;
}

static int list_folders(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->llc);
  dn_strlcpy(im->what, "", sizeof im->what);
  /* renames and deletions made here */
  {
    DnAccount *a = dn_account_get(im->st, im->acc);
    if ((r = ops_parse(im, a ? dn_kv_get(&a->kv, "imap.pending") : NULL))) return r;
    if (a) { dn_kv_set(&a->kv, "imap.pending", NULL); dn_store_touch(im->st); }
  }
  for (im->opi = 0; im->opi < im->nops; im->opi++) {
    if (im->ops[im->opi].kind == 'R') {
      DnFolder *f = dn_folder_get(im->st, im->ops[im->opi].uid);
      if (!f || server_name_for(im, f, &im->tmp)) continue;
      cmd_begin(im);
      cmd_add(im, "RENAME ");
      cmd_str(im, im->ops[im->opi].s);
      cmd_add(im, " ");
      cmd_str(im, im->tmp.p);
    } else if (im->ops[im->opi].kind == 'X') {
      cmd_begin(im);
      cmd_add(im, "DELETE ");
      cmd_str(im, im->ops[im->opi].s);
    } else continue;
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    WAIT_CMD(im->llc);
    if (r) im->refused++;
    else if (im->ops[im->opi].kind == 'R') {
      DnFolder *f = dn_folder_get(im->st, im->ops[im->opi].uid);
      if (f && !server_name_for(im, f, &im->tmp)) dn_kv_set(&f->kv, "server.name", im->tmp.p);
    }
  }
  ops_free(im);
  list_free(im);
  im->any_special = 0;
  cmd_begin(im);
  cmd_add(im, (im->caps & IC_SPECIAL_USE) ? "LIST \"\" \"*\" RETURN (SPECIAL-USE)" : "LIST \"\" \"*\"");
  if ((r = cmd_go(im))) return fail(im, r, NULL);
  im->list_mode = 1;
  WAIT_CMD(im->llc);
  if (r) return fail(im, DN_EPROTO, "the server would not list its folders");
  if (im->o.subscribed) {
    cmd_begin(im);
    cmd_add(im, "LSUB \"\" \"*\"");
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    im->list_mode = 2;
    WAIT_CMD(im->llc);
  }
  if ((r = apply_list(im))) return fail(im, r, NULL);
  list_free(im);
  /* new folders made here go up */
  for (im->mki = 0; im->mki < im->nmk; im->mki++) {
    {
      DnFolder *f = dn_folder_get(im->st, im->mk[im->mki]);
      if (!f || server_name_for(im, f, &im->tmp2)) continue;
      cmd_begin(im);
      cmd_add(im, "CREATE ");
      cmd_str(im, im->tmp2.p);
      if ((r = cmd_go(im))) return fail(im, r, NULL);
    }
    WAIT_CMD(im->llc);
    if (r) { im->refused++; continue; }
    {
      DnFolder *f = dn_folder_get(im->st, im->mk[im->mki]);
      if (f && !server_name_for(im, f, &im->tmp2)) dn_kv_set(&f->kv, "server.name", im->tmp2.p);
    }
  }
  dn_store_save(im->st);
  PT_END(im->llc);
  return DN_OK;
}

/* ---- the tasks */
static int task_sync(DnImap *im, int t, int all)
{
  int r;
  PT_BEGIN(im->tlc);
  if (all || im->q[0].kind == DN_IMAP_FOLDERS) {
    PT_CALL(im->tlc, r, list_folders(im, t));
    if (r) return r;
  }
  if (im->q[0].kind == DN_IMAP_FOLDERS) PT_EXIT(im->tlc);
  dn_free(im->fids);
  im->fids = NULL;
  im->nfids = 0;
  {
    int i, cap = 0;
    for (i = 0; i < im->st->nfold; i++) {
      DnFolder *f = im->st->fold[i];
      if (f->account != im->acc || !dn_kv_get(&f->kv, "server.name") || (f->fflags & DN_FF_NOSELECT)) continue;
      if (all ? (f->fflags & DN_FF_NOSYNC) != 0 : f->id != im->q[0].folder) continue;
      if ((r = u32_push(&im->fids, &im->nfids, &cap, f->id, MAX_LIST))) return r;
    }
    /* the Inbox first */
    for (i = 1; i < im->nfids; i++) {
      DnFolder *f = dn_folder_get(im->st, im->fids[i]);
      if (f && f->kind == FK_INBOX) { u32 x = im->fids[0]; im->fids[0] = im->fids[i]; im->fids[i] = x; }
    }
  }
  for (im->fi = 0; im->fi < im->nfids; im->fi++) {
    im->fid = im->fids[im->fi];
    PT_CALL(im->tlc, r, sync_folder(im, t));
    if (r) return r;
  }
  PT_END(im->tlc);
  return DN_OK;
}

static int task_message(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->tlc);
  im->fid = im->q[0].folder;
  if (!(im->f = dn_folder_get(im->st, im->fid)) || dn_folder_load(im->st, im->f) || !dn_msg_get(im->f, im->q[0].msg) || !dn_msg_get(im->f, im->q[0].msg)->uid) {
    snprintf(im->err, sizeof im->err, "the message is not on the server");
    im->refused++;
    PT_EXIT(im->tlc);
  }
  im->last_id = im->q[0].msg;
  im->q[0].msg = dn_msg_get(im->f, im->q[0].msg)->uid;   /* from here on the task holds the UID */
  if (im->sel != im->fid) {
    PT_CALL(im->tlc, r, select_folder(im, t, 0));
    if (r < 0) return r;
    if (r == IM_NO) PT_EXIT(im->tlc);
    if (!(im->f = dn_folder_get(im->st, im->fid))) PT_EXIT(im->flc);
    if (im->old_uv && im->old_uv != im->uidvalidity) {
      snprintf(im->err, sizeof im->err, "%s changed on the server: it is synced again", im->f->name);
      dn_imap_queue(im, DN_IMAP_SYNC_FOLDER, im->fid, 0);
      im->sel = 0;
      PT_EXIT(im->tlc);
    }
  }
  {
    char b[120];
    Task *k = &im->q[0];
    cmd_begin(im);
    if (k->kind == DN_IMAP_FETCH) { snprintf(b, sizeof b, "UID FETCH %u (UID BODY.PEEK[])", k->msg); im->fm = FM_WHOLE; }
    else if (k->kind == DN_IMAP_STRUCTURE) { snprintf(b, sizeof b, "UID FETCH %u (UID BODYSTRUCTURE)", k->msg); im->fm = FM_STRUCT; }
    else if (k->len) { snprintf(b, sizeof b, "UID FETCH %u (UID BODY.PEEK[%s]<%u.%u>)", k->msg, k->section, k->off, k->len); im->fm = FM_PART; }
    else { snprintf(b, sizeof b, "UID FETCH %u (UID BODY.PEEK[%s])", k->msg, k->section); im->fm = FM_PART; }
    cmd_add(im, b);
    {
      int fm = im->fm;
      if ((r = cmd_go(im))) return fail(im, r, NULL);
      im->fm = fm;
    }
  }
  WAIT_CMD(im->tlc);
  if (r) { snprintf(im->err, sizeof im->err, "%s: %.200s", im->sv.host, im->text); im->refused++; }
  PT_END(im->tlc);
  return DN_OK;
}

/* (round 3) More Results on the Server: UID SEARCH, then the headers of the matches not here */
static int task_search(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->tlc);
  im->found = im->brought = 0;
  im->fid = im->q[0].folder;
  if (!(im->f = dn_folder_get(im->st, im->fid)) || !dn_kv_get(&im->f->kv, "server.name") || dn_folder_load(im->st, im->f)) {
    snprintf(im->err, sizeof im->err, "the folder is not on the server");
    im->refused++;
    PT_EXIT(im->tlc);
  }
  if ((r = build_map(im))) return fail(im, r, NULL);
  if (im->sel != im->fid) {
    PT_CALL(im->tlc, r, select_folder(im, t, 0));
    if (r < 0) return r;
    if (r == IM_NO) PT_EXIT(im->tlc);
    if (!(im->f = dn_folder_get(im->st, im->fid))) PT_EXIT(im->tlc);
    if (im->old_uv && im->old_uv != im->uidvalidity) {
      snprintf(im->err, sizeof im->err, "%s changed on the server: it is synced again", im->f->name);
      dn_imap_queue(im, DN_IMAP_SYNC_FOLDER, im->fid, 0);
      im->sel = 0;
      PT_EXIT(im->tlc);
    }
  }
  {
    const char *p;
    int wide = 0;
    for (p = im->q[0].words; *p; p++) if ((unsigned char)*p >= 0x80) wide = 1;
    cmd_begin(im);
    cmd_add(im, wide ? "UID SEARCH CHARSET UTF-8 TEXT " : "UID SEARCH TEXT ");
    cmd_str(im, im->q[0].words);
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    im->search_on = 1;
    im->nseen = 0;
  }
  WAIT_CMD(im->tlc);
  im->search_on = 0;
  if (r) { snprintf(im->err, sizeof im->err, "%s: %.200s", im->sv.host, im->text); im->refused++; PT_EXIT(im->tlc); }
  im->found = (u32)im->nseen;
  {
    /* the ones not here, newest first, at most DN_IMAP_SEARCH_MAX */
    int i, k = 0;
    qsort(im->seen, (size_t)im->nseen, sizeof *im->seen, cmp_u32);
    for (i = 0; i < im->nseen; i++) if (map_find(im, im->seen[i]) < 0) im->seen[k++] = im->seen[i];
    if (k > DN_IMAP_SEARCH_MAX) { memmove(im->seen, im->seen + (k - DN_IMAP_SEARCH_MAX), DN_IMAP_SEARCH_MAX * sizeof *im->seen); k = DN_IMAP_SEARCH_MAX; }
    im->nseen = k;
    im->bi = 0;
    im->total = (u32)k; im->done = 0;
  }
  while (im->bi < im->nseen) {
    {
      u32 uids[64];
      int n = 0, from = 0;
      while (im->bi < im->nseen && n < 64) uids[n++] = im->seen[im->bi++];
      qsort(uids, (size_t)n, sizeof *uids, cmp_u32);
      cmd_begin(im);
      cmd_add(im, "UID FETCH ");
      if ((r = dn_uidset_write(uids, n, &from, 100000, &im->cmd))) return r;
      cmd_add(im, " (UID FLAGS INTERNALDATE BODY.PEEK[HEADER] BODYSTRUCTURE)");
      if ((r = cmd_go(im))) return fail(im, r, NULL);
      im->fm = FM_BODY;
    }
    WAIT_CMD(im->tlc);
    if (r) im->refused++;
    if (!(im->f = dn_folder_get(im->st, im->fid))) PT_EXIT(im->tlc);
  }
  im->brought = im->done;
  im->newmail = 0;                 /* old mail found, not new mail */
  dn_store_save(im->st);
  PT_END(im->tlc);
  return DN_OK;
}

static int idle_poll(DnImap *im, int t)
{
  int r;
  DnTime now = im->o.now ? im->o.now() : 0;
  if (im->idling && !im->done_sent && (im->changed || im->nq > 1 || (now && im->idle_since && now - im->idle_since > 25 * 60))) {
    if ((r = dn_conn_puts(im->c, "DONE\r\n"))) return fail(im, r, NULL);
    im->done_sent = 1;
  }
  r = cmd_poll(im, t);
  if (r == DN_ETIMEDOUT && !im->done_sent) { im->err[0] = 0; return DN_EAGAIN; }
  return r;
}

static int task_idle(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->tlc);
  im->fid = im->q[0].folder;
  if (!im->fid) { DnFolder *in = dn_folder_of_kind(im->st, im->acc, FK_INBOX); im->fid = in ? in->id : 0; im->q[0].folder = im->fid; }
  if (!(im->f = dn_folder_get(im->st, im->fid)) || !dn_kv_get(&im->f->kv, "server.name")) PT_EXIT(im->tlc);
  if (im->sel != im->fid) {
    PT_CALL(im->tlc, r, select_folder(im, t, 0));
    if (r < 0) return r;
    if (r == IM_NO) PT_EXIT(im->tlc);
  }
  im->changed = 0;
  if (!(im->caps & IC_IDLE)) {
    /* no IDLE: a NOOP now and then, with a clock; without one, nothing to wait for */
    if (!im->o.now) PT_EXIT(im->tlc);
    im->last_noop = im->o.now();
    for (;;) {
      im->tlc = __LINE__; /* fall through */ case __LINE__:
      r = DN_OK;
      if (im->nq > 1) break;
      if (im->o.now() - im->last_noop < 120) return DN_EAGAIN;
      cmd_begin(im);
      cmd_add(im, "NOOP");
      if ((r = cmd_go(im))) return fail(im, r, NULL);
      im->idling = 1;
      WAIT_CMD(im->tlc);
      im->idling = 0;
      im->last_noop = im->o.now();
      if (im->changed) break;
    }
  } else {
    cmd_begin(im);
    im->tag[0] = 'I';
    memmove(im->cmd.p, im->tag, strlen(im->tag));
    cmd_add(im, "IDLE");
    im->done_sent = 0;
    im->idle_since = im->o.now ? im->o.now() : 0;
    if ((r = cmd_go(im))) return fail(im, r, NULL);
    PT_CALL(im->tlc, r, idle_poll(im, t));
    im->idling = 0;
    im->done_sent = 0;
    if (r < 0) return r;
    im->idle_since = 0;
  }
  /* what to do next: news synced, then IDLE again unless the session is ending */
  {
    int i, ending = 0;
    for (i = 1; i < im->nq; i++) if (im->q[i].kind == DN_IMAP_LOGOUT) ending = 1;
    if (r == IM_NO) ending = 1;
    if (!ending && im->nq < MAX_QUEUE) dn_imap_queue(im, DN_IMAP_IDLE, im->fid, 0);
    if (im->changed && im->nq < MAX_QUEUE) {
      Task k;
      memset(&k, 0, sizeof k);
      k.kind = DN_IMAP_SYNC_FOLDER;
      k.folder = im->fid;
      memmove(im->q + 2, im->q + 1, (size_t)(im->nq - 1) * sizeof *im->q);
      im->q[1] = k;
      im->nq++;
    }
    im->changed = 0;
  }
  PT_END(im->tlc);
  return DN_OK;
}

static int task_logout(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->tlc);
  cmd_begin(im);
  cmd_add(im, "LOGOUT");
  if ((r = cmd_go(im))) return fail(im, r, NULL);
  PT_CALL(im->tlc, r, cmd_poll(im, t));
  im->logged_out = 1;
  PT_END(im->tlc);
  return DN_OK;
}

static int run_task(DnImap *im, int t)
{
  switch (im->q[0].kind) {
  case DN_IMAP_SYNC: return task_sync(im, t, 1);
  case DN_IMAP_FOLDERS: return task_sync(im, t, 0);
  case DN_IMAP_SYNC_FOLDER: return task_sync(im, t, 0);
  case DN_IMAP_FETCH: case DN_IMAP_PART: case DN_IMAP_STRUCTURE: return task_message(im, t);
  case DN_IMAP_IDLE: return task_idle(im, t);
  case DN_IMAP_LOGOUT: return task_logout(im, t);
  case DN_IMAP_SEARCH: return task_search(im, t);
  }
  return DN_OK;
}

static int session(DnImap *im, int t)
{
  int r;
  PT_BEGIN(im->lc);
  if (!im->nq) return DN_OK;
  im->auth_failed = 0;
  PT_CALL(im->lc, r, session_open(im, t));
  if (r) return r < 0 ? r : DN_EPROTO;
  for (;;) {
    im->lc = __LINE__; /* fall through */ case __LINE__:
    if (!im->nq) return DN_OK;
    PT_CALL(im->lc, r, run_task(im, t));
    if (r) return r < 0 ? r : DN_EPROTO;
    im->tlc = 0;
    memmove(im->q, im->q + 1, (size_t)(im->nq - 1) * sizeof *im->q);
    im->nq--;
    if (im->logged_out) {
      dn_conn_close(im->c);
      im->c = NULL;
      im->lc = 0;
      im->sel = 0;
      return im->nq ? DN_EAGAIN : DN_OK;
    }
  }
  PT_END(im->lc);
  return DN_OK;
}

int dn_imap_step(DnImap *im, int timeout_ms)
{
  int r = session(im, timeout_ms);
  if (r != DN_OK && r != DN_EAGAIN) {
    if (!im->err[0]) snprintf(im->err, sizeof im->err, "%s: %s", im->sv.host, dn_strerror(r));
    teardown(im);
    if (im->auth_failed) im->nq = 0;    /* a wrong password isn't tried again and again */
    dn_store_save(im->st);
  }
  return r;
}

/* ================================================================ BODYSTRUCTURE */

static void bs_str(const DnIVal *v, char *out, size_t cap, int lower)
{
  size_t i, n;
  out[0] = 0;
  if (!v || (v->type != IV_STR && v->type != IV_ATOM)) return;
  n = v->len < cap - 1 ? v->len : cap - 1;
  for (i = 0; i < n; i++) out[i] = lower ? (char)dn_lower((unsigned char)v->s[i]) : v->s[i];
  out[n] = 0;
}

/* name=... in a (key value key value) list */
static const DnIVal *bs_param(const DnIResp *r, const DnIVal *pl, const char *key)
{
  int k;
  const DnIVal *v;
  for (k = 0; (v = dn_ikid(r, pl, k)) != NULL; k += 2) if (dn_ival_is(v, key)) return dn_ikid(r, pl, k + 1);
  return NULL;
}

static void bs_walk(const DnIResp *r, const DnIVal *b, const char *sec, int depth, DnIPart *parts, int max, int *count)
{
  const DnIVal *first = dn_ikid(r, b, 0);
  if (!b || b->type != IV_LIST || depth > 20 || !first) return;
  if (first->type == IV_LIST) {          /* multipart: its parts, then the subtype */
    int k;
    const DnIVal *v;
    for (k = 0; (v = dn_ikid(r, b, k)) != NULL && v->type == IV_LIST; k++) {
      char s[32];
      if (sec[0]) snprintf(s, sizeof s, "%s.%d", sec, k + 1); else snprintf(s, sizeof s, "%d", k + 1);
      if (strlen(s) >= sizeof s - 1) return;
      bs_walk(r, v, s, depth + 1, parts, max, count);
    }
    return;
  }
  if (*count >= max) return;
  {
    DnIPart *p = &parts[(*count)++];
    char sub[48];
    const DnIVal *nm, *disp = NULL;
    int ext;
    memset(p, 0, sizeof *p);
    dn_strlcpy(p->section, sec[0] ? sec : "1", sizeof p->section);
    bs_str(first, p->type, sizeof p->type, 1);
    bs_str(dn_ikid(r, b, 1), sub, sizeof sub, 1);
    if (strlen(p->type) + strlen(sub) + 2 <= sizeof p->type) { strcat(p->type, "/"); strcat(p->type, sub); }
    bs_str(dn_ikid(r, b, 5), p->encoding, sizeof p->encoding, 1);
    dn_ival_u32(dn_ikid(r, b, 6), &p->size);
    ext = 7;
    if (!strncmp(p->type, "text/", 5)) ext = 8;
    else if (!strcmp(p->type, "message/rfc822")) ext = 10;
    disp = dn_ikid(r, b, ext + 1);
    nm = NULL;
    if (disp && disp->type == IV_LIST) {
      if (dn_ival_is(dn_ikid(r, disp, 0), "attachment")) p->attachment = 1;
      nm = bs_param(r, dn_ikid(r, disp, 1), "filename");
    }
    if (!nm) nm = bs_param(r, dn_ikid(r, b, 2), "name");
    if (nm && (nm->type == IV_STR || nm->type == IV_ATOM)) {
      char *dec = dn_header_decode(nm->s, nm->len);
      if (dec) { dn_strlcpy(p->name, dec, sizeof p->name); dn_free(dec); }
    }
    if (strncmp(p->type, "text/", 5) && strncmp(p->type, "multipart/", 10)) p->attachment = 1;
    if (!strncmp(p->type, "text/", 5) && p->name[0]) p->attachment = 1;
  }
}

int dn_imap_structure(const char *text, size_t n, DnIPart *parts, int max, int *count)
{
  DnIResp r;
  DnBuf b;
  const DnIVal *bs;
  int e;
  *count = 0;
  dn_buf_init(&b);
  if (n && text[0] == '*') dn_buf_add(&b, text, n);
  else { dn_buf_adds(&b, "* 1 FETCH (BODYSTRUCTURE "); dn_buf_add(&b, text, n); dn_buf_adds(&b, ")\r\n"); }
  if (b.oom) return DN_ENOMEM;
  dn_iresp_init(&r);
  if ((e = dn_iresp_parse(b.p, b.n, &r)) == DN_OK) {
    if ((bs = dn_ifetch_get(&r, "BODYSTRUCTURE")) != NULL) bs_walk(&r, bs, "", 0, parts, max, count);
    else e = DN_EFORMAT;
  }
  dn_iresp_free(&r);
  dn_buf_free(&b);
  return e;
}
