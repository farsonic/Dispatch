/* search.c - see search.h. The language is MailCraft's (crates/model/src/search.rs; see
 * Licenses.txt), rewritten in C.
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "search.h"
#include "charset.h"
#include "datetime.h"

#define MAX_QUERY 2000
#define MAX_TERMS 64

enum { QF_FROM = 1, QF_TO = 2, QF_CC = 4, QF_SUBJECT = 8, QF_BODY = 16, QF_ATTACH = 32, QF_ALL = 63 };
enum { Q_WORDS, Q_ADDRESS, Q_CATEGORY, Q_ATTACH, Q_UNREAD, Q_READ, Q_FLAGGED, Q_PINNED, Q_IMPORTANCE,
       Q_BEFORE, Q_AFTER, Q_ON, Q_RECEIVED, Q_SPAN, Q_NEVER };
enum { SP_TODAY, SP_YESTERDAY, SP_THIS_WEEK, SP_LAST_WEEK, SP_THIS_MONTH, SP_LAST_MONTH, SP_THIS_YEAR };
#define NOYEAR 100000L      /* a day given as month*100+day + NOYEAR*2: this year's */
#define NODAY (-100000L)

typedef struct Term {
  int kind, neg, fields, imp;
  char *text;              /* folded words joined by single spaces, an address, or a category */
  long lo, hi;             /* days (Q_BEFORE/AFTER/ON use lo); for Q_RECEIVED: NODAY = open */
  int lo_in, hi_in;        /* the range's ends in it */
} Term;

struct DnQuery { Term t[MAX_TERMS]; int n; DnBuf scratch, field; };

/* text folded and cut into words, joined by one space: "Re: Café-Budget" -> "re cafe budget" */
static void words(const char *s, size_t n, DnBuf *out)
{
  DnBuf f;
  size_t i;
  int sp = 0;
  dn_buf_init(&f);
  dn_fold(s, n, &f);
  dn_buf_clear(out);
  for (i = 0; i < f.n; i++) {
    u8 c = (u8)f.p[i];
    int word = c >= 0x80 || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z');
    if (!word) { sp = 1; continue; }
    if (sp && out->n) dn_buf_addc(out, ' ');
    sp = 0;
    dn_buf_addc(out, c);
  }
  dn_buf_free(&f);
  if (out->p) out->p[out->n] = 0;
}

static int is_address(const char *v)
{
  const char *at = strchr(v, '@');
  return at && at > v && at[1] && !strchr(at + 1, '@') && !strchr(v, ' ') && strchr(at + 1, '.') && at[strlen(at) - 1] != '.';
}

/* a day: a whole date, or M/D of the year the search is made in */
static long parse_day(const char *v)
{
  long d = dn_day_parse(v, strlen(v));
  int m = 0, dd = 0, k = 0;
  const char *p = v;
  if (d != NODAY) return d;
  while (*p >= '0' && *p <= '9' && k < 3) m = m * 10 + (*p++ - '0'), k++;
  if (!k || *p != '/') return NODAY;
  p++;
  k = 0;
  while (*p >= '0' && *p <= '9' && k < 3) dd = dd * 10 + (*p++ - '0'), k++;
  if (!k || *p || m < 1 || m > 12 || dd < 1 || dd > 31) return NODAY;
  return NOYEAR * 2 + m * 100 + dd;
}
/* a day as it was given, now that the year is known (NODAY: that year hasn't got it) */
static long day_now(long d, const DnMatchEnv *env)
{
  DnTm tm;
  int m, dd;
  if (d < NOYEAR) return d;
  dn_time_split(env->now, env->tzoff, &tm);
  m = (int)((d - NOYEAR * 2) / 100);
  dd = (int)((d - NOYEAR * 2) % 100);
  if (dd > dn_days_in_month(tm.year, m)) return NODAY;
  return dn_days_from_civil(tm.year, m, dd);
}

static int span_of(const char *v)
{
  static const char *const n[] = { "today", "yesterday", "this week", "last week", "this month", "last month", "this year" };
  int i;
  for (i = 0; i < 7; i++) if (!dn_casecmp(v, n[i])) return i;
  return -1;
}

