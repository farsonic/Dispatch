/* header.c - see header.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdlib.h>
#include "header.h"
#include "charset.h"
#include "transfer.h"

/* ---- the header block */
static int is_ftext(int c) { return c > 32 && c < 127 && c != ':'; }

int dn_fields_parse(const char *msg, size_t n, DnFields *out, size_t *body)
{
  size_t i = 0;
  out->f = NULL;
  out->n = out->cap = 0;
  if (n >= 5 && !memcmp(msg, "From ", 5)) { while (i < n && msg[i] != '\n') i++; if (i < n) i++; }
  while (i < n) {
    size_t ls = i, le, ne, vs;
    /* the blank line: the body follows */
    if (msg[i] == '\n') { i++; break; }
    if (msg[i] == '\r' && i + 1 < n && msg[i + 1] == '\n') { i += 2; break; }
    le = i;
    while (le < n && msg[le] != '\n') le++;
    /* a continuation of the field before (a folded line) */
    if (msg[i] == ' ' || msg[i] == '\t') {
      if (out->n) out->f[out->n - 1].vlen = (le < n ? le + 1 : le) - (size_t)(out->f[out->n - 1].value - msg);
      i = le < n ? le + 1 : le;
      continue;
    }
    ne = i;
    while (ne < le && is_ftext((u8)msg[ne])) ne++;
    vs = ne;
    while (vs < le && (msg[vs] == ' ' || msg[vs] == '\t')) vs++;   /* "Subject : x" (obsolete) */
    if (ne == ls || vs >= le || msg[vs] != ':') {
      /* not a field: a broken message whose body starts without the blank line */
      if (out->n) break;
      i = le < n ? le + 1 : le;    /* garbage before the first field: skipped */
      continue;
    }
    if (out->n < DN_MAX_FIELDS) {
      if (out->n == out->cap) {
        int cap = out->cap ? out->cap * 2 : 32;
        DnField *nf = (DnField *)dn_realloc(out->f, (size_t)cap * sizeof *nf);
        if (!nf) { dn_fields_free(out); return DN_ENOMEM; }
        out->f = nf;
        out->cap = cap;
      }
      out->f[out->n].name = msg + ls;
      out->f[out->n].nlen = ne - ls;
      out->f[out->n].value = msg + vs + 1;
      out->f[out->n].vlen = (le < n ? le + 1 : le) - (vs + 1);
      out->n++;
    }
    i = le < n ? le + 1 : le;
  }
  if (body) *body = i;
  return DN_OK;
}

void dn_fields_free(DnFields *f) { dn_free(f->f); f->f = NULL; f->n = f->cap = 0; }

const DnField *dn_field_find(const DnFields *f, const char *name, int nth)
{
  size_t nl = strlen(name);
  int i;
  for (i = 0; i < f->n; i++)
    if (f->f[i].nlen == nl && !dn_ncasecmp(f->f[i].name, name, nl) && nth-- == 0) return &f->f[i];
  return NULL;
}

char *dn_unfold(const char *v, size_t n)
{
  DnBuf b;
  size_t i;
  char *s, *t;
  dn_buf_init(&b);
  if (dn_buf_reserve(&b, n)) return NULL;
  for (i = 0; i < n; i++) {
    if (v[i] == '\r' || v[i] == '\n') continue;
    dn_buf_addc(&b, v[i] ? v[i] : ' ');
  }
  if (!(s = dn_buf_take(&b))) return NULL;
  t = dn_trim(s);
  if (t != s) memmove(s, t, strlen(t) + 1);
  return s;
}

char *dn_field_raw(const DnFields *f, const char *name)
{
  const DnField *x = dn_field_find(f, name, 0);
  return x ? dn_unfold(x->value, x->vlen) : NULL;
}

