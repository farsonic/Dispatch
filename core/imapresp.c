/* imapresp.c - IMAP responses read and parsed (imapresp.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "imapresp.h"

/* ---------------------------------------------------------------- reading off the wire */

void dn_iread_init(DnIRead *rd)
{
  memset(rd, 0, sizeof *rd);
  dn_buf_init(&rd->raw);
  dn_buf_init(&rd->line);
}

void dn_iread_free(DnIRead *rd)
{
  dn_buf_free(&rd->raw);
  dn_buf_free(&rd->line);
}

void dn_iread_next(DnIRead *rd)
{
  dn_buf_clear(&rd->raw);
  rd->lit_need = 0;
  rd->have = 0;
}

/* a line ending in {n} or {n+}: n, else -1 */
static long literal_at_end(const char *s, size_t n)
{
  size_t i;
  unsigned long v = 0;
  int digits = 0;
  if (n < 3 || s[n - 1] != '}') return -1;
  i = n - 1;
  if (i && s[i - 1] == '+') i--;
  while (i && s[i - 1] >= '0' && s[i - 1] <= '9') { i--; digits++; }
  if (!digits || digits > 10 || !i || s[i - 1] != '{') return -1;
  for (; s[i] >= '0' && s[i] <= '9'; i++) v = v * 10 + (unsigned long)(s[i] - '0');
  if (v > DN_IMAP_MAX_LITERAL) return -2;
  return (long)v;
}

int dn_iread(DnConn *c, DnIRead *rd, int timeout_ms)
{
  int r;
  if (rd->have) return DN_OK;
  for (;;) {
    if (rd->lit_need) {
      size_t before = rd->raw.n;
      if (rd->raw.n + rd->lit_need > DN_IMAP_MAX_RESP) return DN_ELIMIT;
      r = dn_conn_read(c, &rd->raw, rd->lit_need, timeout_ms);
      if (rd->raw.oom) return DN_ENOMEM;
      if (r == DN_OK) rd->lit_need = 0;
      else {
        size_t got = rd->raw.n - before;
        rd->lit_need -= got < rd->lit_need ? (u32)got : rd->lit_need;
        return r;
      }
    }
    if ((r = dn_conn_line(c, &rd->line, DN_IMAP_MAX_LINE, timeout_ms))) return r;
    if (rd->raw.n + rd->line.n + 2 > DN_IMAP_MAX_RESP) return DN_ELIMIT;
    dn_buf_add(&rd->raw, rd->line.p, rd->line.n);
    dn_buf_add(&rd->raw, "\r\n", 2);
    if (rd->raw.oom) return DN_ENOMEM;
    {
      long lit = literal_at_end(rd->line.p ? rd->line.p : "", rd->line.n);
      if (lit == -2) return DN_ELIMIT;
      if (lit < 0) { rd->have = 1; return DN_OK; }
      rd->lit_need = (u32)lit;
    }
  }
}

/* ---------------------------------------------------------------- parsing */

typedef struct { const char *p, *end; DnIResp *r; } P;

void dn_iresp_init(DnIResp *r)
{
  memset(r, 0, sizeof *r);
  r->codev = r->args = -1;
}

void dn_iresp_free(DnIResp *r)
{
  dn_free(r->text);
  dn_free(r->v);
  dn_free(r->strs);
  dn_iresp_init(r);
}

static int node(P *ps, int type, const char *s, u32 len)
{
  DnIResp *r = ps->r;
  if (r->nv >= DN_IMAP_MAX_VALUES) return DN_ELIMIT;
  if (r->nv == r->vcap) {
    int cap = r->vcap ? r->vcap * 2 : 32;
    DnIVal *n = (DnIVal *)dn_realloc(r->v, (size_t)cap * sizeof *n);
    if (!n) return DN_ENOMEM;
    r->v = n;
    r->vcap = cap;
  }
  r->v[r->nv].type = type;
  r->v[r->nv].s = s;
  r->v[r->nv].len = len;
  r->v[r->nv].first = r->v[r->nv].next = -1;
  r->v[r->nv].nkid = 0;
  return r->nv++;
}

static void skip_sp(P *ps) { while (ps->p < ps->end && *ps->p == ' ') ps->p++; }

static int is_digits(const char *s, u32 n)
{
  u32 i;
  if (!n) return 0;
  for (i = 0; i < n; i++) if (s[i] < '0' || s[i] > '9') return 0;
  return 1;
}

static int value(P *ps, int depth, int stop_bracket);