static int set_text(Term *t, const char *s)
{
  return (t->text = dn_strdup(s)) ? DN_OK : DN_ENOMEM;
}

/* key:value as a keyword term; 0 if it isn't one (then it is text) */
static int keyword(DnQuery *q, Term *t, const char *key, const char *v)
{
  char k[16];
  size_t i;
  if (!*v || strlen(key) >= sizeof k) return 0;
  for (i = 0; key[i]; i++) k[i] = (char)dn_lower((u8)key[i]);
  k[i] = 0;
  if (!strcmp(k, "from") || !strcmp(k, "to") || !strcmp(k, "cc")) {
    t->fields = k[0] == 'f' ? QF_FROM : k[0] == 't' ? QF_TO : QF_CC;
    if (is_address(v)) {
      DnBuf a;
      dn_buf_init(&a);
      for (i = 0; v[i]; i++) dn_buf_addc(&a, dn_lower((u8)v[i]));
      t->kind = Q_ADDRESS;
      t->text = dn_buf_take(&a);
      return t->text ? 1 : -1;
    }
    t->kind = Q_WORDS;
    words(v, strlen(v), &q->scratch);
    return set_text(t, dn_buf_str(&q->scratch)) ? -1 : 1;
  }
  if (!strcmp(k, "subject") || !strcmp(k, "body") || !strcmp(k, "attachment") || !strcmp(k, "attachments")) {
    t->kind = Q_WORDS;
    t->fields = k[0] == 's' ? QF_SUBJECT : k[0] == 'b' ? QF_BODY : QF_ATTACH;
    words(v, strlen(v), &q->scratch);
    return set_text(t, dn_buf_str(&q->scratch)) ? -1 : 1;
  }
  if (!strcmp(k, "category") || !strcmp(k, "categories")) {
    t->kind = Q_CATEGORY;
    words(v, strlen(v), &q->scratch);
    return set_text(t, dn_buf_str(&q->scratch)) ? -1 : 1;
  }
  if (!strcmp(k, "has") || !strcmp(k, "hasattachment") || !strcmp(k, "hasattachments")) {
    if (dn_casecmp(v, "attachment") && dn_casecmp(v, "attachments") && dn_casecmp(v, "yes") && dn_casecmp(v, "true")) return 0;
    t->kind = Q_ATTACH;
    return 1;
  }
  if (!strcmp(k, "is")) {
    if (!dn_casecmp(v, "unread")) t->kind = Q_UNREAD;
    else if (!dn_casecmp(v, "read")) t->kind = Q_READ;
    else if (!dn_casecmp(v, "flagged")) t->kind = Q_FLAGGED;
    else if (!dn_casecmp(v, "pinned")) t->kind = Q_PINNED;
    else if (!dn_casecmp(v, "important")) { t->kind = Q_IMPORTANCE; t->imp = DN_IMP_HIGH; }
    else return 0;
    return 1;
  }
  if (!strcmp(k, "importance")) {
    t->kind = Q_IMPORTANCE;
    if (!dn_casecmp(v, "high")) t->imp = DN_IMP_HIGH;
    else if (!dn_casecmp(v, "low")) t->imp = DN_IMP_LOW;
    else if (!dn_casecmp(v, "normal")) t->imp = DN_IMP_NORMAL;
    else return 0;
    return 1;
  }
  if (!strcmp(k, "before") || !strcmp(k, "after") || !strcmp(k, "on") || !strcmp(k, "sent")) {
    long d = parse_day(v);
    if (d == NODAY) return 0;
    t->kind = k[0] == 'b' ? Q_BEFORE : k[0] == 'a' ? Q_AFTER : Q_ON;
    t->lo = d;
    return 1;
  }
  if (!strcmp(k, "received")) {
    const char *dots = strstr(v, "..");
    int sp = span_of(v);
    t->kind = Q_RECEIVED;
    t->lo = t->hi = NODAY;
    t->lo_in = t->hi_in = 1;
    if (sp >= 0) { t->kind = Q_SPAN; t->imp = sp; return 1; }
    if (dots) {
      char a[24], b[24];
      size_t la = (size_t)(dots - v);
      if (la >= sizeof a || strlen(dots + 2) >= sizeof b) return 0;
      memcpy(a, v, la); a[la] = 0;
      strcpy(b, dots + 2);
      if ((t->lo = parse_day(a)) == NODAY || (t->hi = parse_day(b)) == NODAY) return 0;
      return 1;
    }
    if (v[0] == '>' || v[0] == '<') {
      int ge = v[0] == '>', eq = v[1] == '=';
      long d = parse_day(v + 1 + eq);
      if (d == NODAY) return 0;
      if (ge) { t->lo = d; t->lo_in = eq; } else { t->hi = d; t->hi_in = eq; }
      return 1;
    }
    if ((t->lo = parse_day(v)) == NODAY) return 0;
    t->hi = t->lo;
    return 1;
  }
  return 0;
}