/* ---- encoded words */
/* an encoded word at s (=?cs?e?text?=): its parts and its length, 0 if there isn't one */
static size_t enc_word(const char *s, size_t n, const char **cs, size_t *csn, int *enc, const char **tx, size_t *txn)
{
  size_t i = 2, j;
  if (n < 8 || s[0] != '=' || s[1] != '?') return 0;
  while (i < n && i < 80 && s[i] != '?' && !dn_is_space((u8)s[i])) i++;
  if (i >= n || s[i] != '?' || i == 2 || i + 3 >= n) return 0;
  *cs = s + 2;
  *csn = i - 2;
  if (s[i + 2] != '?') return 0;
  *enc = dn_lower((u8)s[i + 1]);
  if (*enc != 'q' && *enc != 'b') return 0;
  j = i + 3;
  *tx = s + j;
  while (j + 1 < n && !(s[j] == '?' && s[j + 1] == '=')) {
    if (s[j] == '\n' || j - i > 2000) return 0;
    j++;
  }
  if (j + 1 >= n) return 0;
  *txn = j - (size_t)(*tx - s);
  return j + 2;
}

/* raw text (not encoded): UTF-8 if it is valid, else Windows-1252 */
static void raw_text(const char *s, size_t n, DnBuf *out)
{
  dn_decode_id(CS_UNKNOWN, s, n, out);
}

int dn_words_decode(const char *s, size_t n, DnBuf *out)
{
  DnBuf pend;
  char pcs[64] = "";
  size_t i = 0, run = 0;     /* run: where plain text since the last word starts */
  int after_word = 0;
  dn_buf_init(&pend);
  while (i < n) {
    const char *cs, *tx;
    size_t csn, txn, len;
    int enc;
    if (s[i] == '=' && i + 1 < n && s[i + 1] == '?' && (len = enc_word(s + i, n - i, &cs, &csn, &enc, &tx, &txn))) {
      char name[64];
      size_t k, ws = run;
      /* whitespace alone between two encoded words is dropped (RFC 2047 6.2) */
      int only_ws = after_word;
      for (k = run; k < i; k++) if (!dn_is_space((u8)s[k])) only_ws = 0;
      if (csn >= sizeof name) csn = sizeof name - 1;
      memcpy(name, cs, csn);
      name[csn] = 0;
      for (k = 0; k < csn; k++) if (name[k] == '*') { name[k] = 0; break; }   /* RFC 2231 language */
      if (!only_ws || dn_casecmp(name, pcs)) {
        if (pend.n) { dn_decode(pcs, pend.p, pend.n, out); dn_buf_clear(&pend); }
        if (!only_ws && i > ws) raw_text(s + ws, i - ws, out);
      }
      dn_strlcpy(pcs, name, sizeof pcs);
      if (enc == 'b') dn_base64_decode(tx, txn, &pend);
      else dn_q_decode(tx, txn, &pend);
      i += len;
      run = i;
      after_word = 1;
      continue;
    }
    i++;
  }
  if (pend.n) dn_decode(pcs, pend.p, pend.n, out);
  if (run < n) raw_text(s + run, n - run, out);
  dn_buf_free(&pend);
  return out->oom ? DN_ENOMEM : DN_OK;
}

char *dn_header_decode(const char *v, size_t n)
{
  char *u = dn_unfold(v, n);
  DnBuf b;
  size_t i;
  if (!u) return NULL;
  dn_buf_init(&b);
  dn_words_decode(u, strlen(u), &b);
  dn_free(u);
  /* control characters (a decoded word may hold any byte) become spaces */
  for (i = 0; i < b.n; i++) if ((u8)b.p[i] < 32) b.p[i] = ' ';
  return dn_buf_take(&b);
}

char *dn_field_text(const DnFields *f, const char *name)
{
  const DnField *x = dn_field_find(f, name, 0);
  return x ? dn_header_decode(x->value, x->vlen) : NULL;
}