/* values up to ')' (in_list), ']' (stop_bracket) or the end of the line, as kids of list */
static int values(P *ps, int list, int depth, int in_list, int stop_bracket)
{
  int last = -1;
  for (;;) {
    int k;
    skip_sp(ps);
    if (ps->p >= ps->end) return in_list || stop_bracket ? DN_EFORMAT : DN_OK;
    if (in_list && *ps->p == ')') { ps->p++; return DN_OK; }
    if (stop_bracket && *ps->p == ']') return DN_OK;
    if (*ps->p == '\r' || *ps->p == '\n') return in_list || stop_bracket ? DN_EFORMAT : DN_OK;
    if ((k = value(ps, depth, stop_bracket)) < 0) return k;
    if (last < 0) ps->r->v[list].first = k; else ps->r->v[last].next = k;
    last = k;
    ps->r->v[list].nkid++;
  }
}

static int value(P *ps, int depth, int stop_bracket)
{
  DnIResp *r = ps->r;
  const char *s = ps->p;
  if (depth > DN_IMAP_MAX_DEPTH) return DN_ELIMIT;
  if (*s == '(') {
    int k = node(ps, IV_LIST, s, 0), e;
    if (k < 0) return k;
    ps->p++;
    if ((e = values(ps, k, depth + 1, 1, 0))) return e;
    return k;
  }
  if (*s == '"') {
    char *o = r->strs + r->nstrs, *start = o;
    ps->p++;
    while (ps->p < ps->end && *ps->p != '"') {
      if (*ps->p == '\r' || *ps->p == '\n') return DN_EFORMAT;
      if (*ps->p == '\\' && ps->p + 1 < ps->end) ps->p++;
      *o++ = *ps->p++;
    }
    if (ps->p >= ps->end) return DN_EFORMAT;
    ps->p++;
    r->nstrs += (size_t)(o - start) + 1;
    *o = 0;
    return node(ps, IV_STR, start, (u32)(o - start));
  }
  if (*s == '{') {
    unsigned long n = 0;
    int digits = 0;
    const char *q = s + 1;
    while (q < ps->end && *q >= '0' && *q <= '9' && digits < 11) { n = n * 10 + (unsigned long)(*q - '0'); q++; digits++; }
    if (q < ps->end && *q == '+') q++;
    if (!digits || q >= ps->end || *q != '}') return DN_EFORMAT;
    q++;
    if (q < ps->end && *q == '\r') q++;
    if (q >= ps->end || *q != '\n') return DN_EFORMAT;
    q++;
    if (n > (unsigned long)(ps->end - q)) return DN_EFORMAT;
    ps->p = q + n;
    return node(ps, IV_STR, q, (u32)n);
  }
  /* an atom: up to a space, a paren, the line's end; a [...] section inside it is taken whole
     (with its spaces and parens), and a <partial> after it */
  {
    int bd = 0;
    while (ps->p < ps->end) {
      char ch = *ps->p;
      if (ch == '\r' || ch == '\n') break;
      if (bd) {
        if (ch == '[') bd++;
        else if (ch == ']' && --bd == 0) {
          ps->p++;
          if (ps->p < ps->end && *ps->p == '<') {
            while (ps->p < ps->end && *ps->p != '>' && *ps->p != '\r' && *ps->p != '\n') ps->p++;
            if (ps->p < ps->end && *ps->p == '>') ps->p++;
          }
          continue;
        }
        ps->p++;
        continue;
      }
      if (ch == ' ' || ch == '(' || ch == ')' || ch == '"' || (ch == '{' && ps->p > s)) break;
      if (ch == ']' && stop_bracket) break;
      if (ch == '[') bd = 1;
      ps->p++;
    }
    if (bd) return DN_EFORMAT;
    if (ps->p == s) return DN_EFORMAT;
    {
      u32 len = (u32)(ps->p - s);
      if (len == 3 && dn_ncasecmp(s, "NIL", 3) == 0) return node(ps, IV_NIL, s, len);
      return node(ps, is_digits(s, len) ? IV_NUM : IV_ATOM, s, len);
    }
  }
}

/* a word (tag, keyword) up to a space: upper-cased into out */
static int word(P *ps, char *out, size_t cap, int stop_bracket)
{
  size_t k = 0;
  const char *s = ps->p;
  while (ps->p < ps->end && *ps->p != ' ' && *ps->p != '\r' && *ps->p != '\n' && !(stop_bracket && *ps->p == ']')) {
    if (k + 1 < cap) out[k++] = (char)dn_upper((unsigned char)*ps->p);
    ps->p++;
  }
  out[k] = 0;
  return ps->p > s ? DN_OK : DN_EFORMAT;
}