int dn_query_parse(const char *qs, DnQuery **out)
{
  DnQuery *q;
  const char *p = qs, *end;
  int r = DN_OK;
  *out = NULL;
  if (!(q = (DnQuery *)dn_calloc(1, sizeof *q))) return DN_ENOMEM;
  dn_buf_init(&q->scratch);
  dn_buf_init(&q->field);
  end = qs + (strlen(qs) > MAX_QUERY ? MAX_QUERY : strlen(qs));
  while (p < end && q->n < MAX_TERMS && r == DN_OK) {
    DnBuf tok, key;
    int neg = 0, quoted = 0, k;
    Term *t = &q->t[q->n];
    while (p < end && dn_is_space((u8)*p)) p++;
    if (p >= end) break;
    if (*p == '-' && p + 1 < end && !dn_is_space((u8)p[1])) { neg = 1; p++; }
    dn_buf_init(&tok);
    dn_buf_init(&key);
    /* a word, or key:value, or "a phrase"; key:"quoted value"; "key: value" */
    if (*p == '"') {
      quoted = 1;
      p++;
      while (p < end && *p != '"') { if (*p == '\\' && p + 1 < end) p++; dn_buf_addc(&tok, *p++); }
      if (p < end) p++;
    } else {
      while (p < end && !dn_is_space((u8)*p) && *p != ':' && *p != '"') dn_buf_addc(&tok, *p++);
      if (p < end && *p == ':' && tok.n) {
        dn_buf_add(&key, tok.p, tok.n);
        dn_buf_clear(&tok);
        p++;
        while (p < end && *p == ' ') p++;     /* "from: ada" */
        if (p < end && *p == '"') {
          p++;
          while (p < end && *p != '"') { if (*p == '\\' && p + 1 < end) p++; dn_buf_addc(&tok, *p++); }
          if (p < end) p++;
        } else while (p < end && !dn_is_space((u8)*p)) dn_buf_addc(&tok, *p++);
      } else while (p < end && !dn_is_space((u8)*p)) dn_buf_addc(&tok, *p++);
    }
    if (tok.oom || key.oom) { r = DN_ENOMEM; dn_buf_free(&tok); dn_buf_free(&key); break; }
    memset(t, 0, sizeof *t);
    t->neg = neg;
    k = 0;
    if (key.n && !quoted) k = keyword(q, t, dn_buf_str(&key), dn_buf_str(&tok));
    if (k < 0) r = DN_ENOMEM;
    else if (k == 0) {
      /* text: "key:value" not known is searched as it was typed */
      DnBuf all;
      dn_buf_init(&all);
      if (key.n) { dn_buf_add(&all, key.p, key.n); dn_buf_addc(&all, ':'); }
      dn_buf_add(&all, tok.p ? tok.p : "", tok.n);
      memset(t, 0, sizeof *t);
      t->neg = neg;
      t->kind = Q_WORDS;
      t->fields = QF_ALL;
      words(dn_buf_str(&all), all.n, &q->scratch);
      dn_buf_free(&all);
      if (!q->scratch.n) { dn_buf_free(&tok); dn_buf_free(&key); continue; }   /* "-" or "@" alone asks for nothing */
      if (set_text(t, dn_buf_str(&q->scratch))) r = DN_ENOMEM;
    }
    if (r == DN_OK && t->kind == Q_WORDS && !t->text[0]) { dn_free(t->text); t->text = NULL; }
    else if (r == DN_OK) q->n++;
    dn_buf_free(&tok);
    dn_buf_free(&key);
  }
  if (r) { dn_query_free(q); return r; }
  *out = q;
  return DN_OK;
}