/* ---- addresses */
int dn_addrlist_add(DnAddrList *l, const char *name, const char *addr)
{
  DnAddr *na;
  char *nm, *ad;
  if (l->n >= DN_MAX_ADDRS) return DN_ELIMIT;
  nm = dn_strdup(name ? name : "");
  ad = dn_strdup(addr ? addr : "");
  if (!nm || !ad || !(na = (DnAddr *)dn_realloc(l->a, (size_t)(l->n + 1) * sizeof *na))) { dn_free(nm); dn_free(ad); return DN_ENOMEM; }
  l->a = na;
  l->a[l->n].name = nm;
  l->a[l->n].addr = ad;
  l->n++;
  return DN_OK;
}
void dn_addrlist_free(DnAddrList *l)
{
  int i;
  for (i = 0; i < l->n; i++) { dn_free(l->a[i].name); dn_free(l->a[i].addr); }
  dn_free(l->a);
  l->a = NULL;
  l->n = 0;
}

/* trimmed, inner runs of spaces made one */
static char *squeeze(const char *s, size_t n)
{
  DnBuf b;
  size_t i;
  int sp = 0;
  dn_buf_init(&b);
  for (i = 0; i < n; i++) {
    if (dn_is_space((u8)s[i])) { sp = 1; continue; }
    if (sp && b.n) dn_buf_addc(&b, ' ');
    sp = 0;
    dn_buf_addc(&b, s[i]);
  }
  return dn_buf_take(&b);
}

static int emit(DnAddrList *out, DnBuf *phrase, DnBuf *angle, DnBuf *bare, DnBuf *comment, int had_angle)
{
  char *ph = squeeze(dn_buf_str(phrase), phrase->n), *name = NULL, *addr = NULL, *cm = NULL;
  int r = DN_OK;
  if (!ph) return DN_ENOMEM;
  if (had_angle) {
    const char *a = dn_buf_str(angle);
    const char *colon = strchr(a, ':');
    if (a[0] == '@' && colon) a = colon + 1;    /* an obsolete route: <@relay:ada@example.org> */
    addr = squeeze(a, strlen(a));
    name = dn_header_decode(ph, strlen(ph));
  } else if (strchr(dn_buf_str(bare), '@')) {
    addr = squeeze(dn_buf_str(bare), bare->n);
    cm = squeeze(dn_buf_str(comment), comment->n);
    name = cm ? dn_header_decode(cm, strlen(cm)) : NULL;
  } else if (ph[0]) {
    /* no address at all: a bare word is taken as a local address, words as a name */
    if (!strchr(ph, ' ') && !strchr(ph, '"')) addr = dn_strdup(ph), name = dn_strdup("");
    else name = dn_header_decode(ph, strlen(ph)), addr = dn_strdup("");
  }
  if (addr || name) {
    if (!addr || !name) r = DN_ENOMEM;
    else if (addr[0] || name[0]) {
      /* quotes kept around a name by mistake ("'Ada'" from some programs) */
      size_t k = strlen(name);
      if (k >= 2 && name[0] == '\'' && name[k - 1] == '\'') { memmove(name, name + 1, k - 2); name[k - 2] = 0; }
      r = dn_addrlist_add(out, name, addr);
    }
  }
  dn_free(ph); dn_free(name); dn_free(addr); dn_free(cm);
  dn_buf_clear(phrase); dn_buf_clear(angle); dn_buf_clear(bare); dn_buf_clear(comment);
  return r == DN_ELIMIT ? DN_OK : r;
}