static int rest_text(P *ps)
{
  const char *s = ps->p;
  while (ps->p < ps->end && *ps->p != '\r' && *ps->p != '\n') ps->p++;
  if (!(ps->r->text = dn_strndup(s, (size_t)(ps->p - s)))) return DN_ENOMEM;
  return DN_OK;
}

static int status_of(const char *k)
{
  if (!strcmp(k, "OK")) return IS_OK;
  if (!strcmp(k, "NO")) return IS_NO;
  if (!strcmp(k, "BAD")) return IS_BAD;
  if (!strcmp(k, "BYE")) return IS_BYE;
  if (!strcmp(k, "PREAUTH")) return IS_PREAUTH;
  return IS_NONE;
}

/* resp-text: an optional [CODE args] and text */
static int resp_text(P *ps)
{
  int e;
  skip_sp(ps);
  if (ps->p < ps->end && *ps->p == '[') {
    ps->p++;
    if ((e = word(ps, ps->r->code, sizeof ps->r->code, 1))) return e;
    if ((ps->r->codev = node(ps, IV_LIST, ps->p, 0)) < 0) return ps->r->codev;
    if ((e = values(ps, ps->r->codev, 1, 0, 1))) return e;
    if (ps->p >= ps->end || *ps->p != ']') return DN_EFORMAT;
    ps->p++;
    skip_sp(ps);
  }
  return rest_text(ps);
}

int dn_iresp_parse(const char *raw, size_t n, DnIResp *r)
{
  P ps;
  int e;
  char w[32];
  dn_iresp_free(r);
  ps.p = raw;
  ps.end = raw + n;
  ps.r = r;
  if (!n) return DN_EFORMAT;
  if (!(r->strs = (char *)dn_alloc(n + 1))) return DN_ENOMEM;
  r->strscap = n + 1;
  if ((r->args = node(&ps, IV_LIST, raw, 0)) < 0) return r->args;
  if (*ps.p == '+') {
    r->kind = IR_CONT;
    ps.p++;
    skip_sp(&ps);
    return rest_text(&ps);
  }
  if (*ps.p == '*') {
    r->kind = IR_UNTAGGED;
    ps.p++;
    if (ps.p >= ps.end || *ps.p != ' ') return DN_EFORMAT;
    skip_sp(&ps);
    if ((e = word(&ps, w, sizeof w, 0))) return e;
    if (is_digits(w, (u32)strlen(w))) {
      unsigned long v = 0;
      const char *q = w;
      if (strlen(w) > 10) return DN_EFORMAT;
      for (; *q; q++) v = v * 10 + (unsigned long)(*q - '0');
      if (v > 0xFFFFFFFFul) return DN_EFORMAT;
      r->has_num = 1;
      r->num = (u32)v;
      skip_sp(&ps);
      if ((e = word(&ps, r->key, sizeof r->key, 0))) return e;
      return values(&ps, r->args, 1, 0, 0);
    }
    if ((r->status = status_of(w)) != IS_NONE) return resp_text(&ps);
    dn_strlcpy(r->key, w, sizeof r->key);
    return values(&ps, r->args, 1, 0, 0);
  }
  r->kind = IR_TAGGED;
  {
    size_t k = 0;
    while (ps.p < ps.end && *ps.p != ' ' && *ps.p != '\r' && *ps.p != '\n') {
      if (k + 1 < sizeof r->tag) r->tag[k++] = *ps.p;
      ps.p++;
    }
    r->tag[k] = 0;
    if (!k) return DN_EFORMAT;
  }
  skip_sp(&ps);
  if ((e = word(&ps, w, sizeof w, 0))) return e;
  if ((r->status = status_of(w)) == IS_NONE || r->status == IS_PREAUTH) return DN_EFORMAT;
  return resp_text(&ps);
}

/* ---------------------------------------------------------------- walking */

const DnIVal *dn_ival(const DnIResp *r, int i) { return i >= 0 && i < r->nv ? &r->v[i] : NULL; }

const DnIVal *dn_ikid(const DnIResp *r, const DnIVal *list, int k)
{
  int i;
  if (!list || list->type != IV_LIST) return NULL;
  for (i = list->first; i >= 0 && k > 0; i = r->v[i].next) k--;
  return dn_ival(r, i);
}

int dn_ival_is(const DnIVal *v, const char *atom)
{
  size_t n = strlen(atom);
  return v && (v->type == IV_ATOM || v->type == IV_STR || v->type == IV_NUM) && v->len == n && dn_ncasecmp(v->s, atom, n) == 0;
}