void dn_query_free(DnQuery *q)
{
  int i;
  if (!q) return;
  for (i = 0; i < q->n; i++) dn_free(q->t[i].text);
  dn_buf_free(&q->scratch);
  dn_buf_free(&q->field);
  dn_free(q);
}

int dn_query_terms(const DnQuery *q) { return q ? q->n : 0; }
void dn_query_words(const char *s, size_t n, DnBuf *out) { words(s, n, out); }
u32 dn_word_key(const char *w, size_t n)
{
  u32 h = 2166136261u;
  size_t i;
  for (i = 0; i < n; i++) { h ^= (u8)w[i]; h *= 16777619u; }
  return h ^ (u32)n;
}
int dn_query_index_keys(const DnQuery *q, u32 *keys, int max)
{
  int i, k = 0;
  for (i = 0; q && i < q->n && k < max; i++) {
    const Term *t = &q->t[i];
    size_t w = 0;
    if (t->kind != Q_WORDS || t->neg || !t->text) continue;
    while (t->text[w] && t->text[w] != ' ') w++;
    if (w < 3) continue;
    keys[k++] = dn_word_key(t->text, w >= 4 ? 4 : 3);
  }
  return k;
}
int dn_query_wants_body(const DnQuery *q)
{
  int i;
  for (i = 0; q && i < q->n; i++) if (q->t[i].kind == Q_WORDS && (q->t[i].fields & (QF_BODY | QF_ATTACH))) return 1;
  return 0;
}

/* does the phrase (folded words) start a word in text (folded words)? */
static int has_words(DnQuery *q, const char *text, const char *phrase)
{
  const char *p, *h;
  size_t pl = strlen(phrase);
  words(text, strlen(text), &q->field);
  h = dn_buf_str(&q->field);
  for (p = h; (p = strstr(p, phrase)); p++) if (p == h || p[-1] == ' ') return pl > 0;
  return 0;
}

/* one of the addresses in a list as dn_summarize writes them ("Name <a@b>, c@d") is addr */
static int list_has(const char *list, const char *addr)
{
  size_t al = strlen(addr);
  const char *p = list;
  while (*p) {
    const char *e = strstr(p, ", "), *lt, *gt;
    size_t len = e ? (size_t)(e - p) : strlen(p);
    lt = (const char *)memchr(p, '<', len);
    gt = lt ? (const char *)memchr(lt, '>', len - (size_t)(lt - p)) : NULL;
    if (lt && gt) { if ((size_t)(gt - lt - 1) == al && !dn_ncasecmp(lt + 1, addr, al)) return 1; }
    else if (len == al && !dn_ncasecmp(p, addr, al)) return 1;
    if (!e) break;
    p = e + 2;
  }
  return 0;
}