int dn_addr_parse(const char *v, size_t n, DnAddrList *out)
{
  DnBuf phrase, angle, bare, comment;
  size_t i = 0;
  int in_angle = 0, had_angle = 0, r = DN_OK;
  dn_buf_init(&phrase); dn_buf_init(&angle); dn_buf_init(&bare); dn_buf_init(&comment);
  while (i < n && r == DN_OK) {
    int c = (u8)v[i];
    if (c == '"') {
      size_t j = i + 1;
      DnBuf *dst = in_angle ? &angle : &phrase;
      if (!in_angle) dn_buf_addc(&bare, '"');
      while (j < n && v[j] != '"') {
        if (v[j] == '\\' && j + 1 < n) j++;
        if (v[j] != '\r' && v[j] != '\n') { dn_buf_addc(dst, v[j]); if (!in_angle) dn_buf_addc(&bare, v[j]); }
        j++;
      }
      if (!in_angle) dn_buf_addc(&bare, '"');
      i = j < n ? j + 1 : j;
      continue;
    }
    if (c == '(' && !in_angle) {
      int depth = 0;
      size_t j = i;
      for (; j < n; j++) {
        if (v[j] == '\\' && j + 1 < n) { j++; dn_buf_addc(&comment, v[j]); continue; }
        if (v[j] == '(') { if (depth++) dn_buf_addc(&comment, '('); continue; }
        if (v[j] == ')') { if (--depth == 0) break; dn_buf_addc(&comment, ')'); continue; }
        dn_buf_addc(&comment, v[j]);
      }
      dn_buf_addc(&comment, ' ');
      dn_buf_addc(&phrase, ' ');
      i = j < n ? j + 1 : j;
      continue;
    }
    if (in_angle) {
      if (c == '>') in_angle = 0;
      else if (!dn_is_space(c)) dn_buf_addc(&angle, c);
      i++;
      continue;
    }
    if (c == '<') { in_angle = 1; had_angle = 1; dn_buf_clear(&angle); i++; continue; }
    if (c == ',' || c == ';' || (c == '\n' && 0)) {
      r = emit(out, &phrase, &angle, &bare, &comment, had_angle);
      had_angle = 0;
      i++;
      continue;
    }
    if (c == ':' && !had_angle && !strchr(dn_buf_str(&bare), '@')) {
      /* a group's name: dropped, its members follow */
      dn_buf_clear(&phrase); dn_buf_clear(&bare); dn_buf_clear(&comment);
      i++;
      continue;
    }
    if (!dn_is_space(c)) dn_buf_addc(&bare, c);
    dn_buf_addc(&phrase, dn_is_space(c) ? ' ' : c);
    i++;
  }
  if (r == DN_OK) r = emit(out, &phrase, &angle, &bare, &comment, had_angle);
  dn_buf_free(&phrase); dn_buf_free(&angle); dn_buf_free(&bare); dn_buf_free(&comment);
  return r;
}

int dn_addr_display(const DnAddr *a, DnBuf *out)
{
  if (a->name[0] && a->addr[0]) return dn_buf_printf(out, "%s <%s>", a->name, a->addr);
  return dn_buf_adds(out, a->name[0] ? a->name : a->addr);
}
int dn_addr_same(const char *a, const char *b) { return dn_casecmp(a, b) == 0; }
const char *dn_addr_domain(const char *addr)
{
  const char *at = strrchr(addr, '@');
  return at ? at + 1 : "";
}