int dn_ival_u32(const DnIVal *v, u32 *out)
{
  unsigned long x = 0;
  u32 i;
  if (!v || v->type != IV_NUM || v->len > 10) return DN_EFORMAT;
  for (i = 0; i < v->len; i++) x = x * 10 + (unsigned long)(v->s[i] - '0');
  if (x > 0xFFFFFFFFul) return DN_EFORMAT;
  *out = (u32)x;
  return DN_OK;
}

char *dn_ival_dup(const DnIVal *v)
{
  if (!v || v->type == IV_NIL || v->type == IV_LIST) return dn_strdup("");
  return dn_strndup(v->s, v->len);
}

const DnIVal *dn_ifetch_get(const DnIResp *r, const char *name)
{
  const DnIVal *list = dn_ikid(r, dn_ival(r, r->args), 0);
  int i;
  if (!list || list->type != IV_LIST) return NULL;
  for (i = list->first; i >= 0; i = r->v[i].next) {
    int vi = r->v[i].next;
    if (vi < 0) break;
    if (dn_ival_is(&r->v[i], name)) return &r->v[vi];
    i = vi;
  }
  return NULL;
}

/* ---------------------------------------------------------------- uid sets */

static int num_at(const char **p, const char *end, u32 *out)
{
  unsigned long v = 0;
  int d = 0;
  if (*p < end && **p == '*') { (*p)++; *out = 0xFFFFFFFFu; return DN_OK; }
  while (*p < end && **p >= '0' && **p <= '9') {
    v = v * 10 + (unsigned long)(**p - '0');
    if (v > 0xFFFFFFFFul) return DN_EFORMAT;
    (*p)++;
    d++;
  }
  if (!d) return DN_EFORMAT;
  *out = (u32)v;
  return DN_OK;
}

int dn_uidset_parse(const char *s, size_t n, DnUidSet *out)
{
  const char *p = s, *end = s + n;
  int cap = 0;
  out->r = NULL;
  out->n = 0;
  while (p < end) {
    u32 a, b;
    if (num_at(&p, end, &a)) goto bad;
    b = a;
    if (p < end && *p == ':') { p++; if (num_at(&p, end, &b)) goto bad; }
    if (out->n >= DN_UIDSET_MAX) { dn_uidset_free(out); return DN_ELIMIT; }
    if (out->n == cap) {
      int nc = cap ? cap * 2 : 8;
      u32 (*nr)[2] = (u32 (*)[2])dn_realloc(out->r, (size_t)nc * sizeof *nr);
      if (!nr) { dn_uidset_free(out); return DN_ENOMEM; }
      out->r = nr;
      cap = nc;
    }
    out->r[out->n][0] = a < b ? a : b;
    out->r[out->n][1] = a < b ? b : a;
    out->n++;
    if (p < end && *p == ',') { p++; if (p == end) goto bad; continue; }
    if (p != end) goto bad;
  }
  return DN_OK;
bad:
  dn_uidset_free(out);
  return DN_EFORMAT;
}

void dn_uidset_free(DnUidSet *u) { dn_free(u->r); u->r = NULL; u->n = 0; }

int dn_uidset_has(const DnUidSet *u, u32 uid)
{
  int i;
  for (i = 0; i < u->n; i++) if (uid >= u->r[i][0] && uid <= u->r[i][1]) return 1;
  return 0;
}

u32 dn_uidset_count(const DnUidSet *u)
{
  u32 t = 0;
  int i;
  for (i = 0; i < u->n; i++) {
    u32 k = u->r[i][1] - u->r[i][0] + 1;
    if (k == 0 || t + k < t) return 0xFFFFFFFFu;
    t += k;
  }
  return t;
}

u32 dn_uidset_nth(const DnUidSet *u, u32 k)
{
  int i;
  for (i = 0; i < u->n; i++) {
    u32 len = u->r[i][1] - u->r[i][0];
    if (k <= len) return u->r[i][0] + k;
    k -= len + 1;
  }
  return 0;
}

int dn_uidset_write(const u32 *uids, int n, int *from, size_t max, DnBuf *out)
{
  int i = *from;
  size_t start = out->n;
  while (i < n) {
    int j = i;
    char tmp[32];
    while (j + 1 < n && uids[j + 1] == uids[j] + 1) j++;
    if (j > i) snprintf(tmp, sizeof tmp, "%s%u:%u", out->n > start ? "," : "", uids[i], uids[j]);
    else snprintf(tmp, sizeof tmp, "%s%u", out->n > start ? "," : "", uids[i]);
    if (out->n > start && out->n - start + strlen(tmp) > max) break;
    if (dn_buf_adds(out, tmp)) return DN_ENOMEM;
    i = j + 1;
  }
  *from = i;
  return DN_OK;
}