static int term_hit(DnQuery *q, Term *t, const DnMsg *m, const DnMatchEnv *env)
{
  long day = dn_local_day(m->date, env ? env->tzoff : 0);
  long rday = dn_local_day(m->received ? m->received : m->date, env ? env->tzoff : 0);
  switch (t->kind) {
  case Q_WORDS:
    if ((t->fields & QF_FROM) && (has_words(q, m->from_name, t->text) || has_words(q, m->from_addr, t->text))) return 1;
    if ((t->fields & (QF_TO | QF_CC)) && has_words(q, m->rcpt, t->text)) return 1;
    if ((t->fields & QF_SUBJECT) && has_words(q, m->subject, t->text)) return 1;
    if (t->fields & QF_BODY) {
      if (env && env->body) { if (has_words(q, env->body, t->text)) return 1; }
      else if (has_words(q, m->preview, t->text)) return 1;
    }
    if ((t->fields & QF_ATTACH) && env && env->attnames && has_words(q, env->attnames, t->text)) return 1;
    return 0;
  case Q_ADDRESS:
    if (t->fields & QF_FROM) return dn_casecmp(m->from_addr, t->text) == 0;
    return list_has(m->rcpt, t->text);
  case Q_CATEGORY: {
    int i;
    if (!env || !env->store) return 0;
    for (i = 0; i < DN_MAX_CATS; i++)
      if ((m->cats & (1u << i)) && env->store->cat[i].name) {
        words(env->store->cat[i].name, strlen(env->store->cat[i].name), &q->field);
        if (strstr(dn_buf_str(&q->field), t->text)) return 1;
      }
    return 0;
  }
  case Q_ATTACH: return (m->flags & MF_ATTACH) != 0;
  case Q_UNREAD: return !(m->flags & MF_READ);
  case Q_READ: return (m->flags & MF_READ) != 0;
  case Q_FLAGGED: return (m->flags & MF_FLAGGED) && !(m->flags & MF_COMPLETE);
  case Q_PINNED: return (m->flags & MF_PINNED) != 0;
  case Q_IMPORTANCE: return DN_MSG_IMP(m) == t->imp;
  case Q_BEFORE: case Q_AFTER: case Q_ON: {
    long d;
    if (!env && t->lo >= NOYEAR) return 0;
    d = env ? day_now(t->lo, env) : t->lo;
    if (d == NODAY || !m->date) return 0;
    return t->kind == Q_BEFORE ? day < d : t->kind == Q_AFTER ? day > d : day == d;
  }
  case Q_RECEIVED: {
    long lo = t->lo, hi = t->hi;
    if (!env && (lo >= NOYEAR || hi >= NOYEAR)) return 0;
    if (env) { if (lo != NODAY) lo = day_now(lo, env); if (hi != NODAY) hi = day_now(hi, env); }
    if ((t->lo != NODAY && lo == NODAY) || (t->hi != NODAY && hi == NODAY)) return 0;   /* 2/29 in a year without one */
    if (lo != NODAY && (t->lo_in ? rday < lo : rday <= lo)) return 0;
    if (hi != NODAY && (t->hi_in ? rday > hi : rday >= hi)) return 0;
    return 1;
  }
  case Q_SPAN: {
    long today, lo, hi;
    DnTm tm;
    if (!env || !env->now) return 0;
    today = dn_local_day(env->now, env->tzoff);
    dn_time_split(env->now, env->tzoff, &tm);
    switch (t->imp) {
    case SP_TODAY: lo = hi = today; break;
    case SP_YESTERDAY: lo = hi = today - 1; break;
    case SP_THIS_WEEK: case SP_LAST_WEEK: {
      long start = today - ((tm.wday - env->week_start + 7) % 7);
      if (t->imp == SP_LAST_WEEK) start -= 7;
      lo = start; hi = start + 6;
      break;
    }
    case SP_THIS_MONTH: lo = dn_days_from_civil(tm.year, tm.month, 1); hi = lo + dn_days_in_month(tm.year, tm.month) - 1; break;
    case SP_LAST_MONTH: {
      int y = tm.month == 1 ? tm.year - 1 : tm.year, mo = tm.month == 1 ? 12 : tm.month - 1;
      lo = dn_days_from_civil(y, mo, 1); hi = lo + dn_days_in_month(y, mo) - 1;
      break;
    }
    default: lo = dn_days_from_civil(tm.year, 1, 1); hi = dn_days_from_civil(tm.year, 12, 31); break;
    }
    return rday >= lo && rday <= hi;
  }
  }
  return 0;
}

int dn_query_match(DnQuery *q, const DnMsg *m, const DnMatchEnv *env)
{
  int i;
  if (!q) return 1;
  for (i = 0; i < q->n; i++) {
    int hit = term_hit(q, &q->t[i], m, env);
    if (hit == q->t[i].neg) return 0;
  }
  return 1;
}