/* ---- Message-IDs */
static int ids_add(DnIds *ids, const char *s, size_t n)
{
  char **ni, *d;
  int k;
  if (!n || ids->n >= DN_MAX_IDS) return DN_OK;
  for (k = 0; k < ids->n; k++) if (strlen(ids->id[k]) == n && !memcmp(ids->id[k], s, n)) return DN_OK;
  if (!(d = dn_strndup(s, n))) return DN_ENOMEM;
  if (!(ni = (char **)dn_realloc(ids->id, (size_t)(ids->n + 1) * sizeof *ni))) { dn_free(d); return DN_ENOMEM; }
  ids->id = ni;
  ids->id[ids->n++] = d;
  return DN_OK;
}
int dn_ids_parse(const char *v, size_t n, DnIds *out)
{
  size_t i = 0;
  int found = 0;
  while (i < n) {
    if (v[i] == '<') {
      size_t j = i + 1, k;
      while (j < n && v[j] != '>' && v[j] != '<') j++;
      if (j < n && v[j] == '>') {
        DnBuf t;
        dn_buf_init(&t);
        for (k = i + 1; k < j; k++) if (!dn_is_space((u8)v[k])) dn_buf_addc(&t, v[k]);
        if (t.oom || ids_add(out, dn_buf_str(&t), t.n)) { dn_buf_free(&t); return DN_ENOMEM; }
        dn_buf_free(&t);
        found = 1;
        i = j + 1;
        continue;
      }
      i = j;
      continue;
    }
    if (v[i] == '(') { while (i < n && v[i] != ')') i++; }
    i++;
  }
  if (!found) {
    /* no brackets: words with an '@' in them (some programs write ids bare) */
    i = 0;
    while (i < n) {
      size_t j;
      while (i < n && dn_is_space((u8)v[i])) i++;
      j = i;
      while (j < n && !dn_is_space((u8)v[j]) && v[j] != ',') j++;
      if (j > i && memchr(v + i, '@', j - i) && ids_add(out, v + i, j - i)) return DN_ENOMEM;
      i = j + 1;
    }
  }
  return DN_OK;
}
void dn_ids_free(DnIds *ids)
{
  int i;
  for (i = 0; i < ids->n; i++) dn_free(ids->id[i]);
  dn_free(ids->id);
  ids->id = NULL;
  ids->n = 0;
}

/* ---- parameters */
typedef struct { char *name; int sect; int enc; char *val; } Piece;   /* RFC 2231 pieces before joining */

static int hexd(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

static int piece_cmp(const void *a, const void *b)
{
  const Piece *x = (const Piece *)a, *y = (const Piece *)b;
  int c = strcmp(x->name, y->name);
  return c ? c : x->sect - y->sect;
}

int dn_params_parse(const char *v, size_t n, DnParams *out)
{
  Piece pc[DN_MAX_PARAMS];
  int npc = 0, k, r = DN_OK;
  size_t i = 0, s;
  DnBuf t;
  out->token = NULL;
  out->p = NULL;
  out->n = 0;
  dn_buf_init(&t);
  while (i < n && dn_is_space((u8)v[i])) i++;
  s = i;
  while (i < n && v[i] != ';') i++;
  {
    size_t e = i;
    while (e > s && dn_is_space((u8)v[e - 1])) e--;
    for (k = 0; (size_t)k < e - s; k++) {
      int c = (u8)v[s + k];
      if (c == '"' || c == '\r' || c == '\n') continue;
      if (dn_is_space(c)) continue;      /* "text / plain" */
      dn_buf_addc(&t, dn_lower(c));
    }
    if (!(out->token = dn_buf_take(&t))) return DN_ENOMEM;
  }
  while (i < n && npc < DN_MAX_PARAMS) {
    size_t ns, ne;
    char *name;
    int sect = -1, enc = 0;
    i++;   /* the ';' */
    while (i < n && (dn_is_space((u8)v[i]) || v[i] == ';')) i++;
    ns = i;
    while (i < n && v[i] != '=' && v[i] != ';') i++;
    ne = i;
    while (ne > ns && dn_is_space((u8)v[ne - 1])) ne--;
    if (i >= n || v[i] != '=' || ne == ns) { continue; }
    i++;
    while (i < n && dn_is_space((u8)v[i])) i++;
    dn_buf_init(&t);
    if (i < n && v[i] == '"') {
      i++;
      while (i < n && v[i] != '"') {
        if (v[i] == '\\' && i + 1 < n) i++;
        if (v[i] != '\r' && v[i] != '\n') dn_buf_addc(&t, v[i]);
        i++;
      }
      if (i < n) i++;
      while (i < n && v[i] != ';') i++;
    } else {
      size_t vs = i, ve;
      while (i < n && v[i] != ';') i++;
      ve = i;
      while (ve > vs && dn_is_space((u8)v[ve - 1])) ve--;
      dn_buf_add(&t, v + vs, ve - vs);
    }
    if (!(name = dn_strndup(v + ns, ne - ns))) { dn_buf_free(&t); r = DN_ENOMEM; break; }
    for (k = 0; name[k]; k++) name[k] = (char)dn_lower((u8)name[k]);
    /* name*  name*0  name*0*  name*1 ... */
    {
      char *st = strchr(name, '*');
      if (st) {
        size_t L = strlen(name);
        if (name[L - 1] == '*') { enc = 1; name[--L] = 0; }
        if ((st = strchr(name, '*'))) { *st = 0; sect = atoi(st + 1); if (sect > 999) sect = 999; }
        else sect = 0;
      }
    }
    pc[npc].name = name;
    pc[npc].sect = sect;
    pc[npc].enc = enc;
    if (!(pc[npc].val = dn_buf_take(&t))) { dn_free(name); r = DN_ENOMEM; break; }
    npc++;
  }
  qsort(pc, (size_t)npc, sizeof pc[0], piece_cmp);
  /* each name once: its RFC 2231 pieces (sections 0, 1 ...) joined when it has any, %XX decoded in
     the charset the first encoded piece names; else its plain value */
  for (k = 0; k < npc && r == DN_OK; ) {
    int j = k, first = k, m;
    char cs[64] = "";
    DnBuf raw, dec;
    DnParam *np;
    char *val;
    while (j < npc && !strcmp(pc[j].name, pc[k].name)) j++;
    for (m = k; m < j; m++) if (pc[m].sect >= 0) { first = m; break; }
    dn_buf_init(&raw);
    if (pc[first].sect < 0) dn_buf_adds(&raw, pc[first].val);
    else for (m = first; m < j; m++) {
      const char *v2 = pc[m].val;
      if (m > first && pc[m].sect == pc[m - 1].sect) continue;   /* a section given twice */
      if (pc[m].enc) {
        if (m == first) {
          const char *q1 = strchr(v2, '\''), *q2 = q1 ? strchr(q1 + 1, '\'') : NULL;
          if (q1 && q2) {
            size_t cl = (size_t)(q1 - v2);
            if (cl >= sizeof cs) cl = sizeof cs - 1;
            memcpy(cs, v2, cl);
            cs[cl] = 0;
            v2 = q2 + 1;
          }
        }
        while (*v2) {
          if (*v2 == '%' && hexd((u8)v2[1]) >= 0 && hexd((u8)v2[2]) >= 0) { dn_buf_addc(&raw, hexd((u8)v2[1]) * 16 + hexd((u8)v2[2])); v2 += 3; }
          else dn_buf_addc(&raw, *v2++);
        }
      } else dn_buf_adds(&raw, v2);
    }
    dn_buf_init(&dec);
    if (cs[0]) dn_decode(cs, dn_buf_str(&raw), raw.n, &dec);
    else dn_words_decode(dn_buf_str(&raw), raw.n, &dec);     /* "=?utf-8?Q?...?=" file names, raw 8-bit */
    dn_buf_free(&raw);
    if (!(val = dn_buf_take(&dec)) || !(np = (DnParam *)dn_realloc(out->p, (size_t)(out->n + 1) * sizeof *np))) {
      dn_free(val);
      r = DN_ENOMEM;
      break;
    }
    out->p = np;
    out->p[out->n].name = pc[k].name;
    pc[k].name = NULL;
    out->p[out->n].value = val;
    out->n++;
    k = j;
  }
  for (k = 0; k < npc; k++) { dn_free(pc[k].name); dn_free(pc[k].val); }
  if (r) dn_params_free(out);
  return r;
}

void dn_params_free(DnParams *p)
{
  int i;
  for (i = 0; i < p->n; i++) { dn_free(p->p[i].name); dn_free(p->p[i].value); }
  dn_free(p->p);
  dn_free(p->token);
  p->p = NULL;
  p->token = NULL;
  p->n = 0;
}

const char *dn_param(const DnParams *p, const char *name)
{
  int i;
  for (i = 0; i < p->n; i++) if (!dn_casecmp(p->p[i].name, name)) return p->p[i].value;
  return NULL;
}
