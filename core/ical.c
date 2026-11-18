/* ical.c - see ical.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "ical.h"
#include "datetime.h"
#include "charset.h"
#include "transfer.h"
#include "model.h"

#define MAX_LINE (8L * 1024 * 1024)
#define MAX_LINES 200000L
#define MAX_DEPTH 12
#define MAX_PARAMS 64
#define MAX_LIST 2000

/* ---- content lines */
static char *upper_dup(const char *s, size_t n)
{
  char *d = dn_strndup(s, n);
  size_t i;
  if (d) for (i = 0; d[i]; i++) d[i] = (char)dn_upper((u8)d[i]);
  return d;
}
static void prop_clear(DnIcProp *p)
{
  int i;
  dn_free(p->group);
  dn_free(p->name);
  for (i = 0; i < p->nparam; i++) { dn_free(p->param[i].name); dn_free(p->param[i].value); }
  dn_free(p->param);
  dn_free(p->value);
  memset(p, 0, sizeof *p);
}
void dn_ic_free(DnIcComp *c)
{
  int i;
  if (!c) return;
  for (i = 0; i < c->nprop; i++) prop_clear(&c->prop[i]);
  dn_free(c->prop);
  for (i = 0; i < c->nsub; i++) dn_ic_free(c->sub[i]);
  dn_free(c->sub);
  dn_free(c->name);
  dn_free(c);
}
static DnIcComp *comp_new(const char *name, size_t n)
{
  DnIcComp *c = (DnIcComp *)dn_calloc(1, sizeof *c);
  if (!c) return NULL;
  if (!(c->name = upper_dup(name, n))) { dn_free(c); return NULL; }
  return c;
}
static int add_sub(DnIcComp *p, DnIcComp *c)
{
  if (p->nsub == p->capsub) {
    int nc = p->capsub ? p->capsub * 2 : 4;
    DnIcComp **ns = (DnIcComp **)dn_realloc(p->sub, (size_t)nc * sizeof *ns);
    if (!ns) return DN_ENOMEM;
    p->sub = ns;
    p->capsub = nc;
  }
  p->sub[p->nsub++] = c;
  return DN_OK;
}
static int is_name_char(int c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; }

/* RFC 6868: ^n newline, ^^ caret, ^' double quote */
static void caret(DnBuf *b, const char *s, size_t n)
{
  size_t i;
  for (i = 0; i < n; i++) {
    if (s[i] == '^' && i + 1 < n && (s[i + 1] == 'n' || s[i + 1] == 'N')) { dn_buf_addc(b, '\n'); i++; }
    else if (s[i] == '^' && i + 1 < n && s[i + 1] == '^') { dn_buf_addc(b, '^'); i++; }
    else if (s[i] == '^' && i + 1 < n && s[i + 1] == '\'') { dn_buf_addc(b, '"'); i++; }
    else dn_buf_addc(b, s[i]);
  }
}
/* where the value starts: the first ':' outside quotes; n if none */
static size_t colon_at(const char *s, size_t n)
{
  size_t i;
  int q = 0;
  for (i = 0; i < n; i++) {
    if (s[i] == '"') q = !q;
    else if (s[i] == ':' && !q) return i;
  }
  return n;
}
static const char *find_param(const DnIcParam *p, int n, const char *name)
{
  int i;
  for (i = 0; i < n; i++) if (!strcmp(p[i].name, name)) return p[i].value;
  return NULL;
}
/* one logical line into a property; DN_EFORMAT for a line that isn't one */
static int parse_line(const char *s, size_t n, DnIcProp *p)
{
  size_t i = 0, a, vstart = colon_at(s, n);
  DnBuf b;
  memset(p, 0, sizeof *p);
  if (vstart == n) return DN_EFORMAT;
  while (i < vstart && is_name_char((u8)s[i])) i++;
  while (i < vstart && s[i] == '.') {             /* a group */
    a = ++i;
    while (i < vstart && is_name_char((u8)s[i])) i++;
    if (a == i) return DN_EFORMAT;
  }
  if (!i || (i < vstart && s[i] != ';')) return DN_EFORMAT;
  {
    size_t dot = i;
    while (dot > 0 && s[dot - 1] != '.') dot--;
    if (dot > 0 && !(p->group = dn_strndup(s, dot - 1))) return DN_ENOMEM;
    if (!(p->name = upper_dup(s + dot, i - dot))) { prop_clear(p); return DN_ENOMEM; }
    if (!p->name[0]) { prop_clear(p); return DN_EFORMAT; }
  }
  dn_buf_init(&b);
  while (i < vstart && s[i] == ';') {
    size_t ns, ne;
    DnIcParam *np;
    i++;
    ns = i;
    while (i < vstart && s[i] != '=' && s[i] != ';') i++;
    ne = i;
    while (ne > ns && s[ne - 1] == ' ') ne--;
    while (ns < ne && s[ns] == ' ') ns++;
    if (p->nparam >= MAX_PARAMS) { while (i < vstart && s[i] != ';') { if (s[i] == '"') { i++; while (i < vstart && s[i] != '"') i++; } if (i < vstart) i++; } continue; }
    if (!(np = (DnIcParam *)dn_realloc(p->param, (size_t)(p->nparam + 1) * sizeof *np))) goto oom;
    p->param = np;
    np = &p->param[p->nparam];
    np->name = np->value = NULL;
    dn_buf_clear(&b);
    if (i < vstart && s[i] == '=') {
      i++;
      for (;;) {
        if (i < vstart && s[i] == '"') {
          size_t q = ++i;
          while (i < vstart && s[i] != '"') i++;
          caret(&b, s + q, i - q);
          if (i < vstart) i++;
        } else {
          size_t q = i;
          while (i < vstart && s[i] != ',' && s[i] != ';') i++;
          caret(&b, s + q, i - q);
        }
        if (i < vstart && s[i] == ',') { dn_buf_addc(&b, ','); i++; continue; }
        break;
      }
      np->name = upper_dup(s + ns, ne - ns);
    } else {
      /* vCard 2.1's bare parameter: TEL;WORK;VOICE, ADR;QUOTED-PRINTABLE */
      const char *t = s + ns;
      size_t tn = ne - ns;
      if ((tn == 16 && !dn_ncasecmp(t, "QUOTED-PRINTABLE", 16)) || (tn == 6 && !dn_ncasecmp(t, "BASE64", 6)) || (tn == 4 && !dn_ncasecmp(t, "8BIT", 4)) || (tn == 4 && !dn_ncasecmp(t, "7BIT", 4)))
        np->name = dn_strdup("ENCODING");
      else np->name = dn_strdup("TYPE");
      dn_buf_add(&b, t, tn);
    }
    np->value = dn_buf_take(&b);
    if (!np->name || !np->value) { dn_free(np->name); dn_free(np->value); goto oom; }
    p->nparam++;
  }
  /* the value: quoted-printable decoded, made UTF-8 */
  {
    const char *v = s + vstart + 1;
    size_t vn = n - vstart - 1;
    const char *enc = find_param(p->param, p->nparam, "ENCODING");
    const char *cs = find_param(p->param, p->nparam, "CHARSET");
    DnBuf raw;
    dn_buf_init(&raw);
    if (enc && !dn_casecmp(enc, "QUOTED-PRINTABLE")) {
      dn_qp_decode(v, vn, &raw);
      v = dn_buf_str(&raw);
      vn = raw.n;
    }
    dn_buf_clear(&b);
    if (cs && dn_casecmp(cs, "UTF-8")) dn_decode(cs, v, vn, &b);
    else if (dn_utf8_valid(v, vn)) dn_buf_add(&b, v, vn);
    else dn_decode("windows-1252", v, vn, &b);
    if (raw.oom) b.oom = 1;
    dn_buf_free(&raw);
    if (!(p->value = dn_buf_take(&b))) { dn_buf_free(&b); prop_clear(p); return DN_ENOMEM; }
  }
  dn_buf_free(&b);
  return DN_OK;
oom:
  dn_buf_free(&b);
  prop_clear(p);
  return DN_ENOMEM;
}
static int add_prop(DnIcComp *c, DnIcProp *p)
{
  if (c->nprop >= 20000) { prop_clear(p); return DN_OK; }
  if (c->nprop == c->capprop) {
    int nc = c->capprop ? c->capprop * 2 : 8;
    DnIcProp *np = (DnIcProp *)dn_realloc(c->prop, (size_t)nc * sizeof *np);
    if (!np) { prop_clear(p); return DN_ENOMEM; }
    c->prop = np;
    c->capprop = nc;
  }
  c->prop[c->nprop++] = *p;
  return DN_OK;
}
/* the next physical line: [*ls, *ls + *ln), *pos past its end */
static int phys(const char *s, size_t n, size_t *pos, size_t *ls, size_t *ln)
{
  size_t i = *pos;
  if (i >= n) return 0;
  *ls = i;
  while (i < n && s[i] != '\r' && s[i] != '\n') i++;
  *ln = i - *ls;
  if (i < n && s[i] == '\r') i++;
  if (i < n && s[i] == '\n') i++;
  *pos = i;
  return 1;
}
int dn_ic_parse(const char *s, size_t n, DnIcComp **root)
{
  DnIcComp *stack[MAX_DEPTH + 1];
  int depth = 0, r = DN_OK, skip = 0;
  long lines = 0;
  size_t pos = 0, ls, ln;
  DnBuf b;
  *root = NULL;
  if (!(stack[0] = comp_new("", 0))) return DN_ENOMEM;
  dn_buf_init(&b);
  while (phys(s, n, &pos, &ls, &ln)) {
    size_t c, la, lb;
    if (++lines > MAX_LINES) break;
    if (!ln) continue;
    if (s[ls] == ' ' || s[ls] == '\t') continue;    /* a continuation of a line skipped */
    dn_buf_clear(&b);
    dn_buf_add(&b, s + ls, ln);
    while (pos < n && (s[pos] == ' ' || s[pos] == '\t')) {
      phys(s, n, &pos, &la, &lb);
      if (b.n + lb < (size_t)MAX_LINE) dn_buf_add(&b, s + la + 1, lb - 1);
      else skip = 1;
    }
    /* vCard 2.1: a quoted-printable value goes on after an "=" at the end of the line */
    c = colon_at(b.p ? b.p : "", b.n);
    if (c < b.n && dn_memcasemem(b.p, c, "QUOTED-PRINTABLE", 16)) {
      while (b.n && b.p[b.n - 1] == '=' && pos < n) {
        b.n--;
        phys(s, n, &pos, &la, &lb);
        if (b.n + lb < (size_t)MAX_LINE) dn_buf_add(&b, s + la, lb);
        else { skip = 1; break; }
        if (++lines > MAX_LINES) break;
      }
    }
    if (b.oom) { r = DN_ENOMEM; break; }
    if (skip) { skip = 0; continue; }
    if (b.n >= 6 && !dn_ncasecmp(b.p, "BEGIN:", 6)) {
      const char *nm = b.p + 6;
      size_t nn = b.n - 6;
      DnIcComp *cc;
      while (nn && nm[nn - 1] == ' ') nn--;
      if (depth >= MAX_DEPTH || stack[depth]->nsub >= DN_ITEMS_MAX) {
        /* too deep or too many: skip to its END */
        int d = 1;
        while (d && phys(s, n, &pos, &la, &lb)) {
          if (++lines > MAX_LINES) break;
          if (lb >= 6 && !dn_ncasecmp(s + la, "BEGIN:", 6)) d++;
          else if (lb >= 4 && !dn_ncasecmp(s + la, "END:", 4)) d--;
        }
        continue;
      }
      if (!(cc = comp_new(nm, nn)) || add_sub(stack[depth], cc)) { dn_ic_free(cc); r = DN_ENOMEM; break; }
      stack[++depth] = cc;
      continue;
    }
    if (b.n >= 4 && !dn_ncasecmp(b.p, "END:", 4)) {
      const char *nm = b.p + 4;
      size_t nn = b.n - 4;
      int d;
      while (nn && nm[nn - 1] == ' ') nn--;
      for (d = depth; d > 0; d--) if (strlen(stack[d]->name) == nn && !dn_ncasecmp(stack[d]->name, nm, nn)) break;
      if (d > 0) depth = d - 1;
      continue;
    }
    {
      DnIcProp p;
      int e = parse_line(b.p, b.n, &p);
      if (e == DN_ENOMEM) { r = e; break; }
      if (e == DN_OK && (r = add_prop(stack[depth], &p))) break;
    }
  }
  dn_buf_free(&b);
  if (r) { dn_ic_free(stack[0]); return r; }
  *root = stack[0];
  return DN_OK;
}

const DnIcProp *dn_ic_prop(const DnIcComp *c, const char *name, int nth)
{
  int i;
  for (i = 0; i < c->nprop; i++) if (!strcmp(c->prop[i].name, name) && nth-- == 0) return &c->prop[i];
  return NULL;
}
const char *dn_ic_param(const DnIcProp *p, const char *name) { return find_param(p->param, p->nparam, name); }
int dn_ic_param_has(const DnIcProp *p, const char *name, const char *v)
{
  int i;
  size_t vn = strlen(v);
  for (i = 0; i < p->nparam; i++) {
    const char *s = p->param[i].value, *e;
    if (strcmp(p->param[i].name, name)) continue;
    while (*s) {
      for (e = s; *e && *e != ','; e++) ;
      if ((size_t)(e - s) == vn && !dn_ncasecmp(s, v, vn)) return 1;
      s = *e ? e + 1 : e;
    }
  }
  return 0;
}
static void unescape(DnBuf *b, const char *s, size_t n)
{
  size_t i;
  for (i = 0; i < n; i++) {
    if (s[i] == '\\' && i + 1 < n) {
      i++;
      dn_buf_addc(b, s[i] == 'n' || s[i] == 'N' ? '\n' : s[i]);
    } else if (s[i] != '\r') dn_buf_addc(b, s[i]);
  }
}
char *dn_ic_text(const char *v)
{
  DnBuf b;
  dn_buf_init(&b);
  if (!v) return NULL;
  unescape(&b, v, strlen(v));
  return dn_buf_take(&b);
}
void dn_ic_strings_free(char **s, int n)
{
  int i;
  for (i = 0; i < n; i++) dn_free(s[i]);
  dn_free(s);
}
int dn_ic_split(const char *v, int sep, char ***out, int *n)
{
  char **a = NULL;
  int k = 0, cap = 0;
  const char *p = v, *st = v;
  *out = NULL;
  *n = 0;
  for (;; p++) {
    if (*p == '\\' && p[1]) { p++; continue; }
    if (*p == sep || !*p) {
      DnBuf b;
      if (k >= MAX_LIST) break;
      if (k == cap) {
        int nc = cap ? cap * 2 : 8;
        char **na = (char **)dn_realloc(a, (size_t)nc * sizeof *na);
        if (!na) { dn_ic_strings_free(a, k); return DN_ENOMEM; }
        a = na;
        cap = nc;
      }
      dn_buf_init(&b);
      unescape(&b, st, (size_t)(p - st));
      if (!(a[k] = dn_buf_take(&b))) { dn_ic_strings_free(a, k); return DN_ENOMEM; }
      k++;
      if (!*p) break;
      st = p + 1;
    }
  }
  *out = a;
  *n = k;
  return DN_OK;
}

/* ---- writing */
int dn_ic_put(DnBuf *out, const char *name, const char *value)
{
  size_t n = strlen(name), vn = strlen(value), i = 0, col = 0;
  DnBuf l;
  dn_buf_init(&l);
  dn_buf_add(&l, name, n);
  dn_buf_addc(&l, ':');
  dn_buf_add(&l, value, vn);
  if (l.oom) { dn_buf_free(&l); out->oom = 1; return DN_ENOMEM; }
  while (i < l.n) {
    size_t room = col ? 74 : 75, take = l.n - i;
    if (take > room) {
      take = room;
      while (take > 1 && ((u8)l.p[i + take] & 0xC0) == 0x80) take--;
    }
    if (col) dn_buf_addc(out, ' ');
    dn_buf_add(out, l.p + i, take);
    dn_buf_adds(out, "\r\n");
    i += take;
    col = 1;
  }
  dn_buf_free(&l);
  return out->oom ? DN_ENOMEM : DN_OK;
}
void dn_ic_escape(DnBuf *out, const char *t)
{
  for (; *t; t++) {
    if (*t == '\\' || *t == ';' || *t == ',') { dn_buf_addc(out, '\\'); dn_buf_addc(out, *t); }
    else if (*t == '\n') dn_buf_adds(out, "\\n");
    else if (*t == '\r') ;
    else if ((u8)*t < 32 && *t != '\t') ;
    else dn_buf_addc(out, *t);
  }
}
int dn_ic_put_text(DnBuf *out, const char *name, const char *text)
{
  DnBuf v;
  int r;
  dn_buf_init(&v);
  dn_ic_escape(&v, text ? text : "");
  if (v.oom) { dn_buf_free(&v); out->oom = 1; return DN_ENOMEM; }
  r = dn_ic_put(out, name, dn_buf_str(&v));
  dn_buf_free(&v);
  return r;
}
void dn_ic_paramval(DnBuf *out, const char *v)
{
  int q = strchr(v, ':') || strchr(v, ';') || strchr(v, ',') || strchr(v, ' ');
  if (q) dn_buf_addc(out, '"');
  for (; *v; v++) {
    if (*v == '"') dn_buf_addc(out, '\'');
    else if ((u8)*v < 32) dn_buf_addc(out, ' ');
    else dn_buf_addc(out, *v);
  }
  if (q) dn_buf_addc(out, '"');
}
int dn_ic_prop_write(DnBuf *out, const DnIcProp *p)
{
  DnBuf n;
  int i, r;
  dn_buf_init(&n);
  if (p->group) { dn_buf_adds(&n, p->group); dn_buf_addc(&n, '.'); }
  dn_buf_adds(&n, p->name);
  for (i = 0; i < p->nparam; i++) {
    if (!strcmp(p->param[i].name, "ENCODING") && !dn_casecmp(p->param[i].value, "QUOTED-PRINTABLE")) continue;
    if (!strcmp(p->param[i].name, "CHARSET")) continue;    /* the value is UTF-8 now */
    dn_buf_printf(&n, ";%s=", p->param[i].name);
    if (strchr(p->param[i].value, ',') && !strchr(p->param[i].value, ':') && !strchr(p->param[i].value, ';')) dn_buf_adds(&n, p->param[i].value);
    else dn_ic_paramval(&n, p->param[i].value);
  }
  if (n.oom) { dn_buf_free(&n); out->oom = 1; return DN_ENOMEM; }
  {
    /* a value that came quoted-printable may hold line ends: escaped, so it stays one line */
    DnBuf v;
    dn_buf_init(&v);
    for (i = 0; p->value[i]; i++) {
      if (p->value[i] == '\n') dn_buf_adds(&v, "\\n");
      else if (p->value[i] != '\r') dn_buf_addc(&v, p->value[i]);
    }
    r = v.oom ? DN_ENOMEM : dn_ic_put(out, dn_buf_str(&n), dn_buf_str(&v));
    dn_buf_free(&v);
  }
  dn_buf_free(&n);
  return r;
}
int dn_ic_comp_write(DnBuf *out, const DnIcComp *c)
{
  int i;
  dn_buf_printf(out, "BEGIN:%s\r\n", c->name);
  for (i = 0; i < c->nprop; i++) dn_ic_prop_write(out, &c->prop[i]);
  for (i = 0; i < c->nsub; i++) dn_ic_comp_write(out, c->sub[i]);
  dn_buf_printf(out, "END:%s\r\n", c->name);
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* ---- times */
DnTime dn_ct_time(const DnCalTime *t, const DnZone *view)
{
  switch (t->kind) {
  case DN_CT_UTC: return dn_zone_to_utc(dn_zone_utc(), t->w);
  case DN_CT_ZONED: return dn_zone_to_utc(t->zone, t->w);
  case DN_CT_DATE: case DN_CT_FLOAT: return dn_zone_to_utc(view ? view : dn_zone_utc(), t->w);
  default: return 0;
  }
}
DnWall dn_ct_wall(const DnCalTime *t, const DnZone *view)
{
  if (t->kind == DN_CT_DATE || t->kind == DN_CT_FLOAT || t->kind == DN_CT_NONE) return t->w;
  return dn_zone_wall(view ? view : dn_zone_utc(), dn_ct_time(t, view));
}
DnCalTime dn_ct_date(long day)
{
  DnCalTime t;
  t.w.day = day;
  t.w.sec = 0;
  t.kind = DN_CT_DATE;
  t.zone = NULL;
  return t;
}
DnCalTime dn_ct_utc(DnTime x)
{
  DnCalTime t;
  t.w.day = (long)(x / 86400u);
  t.w.sec = (s32)(x % 86400u);
  t.kind = DN_CT_UTC;
  t.zone = NULL;
  return t;
}
DnCalTime dn_ct_zoned(DnWall w, const DnZone *z)
{
  DnCalTime t;
  t.w = w;
  t.zone = NULL;
  if (!z) t.kind = DN_CT_FLOAT;
  else if (z == dn_zone_utc()) t.kind = DN_CT_UTC;
  else { t.kind = DN_CT_ZONED; t.zone = z; }
  return t;
}
int dn_ic_duration(const char *s, long *secs)
{
  long total = 0, v;
  int neg = 0, t = 0, any = 0;
  while (*s == ' ') s++;
  if (*s == '+' || *s == '-') neg = *s++ == '-';
  if (*s != 'P' && *s != 'p') return DN_EFORMAT;
  s++;
  while (*s && *s != '\r' && *s != '\n' && *s != ' ') {
    if (*s == 'T' || *s == 't') { t = 1; s++; continue; }
    if (*s < '0' || *s > '9') return DN_EFORMAT;
    v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); if (v > 10000000L) return DN_EFORMAT; }
    switch (dn_upper((u8)*s)) {
    case 'W': if (t) return DN_EFORMAT; total += v * 604800L; break;
    case 'D': if (t) return DN_EFORMAT; total += v * 86400L; break;
    case 'H': if (!t) return DN_EFORMAT; total += v * 3600L; break;
    case 'M': if (!t) return DN_EFORMAT; total += v * 60L; break;
    case 'S': if (!t) return DN_EFORMAT; total += v; break;
    default: return DN_EFORMAT;
    }
    if (total > 1000000000L) return DN_EFORMAT;
    s++;
    any = 1;
  }
  if (!any) return DN_EFORMAT;
  *secs = neg ? -total : total;
  return DN_OK;
}
void dn_ic_duration_format(long secs, char *buf)
{
  char *p = buf;
  long a = secs < 0 ? -secs : secs;
  if (secs < 0) *p++ = '-';
  *p++ = 'P';
  if (a && a % 604800L == 0) { sprintf(p, "%ldW", a / 604800L); return; }
  if (a >= 86400) { p += sprintf(p, "%ldD", a / 86400); a %= 86400; }
  if (a || p == buf + 1 + (secs < 0)) {
    *p++ = 'T';
    if (a >= 3600) { p += sprintf(p, "%ldH", a / 3600); a %= 3600; }
    if (a >= 60) { p += sprintf(p, "%ldM", a / 60); a %= 60; }
    if (a || p[-1] == 'T') p += sprintf(p, "%ldS", a);
  }
  *p = 0;
}

/* ---- items */
DnItem *dn_item_new(int kind)
{
  DnItem *it = (DnItem *)dn_calloc(1, sizeof *it);
  if (!it) return NULL;
  it->kind = kind;
  it->priority = 0;
  return it;
}
void dn_item_free(DnItem *it)
{
  int i;
  if (!it) return;
  dn_free(it->uid); dn_free(it->summary); dn_free(it->location); dn_free(it->description); dn_free(it->url);
  dn_ic_strings_free(it->cat, it->ncat);
  dn_free(it->org_addr); dn_free(it->org_name);
  for (i = 0; i < it->natt; i++) { dn_free(it->att[i].addr); dn_free(it->att[i].name); }
  dn_free(it->att);
  dn_free(it->rrule);
  dn_free(it->rdate);
  dn_free(it->exdate);
  for (i = 0; i < it->nalarm; i++) dn_free(it->alarm[i].text);
  dn_free(it->alarm);
  dn_free(it->fb);
  dn_free(it->msgid); dn_free(it->color); dn_free(it->activity); dn_free(it->extra);
  dn_free(it);
}
int dn_item_set(char **field, const char *value)
{
  char *d = NULL;
  if (value && !(d = dn_strdup(value))) return DN_ENOMEM;
  dn_free(*field);
  *field = d;
  return DN_OK;
}
static int dup_str(char **dst, const char *src) { *dst = NULL; return src && !(*dst = dn_strdup(src)); }
static void *dup_mem(const void *p, size_t n) { void *d; if (!p || !n) return NULL; if ((d = dn_alloc(n))) memcpy(d, p, n); return d; }
DnItem *dn_item_dup(const DnItem *s)
{
  DnItem *d = (DnItem *)dn_alloc(sizeof *d);
  int i, bad = 0;
  if (!d) return NULL;
  *d = *s;
  bad |= dup_str(&d->uid, s->uid) | dup_str(&d->summary, s->summary) | dup_str(&d->location, s->location);
  bad |= dup_str(&d->description, s->description) | dup_str(&d->url, s->url) | dup_str(&d->org_addr, s->org_addr);
  bad |= dup_str(&d->org_name, s->org_name) | dup_str(&d->msgid, s->msgid) | dup_str(&d->color, s->color);
  bad |= dup_str(&d->activity, s->activity) | dup_str(&d->extra, s->extra);
  d->cat = NULL; d->ncat = 0;
  d->att = NULL; d->natt = 0;
  d->alarm = NULL; d->nalarm = 0;
  d->rrule = (DnRRule *)dup_mem(s->rrule, sizeof *s->rrule);
  d->rdate = (DnCalTime *)dup_mem(s->rdate, (size_t)s->nrdate * sizeof *s->rdate);
  d->exdate = (DnCalTime *)dup_mem(s->exdate, (size_t)s->nexdate * sizeof *s->exdate);
  d->fb = (DnPeriod *)dup_mem(s->fb, (size_t)s->nfb * sizeof *s->fb);
  if ((s->rrule && !d->rrule) || (s->nrdate && !d->rdate) || (s->nexdate && !d->exdate) || (s->nfb && !d->fb)) bad = 1;
  if (!d->rdate) d->nrdate = 0;
  if (!d->exdate) d->nexdate = 0;
  if (!d->fb) d->nfb = 0;
  for (i = 0; i < s->ncat && !bad; i++) if (dn_item_add_cat(d, s->cat[i])) bad = 1;
  for (i = 0; i < s->natt && !bad; i++) {
    const DnAttendee *a = &s->att[i];
    if (dn_item_add_attendee(d, a->addr, a->name, a->role, a->partstat, a->rsvp)) bad = 1;
    else d->att[d->natt - 1].resource = a->resource;
  }
  if (s->nalarm && !bad) {
    if (!(d->alarm = (DnAlarm *)dn_alloc((size_t)s->nalarm * sizeof *d->alarm))) bad = 1;
    else for (i = 0; i < s->nalarm; i++) {
      d->alarm[i] = s->alarm[i];
      if (dup_str(&d->alarm[i].text, s->alarm[i].text)) bad = 1;
      d->nalarm = i + 1;
    }
  }
  if (bad) { dn_item_free(d); return NULL; }
  return d;
}
int dn_item_add_attendee(DnItem *it, const char *addr, const char *name, int role, int partstat, int rsvp)
{
  DnAttendee *na, *a;
  if (it->natt >= 1000) return DN_ELIMIT;
  if (!(na = (DnAttendee *)dn_realloc(it->att, (size_t)(it->natt + 1) * sizeof *na))) return DN_ENOMEM;
  it->att = na;
  a = &it->att[it->natt];
  memset(a, 0, sizeof *a);
  a->addr = dn_strdup(addr ? addr : "");
  a->name = dn_strdup(name ? name : "");
  if (!a->addr || !a->name) { dn_free(a->addr); dn_free(a->name); return DN_ENOMEM; }
  a->role = role;
  a->partstat = partstat;
  a->rsvp = rsvp;
  it->natt++;
  return DN_OK;
}
DnAttendee *dn_item_attendee(DnItem *it, const char *addr)
{
  int i;
  if (!addr) return NULL;
  for (i = 0; i < it->natt; i++) if (!dn_casecmp(it->att[i].addr, addr)) return &it->att[i];
  return NULL;
}
static int add_alarm(DnItem *it, DnAlarm *a)
{
  DnAlarm *na;
  if (it->nalarm >= 32) { dn_free(a->text); return DN_ELIMIT; }
  if (!(na = (DnAlarm *)dn_realloc(it->alarm, (size_t)(it->nalarm + 1) * sizeof *na))) { dn_free(a->text); return DN_ENOMEM; }
  it->alarm = na;
  it->alarm[it->nalarm++] = *a;
  return DN_OK;
}
int dn_item_add_alarm(DnItem *it, long offset)
{
  DnAlarm a;
  memset(&a, 0, sizeof a);
  a.action = DN_ALARM_DISPLAY;
  a.offset = offset;
  return add_alarm(it, &a);
}
int dn_item_has_cat(const DnItem *it, const char *name)
{
  int i;
  for (i = 0; i < it->ncat; i++) if (!dn_casecmp(it->cat[i], name)) return 1;
  return 0;
}
int dn_item_add_cat(DnItem *it, const char *name)
{
  char **nc, *d;
  if (!name || !*name || dn_item_has_cat(it, name)) return DN_OK;
  if (it->ncat >= 64) return DN_ELIMIT;
  if (!(d = dn_strdup(name))) return DN_ENOMEM;
  if (!(nc = (char **)dn_realloc(it->cat, (size_t)(it->ncat + 1) * sizeof *nc))) { dn_free(d); return DN_ENOMEM; }
  it->cat = nc;
  it->cat[it->ncat++] = d;
  return DN_OK;
}
int dn_item_remove_cat(DnItem *it, const char *name)
{
  int i;
  for (i = 0; i < it->ncat; i++)
    if (!dn_casecmp(it->cat[i], name)) {
      dn_free(it->cat[i]);
      memmove(&it->cat[i], &it->cat[i + 1], (size_t)(it->ncat - i - 1) * sizeof *it->cat);
      it->ncat--;
      return DN_OK;
    }
  return DN_ENOTFOUND;
}
static int add_time(DnCalTime **arr, int *n, DnCalTime t)
{
  DnCalTime *na;
  if (*n >= MAX_LIST) return DN_ELIMIT;
  if (!(na = (DnCalTime *)dn_realloc(*arr, (size_t)(*n + 1) * sizeof *na))) return DN_ENOMEM;
  *arr = na;
  na[(*n)++] = t;
  return DN_OK;
}
int dn_item_add_exdate(DnItem *it, DnCalTime t) { return add_time(&it->exdate, &it->nexdate, t); }
int dn_item_set_rrule(DnItem *it, const DnRRule *r)
{
  DnRRule *c = NULL;
  if (r) {
    if (!(c = (DnRRule *)dn_alloc(sizeof *c))) return DN_ENOMEM;
    *c = *r;
  }
  dn_free(it->rrule);
  it->rrule = c;
  return DN_OK;
}
int dn_item_importance(const DnItem *it)
{
  if (it->priority >= 1 && it->priority <= 4) return DN_IMP_HIGH;
  if (it->priority >= 6) return DN_IMP_LOW;
  return DN_IMP_NORMAL;
}
void dn_item_set_importance(DnItem *it, int imp)
{
  it->priority = imp == DN_IMP_HIGH ? 1 : imp == DN_IMP_LOW ? 9 : imp == DN_IMP_NORMAL && it->priority ? 5 : 0;
}
int dn_item_all_day(const DnItem *it) { return it->start.kind == DN_CT_DATE; }

static const char *const status_names[] = { "", "TENTATIVE", "CONFIRMED", "CANCELLED", "NEEDS-ACTION", "COMPLETED", "IN-PROCESS", "DRAFT", "FINAL" };
const char *dn_status_name(int st) { return st > 0 && st <= DN_ST_FINAL ? status_names[st] : ""; }
static const char *const ps_names[] = { "NEEDS-ACTION", "ACCEPTED", "DECLINED", "TENTATIVE", "DELEGATED", "COMPLETED", "IN-PROCESS" };
static const char *const role_names[] = { "REQ-PARTICIPANT", "OPT-PARTICIPANT", "CHAIR", "NON-PARTICIPANT" };
static int name_index(const char *v, const char *const *names, int n, int def)
{
  int i;
  if (!v) return def;
  for (i = 0; i < n; i++) if (!dn_casecmp(v, names[i])) return i;
  return def;
}

/* ---- reading items */
typedef struct ZoneRef { const char *tzid; const DnZone *z; } ZoneRef;
typedef struct Ctx { ZoneRef *zones; int nz; } Ctx;

static int digits2(const char *s, int *v)
{
  if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9') return 0;
  *v = (s[0] - '0') * 10 + (s[1] - '0');
  return 1;
}
static int offset_min(const char *v, int *m)
{
  int sign, h, mi, s = 0;
  size_t n;
  if (!v) return 0;
  while (*v == ' ') v++;
  n = strlen(v);
  while (n && (v[n - 1] == ' ' || v[n - 1] == '\r')) n--;
  if (n < 5 || (v[0] != '+' && v[0] != '-')) return 0;
  sign = v[0] == '-' ? -1 : 1;
  if (!digits2(v + 1, &h) || !digits2(v + 3, &mi)) return 0;
  if (n >= 7 && !digits2(v + 5, &s)) return 0;
  if (h > 23 || mi > 59) return 0;
  *m = sign * (h * 60 + mi + (s >= 30));
  return 1;
}

/* one STANDARD or DAYLIGHT: its rule, offsets, when it began and (for a rule with an end) ended */
typedef struct Obs { int ok, daylight, to, from; DnZoneRule rule; long first, last; } Obs;
#define FOREVER 0x7FFFFFFFL
static void read_obs(const DnIcComp *o, Obs *b)
{
  const DnIcProp *p;
  DnWall st;
  int fl, i;
  memset(b, 0, sizeof *b);
  b->daylight = !strcmp(o->name, "DAYLIGHT");
  if (!(p = dn_ic_prop(o, "TZOFFSETTO", 0)) || !offset_min(p->value, &b->to)) return;
  b->from = b->to;
  if ((p = dn_ic_prop(o, "TZOFFSETFROM", 0))) offset_min(p->value, &b->from);
  if (!(p = dn_ic_prop(o, "DTSTART", 0)) || dn_wall_parse(p->value, &st, &fl)) st = dn_wall_make(1970, 1, 1, 0, 0, 0);
  b->first = b->last = st.day;
  {
    int y, m, d;
    dn_civil_from_days(st.day, &y, &m, &d);
    b->rule.month = (s8)m;
    b->rule.wday = (s8)dn_wday(st.day);
    b->rule.mday = (s8)d;
    b->rule.at = st.sec;
  }
  if ((p = dn_ic_prop(o, "RRULE", 0))) {
    DnRRule r;
    if (!dn_rrule_parse(p->value, &r) && r.freq == DN_FREQ_YEARLY) {
      for (i = 1; i <= 12; i++) if (r.bymonth & (1u << i)) { b->rule.month = (s8)i; break; }
      if (r.nbyday) {
        int nth = r.byday[0].nth;
        b->rule.wday = r.byday[0].wday;
        if (nth >= 1 && nth <= 4) b->rule.mday = (s8)(1 + 7 * (nth - 1));
        else if (nth == -1 || nth == 5) b->rule.mday = -1;
        else if (r.bymday_pos) { for (i = 1; i <= 31; i++) if (r.bymday_pos & (1u << i)) { b->rule.mday = (s8)i; break; } }
        else b->rule.mday = 1;
      }
      b->last = r.has_until ? r.until.day : FOREVER;
    }
  } else {
    /* RDATEs: the latest says when it last applied */
    int k;
    for (k = 0; (p = dn_ic_prop(o, "RDATE", k)); k++) {
      char **v;
      int nv;
      if (dn_ic_split(p->value, ',', &v, &nv)) continue;
      for (i = 0; i < nv; i++) {
        DnWall w;
        if (!dn_wall_parse(v[i], &w, &fl) && w.day > b->last) {
          int y, m, d;
          b->last = w.day;
          dn_civil_from_days(w.day, &y, &m, &d);
          b->rule.month = (s8)m;
          b->rule.wday = (s8)dn_wday(w.day);
          b->rule.mday = (s8)d;
          b->rule.at = w.sec;
        }
      }
      dn_ic_strings_free(v, nv);
    }
  }
  b->ok = 1;
}
static const DnZone *read_vtimezone(const DnIcComp *c)
{
  const DnIcProp *id = dn_ic_prop(c, "TZID", 0);
  Obs best[2], o;
  DnZone z;
  int i, have[2] = { 0, 0 };
  if (!id || !id->value[0]) return NULL;
  for (i = 0; i < c->nsub; i++) {
    if (strcmp(c->sub[i]->name, "STANDARD") && strcmp(c->sub[i]->name, "DAYLIGHT")) continue;
    read_obs(c->sub[i], &o);
    if (!o.ok) continue;
    if (!have[o.daylight] || o.last > best[o.daylight].last || (o.last == best[o.daylight].last && o.first > best[o.daylight].first)) {
      best[o.daylight] = o;
      have[o.daylight] = 1;
    }
  }
  memset(&z, 0, sizeof z);
  z.name = id->value;
  if (!have[0] && !have[1]) {
    const DnZone *b = dn_zone_find(id->value);
    return b;
  }
  if (have[0] && have[1] && best[1].to != best[0].to &&
      (best[1].last == FOREVER || best[1].last + 400 >= best[0].first) && (best[0].last == FOREVER || best[0].last + 400 >= best[1].first)) {
    z.std = (s16)best[0].to;
    z.dst = (s16)best[1].to;
    z.to_dst = best[1].rule;
    z.to_std = best[0].rule;
    if (z.std > z.dst) {          /* Dublin-style "negative daylight time": the larger offset is the summer one */
      s16 t = z.std;
      DnZoneRule tr = z.to_dst;
      z.std = z.dst; z.dst = t;
      z.to_dst = z.to_std; z.to_std = tr;
    }
  } else {
    int k = have[0] && (!have[1] || best[0].last >= best[1].last || best[1].last != FOREVER) ? 0 : 1;
    if (have[0] && have[1] && best[1].last == FOREVER && best[0].last != FOREVER) k = 1;
    z.std = z.dst = (s16)best[k].to;
  }
  return dn_zone_intern(&z);
}
static void find_zones(const DnIcComp *c, Ctx *x, int depth)
{
  int i;
  if (depth > 3) return;
  for (i = 0; i < c->nsub; i++) {
    if (!strcmp(c->sub[i]->name, "VTIMEZONE")) {
      const DnZone *z = read_vtimezone(c->sub[i]);
      const DnIcProp *id = dn_ic_prop(c->sub[i], "TZID", 0);
      ZoneRef *nz;
      if (z && id && x->nz < 200 && (nz = (ZoneRef *)dn_realloc(x->zones, (size_t)(x->nz + 1) * sizeof *nz))) {
        x->zones = nz;
        nz[x->nz].tzid = id->value;
        nz[x->nz].z = z;
        x->nz++;
      }
    } else if (!strcmp(c->sub[i]->name, "VCALENDAR")) find_zones(c->sub[i], x, depth + 1);
  }
}
static const DnZone *zone_for(const Ctx *x, const char *tzid)
{
  int i;
  for (i = 0; i < x->nz; i++) if (!strcmp(x->zones[i].tzid, tzid)) return x->zones[i].z;
  return dn_zone_find(tzid);
}
/* one time value (of a property with VALUE and TZID parameters) */
static int read_time(const Ctx *x, const DnIcProp *p, const char *v, DnCalTime *t)
{
  int fl;
  const char *tz = dn_ic_param(p, "TZID"), *val = dn_ic_param(p, "VALUE");
  char tmp[48];
  size_t n = strlen(v);
  const char *slash = strchr(v, '/');
  if (slash) n = (size_t)(slash - v);             /* a PERIOD: its start */
  if (n >= sizeof tmp) return DN_EFORMAT;
  memcpy(tmp, v, n);
  tmp[n] = 0;
  if (dn_wall_parse(tmp, &t->w, &fl)) return DN_EFORMAT;
  t->zone = NULL;
  if ((fl & DN_WP_DATE) || (val && !dn_casecmp(val, "DATE"))) { t->kind = DN_CT_DATE; t->w.sec = 0; }
  else if (fl & DN_WP_UTC) t->kind = DN_CT_UTC;
  else if (tz && (t->zone = zone_for(x, tz))) t->kind = t->zone == dn_zone_utc() ? DN_CT_UTC : DN_CT_ZONED;
  else t->kind = DN_CT_FLOAT;
  if (t->kind != DN_CT_ZONED) t->zone = NULL;
  return DN_OK;
}
static int read_times(const Ctx *x, const DnIcProp *p, DnCalTime **arr, int *n)
{
  char **v;
  int nv, i, r = DN_OK;
  if (dn_ic_split(p->value, ',', &v, &nv)) return DN_ENOMEM;
  for (i = 0; i < nv && !r; i++) {
    DnCalTime t;
    if (!read_time(x, p, v[i], &t)) r = add_time(arr, n, t);
  }
  dn_ic_strings_free(v, nv);
  return r == DN_ELIMIT ? DN_OK : r;
}
static DnTime utc_of(const char *v)
{
  DnWall w;
  int fl;
  if (dn_wall_parse(v, &w, &fl)) return 0;
  return dn_zone_to_utc(dn_zone_utc(), w);
}
static const char *mailto(const char *v)
{
  while (*v == ' ') v++;
  if (dn_casestarts(v, "mailto:")) v += 7;
  return v;
}
static int read_alarm(const DnIcComp *c, DnItem *it)
{
  const DnIcProp *p;
  DnAlarm a;
  memset(&a, 0, sizeof a);
  if ((p = dn_ic_prop(c, "ACTION", 0))) {
    if (!dn_casecmp(p->value, "AUDIO")) a.action = DN_ALARM_AUDIO;
    else if (!dn_casecmp(p->value, "EMAIL")) a.action = DN_ALARM_EMAIL;
  }
  if (!(p = dn_ic_prop(c, "TRIGGER", 0))) return DN_OK;
  if (dn_ic_duration(p->value, &a.offset)) {
    if (!(a.at = utc_of(p->value))) return DN_OK;
  } else {
    const char *rel = dn_ic_param(p, "RELATED");
    a.related_end = rel && !dn_casecmp(rel, "END");
  }
  if ((p = dn_ic_prop(c, "ACKNOWLEDGED", 0))) a.ack = utc_of(p->value);
  if ((p = dn_ic_prop(c, "DESCRIPTION", 0)) && !(a.text = dn_ic_text(p->value))) return DN_ENOMEM;
  return add_alarm(it, &a) == DN_ENOMEM ? DN_ENOMEM : DN_OK;
}
static int read_fb(const DnIcProp *p, DnItem *it)
{
  const char *t = dn_ic_param(p, "FBTYPE");
  int type = DN_BUSY_BUSY, nv, i;
  char **v;
  if (t && !dn_casecmp(t, "FREE")) type = DN_BUSY_FREE;
  else if (t && !dn_casecmp(t, "BUSY-TENTATIVE")) type = DN_BUSY_TENTATIVE;
  else if (t && !dn_casecmp(t, "BUSY-UNAVAILABLE")) type = DN_BUSY_OOF;
  if (dn_ic_split(p->value, ',', &v, &nv)) return DN_ENOMEM;
  for (i = 0; i < nv; i++) {
    char *sl = strchr(v[i], '/');
    DnPeriod per, *np;
    long d;
    if (!sl || it->nfb >= MAX_LIST) continue;
    *sl = 0;
    if (!(per.start = utc_of(v[i]))) continue;
    if (sl[1] == 'P' || sl[1] == '+' || sl[1] == '-') { if (dn_ic_duration(sl + 1, &d) || d < 0) continue; per.end = per.start + (DnTime)d; }
    else if (!(per.end = utc_of(sl + 1))) continue;
    per.type = type;
    if (!(np = (DnPeriod *)dn_realloc(it->fb, (size_t)(it->nfb + 1) * sizeof *np))) { dn_ic_strings_free(v, nv); return DN_ENOMEM; }
    it->fb = np;
    np[it->nfb++] = per;
  }
  dn_ic_strings_free(v, nv);
  return DN_OK;
}
static int keep(DnBuf *extra, const DnIcProp *p) { return dn_ic_prop_write(extra, p); }

static int read_item(const Ctx *x, const DnIcComp *c, DnItem **out)
{
  int kind, i, r = DN_OK, have_end = 0, got_busy = 0;
  long dur = 0;
  int have_dur = 0;
  DnItem *it;
  DnBuf extra;
  *out = NULL;
  if (!strcmp(c->name, "VEVENT")) kind = DN_ITEM_EVENT;
  else if (!strcmp(c->name, "VTODO")) kind = DN_ITEM_TODO;
  else if (!strcmp(c->name, "VJOURNAL")) kind = DN_ITEM_JOURNAL;
  else if (!strcmp(c->name, "VFREEBUSY")) kind = DN_ITEM_FREEBUSY;
  else return DN_EFORMAT;
  if (!(it = dn_item_new(kind))) return DN_ENOMEM;
  dn_buf_init(&extra);
  for (i = 0; i < c->nprop && !r; i++) {
    const DnIcProp *p = &c->prop[i];
    const char *n = p->name;
    char **field = NULL;
    if (!strcmp(n, "UID")) field = &it->uid;
    else if (!strcmp(n, "SUMMARY")) field = &it->summary;
    else if (!strcmp(n, "LOCATION")) field = &it->location;
    else if (!strcmp(n, "DESCRIPTION")) field = &it->description;
    else if (!strcmp(n, "X-DISPATCH-COLOR")) field = &it->color;
    else if (!strcmp(n, "X-DISPATCH-ACTIVITY")) field = &it->activity;
    if (field) {
      if (*field) r = keep(&extra, p);          /* a second one: kept as it is */
      else if (!(*field = dn_ic_text(p->value))) r = DN_ENOMEM;
    } else if (!strcmp(n, "URL") && !it->url) {
      if (!(it->url = dn_strdup(p->value))) r = DN_ENOMEM;
    } else if (!strcmp(n, "X-DISPATCH-MESSAGE") && !it->msgid) {
      const char *v = p->value;
      size_t vn;
      if (dn_casestarts(v, "mid:")) v += 4;
      vn = strlen(v);
      if (*v == '<' && vn > 1 && v[vn - 1] == '>') { v++; vn -= 2; }
      if (!(it->msgid = dn_strndup(v, vn))) r = DN_ENOMEM;
    } else if (!strcmp(n, "DTSTART") && it->start.kind == DN_CT_NONE) {
      if (read_time(x, p, p->value, &it->start)) it->start.kind = DN_CT_NONE;
    } else if ((!strcmp(n, "DTEND") && kind != DN_ITEM_TODO) || (!strcmp(n, "DUE") && kind == DN_ITEM_TODO)) {
      if (!have_end && !read_time(x, p, p->value, &it->end)) have_end = 1;
    } else if (!strcmp(n, "DURATION") || (!strcmp(n, "X-DISPATCH-DURATION") && kind == DN_ITEM_JOURNAL)) {
      /* (a journal entry's length is Dispatch's own: VJOURNAL has no DURATION) */
      if (!dn_ic_duration(p->value, &dur) && dur >= 0) have_dur = 1;
    } else if (!strcmp(n, "RECURRENCE-ID")) {
      const char *range = dn_ic_param(p, "RANGE");
      if (read_time(x, p, p->value, &it->rid)) it->rid.kind = DN_CT_NONE;
      it->rid_future = range && !dn_casecmp(range, "THISANDFUTURE");
    } else if (!strcmp(n, "SEQUENCE")) {
      it->seq = strtol(p->value, NULL, 10);
      if (it->seq < 0 || it->seq > 1000000000L) it->seq = 0;
    } else if (!strcmp(n, "STATUS")) {
      it->status = name_index(p->value, status_names, DN_ST_FINAL + 1, 0);
    } else if (!strcmp(n, "TRANSP")) {
      if (!got_busy) it->busy = !dn_casecmp(p->value, "TRANSPARENT") ? DN_BUSY_FREE : DN_BUSY_BUSY;
    } else if (!strcmp(n, "X-MICROSOFT-CDO-BUSYSTATUS")) {
      static const char *const b[] = { "BUSY", "FREE", "TENTATIVE", "OOF", "WORKINGELSEWHERE" };
      int v = name_index(p->value, b, 5, -1);
      if (v >= 0) { it->busy = v; got_busy = 1; }
    } else if (!strcmp(n, "CLASS")) {
      it->cls = !dn_casecmp(p->value, "PRIVATE") ? DN_CLASS_PRIVATE : !dn_casecmp(p->value, "CONFIDENTIAL") ? DN_CLASS_CONFIDENTIAL : DN_CLASS_PUBLIC;
    } else if (!strcmp(n, "PRIORITY")) {
      long v = strtol(p->value, NULL, 10);
      it->priority = v >= 0 && v <= 9 ? (int)v : 0;
    } else if (!strcmp(n, "PERCENT-COMPLETE")) {
      long v = strtol(p->value, NULL, 10);
      it->percent = v < 0 ? 0 : v > 100 ? 100 : (int)v;
    } else if (!strcmp(n, "COMPLETED")) {
      it->completed = utc_of(p->value);
    } else if (!strcmp(n, "CREATED")) it->created = utc_of(p->value);
    else if (!strcmp(n, "LAST-MODIFIED")) it->modified = utc_of(p->value);
    else if (!strcmp(n, "DTSTAMP")) it->stamp = utc_of(p->value);
    else if (!strcmp(n, "CATEGORIES")) {
      char **v;
      int nv, k;
      if (dn_ic_split(p->value, ',', &v, &nv)) r = DN_ENOMEM;
      else {
        for (k = 0; k < nv && !r; k++) { char *t = dn_trim(v[k]); if (dn_item_add_cat(it, t) == DN_ENOMEM) r = DN_ENOMEM; }
        dn_ic_strings_free(v, nv);
      }
    } else if (!strcmp(n, "ORGANIZER") && !it->org_addr) {
      const char *cn = dn_ic_param(p, "CN");
      if (!(it->org_addr = dn_strdup(mailto(p->value))) || !(it->org_name = dn_strdup(cn ? cn : ""))) r = DN_ENOMEM;
    } else if (!strcmp(n, "ATTENDEE")) {
      const char *cn = dn_ic_param(p, "CN"), *rsvp = dn_ic_param(p, "RSVP"), *cu = dn_ic_param(p, "CUTYPE");
      int e = dn_item_add_attendee(it, mailto(p->value), cn, name_index(dn_ic_param(p, "ROLE"), role_names, 4, DN_ROLE_REQ),
                                   name_index(dn_ic_param(p, "PARTSTAT"), ps_names, 7, DN_PS_NEEDS_ACTION), rsvp && !dn_casecmp(rsvp, "TRUE"));
      if (e == DN_ENOMEM) r = e;
      else if (!e && cu && (!dn_casecmp(cu, "RESOURCE") || !dn_casecmp(cu, "ROOM"))) it->att[it->natt - 1].resource = 1;
    } else if (!strcmp(n, "RRULE") && !it->rrule) {
      DnRRule rr;
      if (!dn_rrule_parse(p->value, &rr)) r = dn_item_set_rrule(it, &rr);
      else r = keep(&extra, p);
    } else if (!strcmp(n, "RDATE")) r = read_times(x, p, &it->rdate, &it->nrdate);
    else if (!strcmp(n, "EXDATE")) r = read_times(x, p, &it->exdate, &it->nexdate);
    else if (!strcmp(n, "FREEBUSY")) r = read_fb(p, it);
    else r = keep(&extra, p);
  }
  for (i = 0; i < c->nsub && !r; i++) {
    if (!strcmp(c->sub[i]->name, "VALARM")) r = read_alarm(c->sub[i], it);
    else r = dn_ic_comp_write(&extra, c->sub[i]);
  }
  if (!r && extra.n && !(it->extra = dn_buf_take(&extra))) r = DN_ENOMEM;
  dn_buf_free(&extra);
  if (r) { dn_item_free(it); return r; }
  if (!have_end && it->start.kind != DN_CT_NONE && kind == DN_ITEM_EVENT) {
    it->end = it->start;
    if (have_dur) it->end.w = it->start.kind == DN_CT_DATE ? dn_wall_add(it->start.w, (dur + 86399) / 86400 * 86400) : dn_wall_add(it->start.w, dur);
    else if (it->start.kind == DN_CT_DATE) it->end.w.day++;
  } else if (!have_end && have_dur && it->start.kind != DN_CT_NONE && (kind == DN_ITEM_TODO || kind == DN_ITEM_JOURNAL)) {
    it->end = it->start;
    it->end.w = dn_wall_add(it->start.w, dur);
  }
  /* an end before the start (or a date end with a timed start) is the start */
  if (kind == DN_ITEM_EVENT && it->start.kind != DN_CT_NONE &&
      ((it->end.kind == DN_CT_DATE) != (it->start.kind == DN_CT_DATE) || dn_ct_time(&it->end, NULL) < dn_ct_time(&it->start, NULL))) {
    it->end = it->start;
    if (it->start.kind == DN_CT_DATE) it->end.w.day++;
  }
  *out = it;
  return DN_OK;
}

int dn_ical_read(const char *s, size_t n, DnIcal *out)
{
  DnIcComp *root;
  Ctx x;
  int i, j, r;
  memset(out, 0, sizeof *out);
  if ((r = dn_ic_parse(s, n, &root))) return r;
  x.zones = NULL;
  x.nz = 0;
  find_zones(root, &x, 0);
  for (i = 0; i < root->nsub && !r; i++) {
    DnIcComp *cal = root->sub[i];
    const DnIcProp *p;
    if (strcmp(cal->name, "VCALENDAR")) {
      /* a component outside a VCALENDAR (some programs send a bare VEVENT) */
      DnItem *it;
      int e = read_item(&x, cal, &it);
      if (e == DN_ENOMEM) r = e;
      else if (!e) {
        DnItem **ni = (DnItem **)dn_realloc(out->item, (size_t)(out->n + 1) * sizeof *ni);
        if (!ni) { dn_item_free(it); r = DN_ENOMEM; }
        else { out->item = ni; ni[out->n++] = it; }
      }
      continue;
    }
    if (!out->method && (p = dn_ic_prop(cal, "METHOD", 0)) && !(out->method = upper_dup(p->value, strlen(p->value)))) r = DN_ENOMEM;
    if (!r && !out->name && (p = dn_ic_prop(cal, "X-WR-CALNAME", 0)) && !(out->name = dn_ic_text(p->value))) r = DN_ENOMEM;
    for (j = 0; j < cal->nsub && !r; j++) {
      DnItem *it;
      int e;
      if (!strcmp(cal->sub[j]->name, "VTIMEZONE")) continue;
      if (out->n >= DN_ITEMS_MAX) { out->skipped++; continue; }
      e = read_item(&x, cal->sub[j], &it);
      if (e == DN_ENOMEM) r = e;
      else if (e) out->skipped++;
      else {
        DnItem **ni = (DnItem **)dn_realloc(out->item, (size_t)(out->n + 1) * sizeof *ni);
        if (!ni) { dn_item_free(it); r = DN_ENOMEM; }
        else { out->item = ni; ni[out->n++] = it; }
      }
    }
  }
  dn_free(x.zones);
  dn_ic_free(root);
  if (r) dn_ical_free(out);
  return r;
}
void dn_ical_free(DnIcal *c)
{
  int i;
  for (i = 0; i < c->n; i++) dn_item_free(c->item[i]);
  dn_free(c->item);
  dn_free(c->method);
  dn_free(c->name);
  memset(c, 0, sizeof *c);
}

/* ---- writing items */
static void put_time(DnBuf *out, const char *name, const DnCalTime *t)
{
  char b[24], n[200];
  if (t->kind == DN_CT_NONE) return;
  dn_wall_format(t->w, t->kind == DN_CT_DATE ? DN_WP_DATE : t->kind == DN_CT_UTC ? DN_WP_UTC : 0, b);
  if (t->kind == DN_CT_DATE) sprintf(n, "%s;VALUE=DATE", name);
  else if (t->kind == DN_CT_ZONED && t->zone) {
    DnBuf nb;
    dn_buf_init(&nb);
    dn_buf_printf(&nb, "%s;TZID=", name);
    dn_ic_paramval(&nb, t->zone->name);
    dn_ic_put(out, dn_buf_str(&nb), b);
    if (nb.oom) out->oom = 1;
    dn_buf_free(&nb);
    return;
  } else sprintf(n, "%s", name);
  dn_ic_put(out, n, b);
}
static void put_utc(DnBuf *out, const char *name, DnTime t)
{
  char b[24];
  DnCalTime c;
  if (!t) return;
  c = dn_ct_utc(t);
  dn_wall_format(c.w, DN_WP_UTC, b);
  dn_ic_put(out, name, b);
}
static void put_times(DnBuf *out, const char *name, const DnCalTime *t, int n)
{
  int i;
  for (i = 0; i < n; i++) put_time(out, name, &t[i]);
}
static void put_addr(DnBuf *out, const char *prop, const char *name, const char *addr, const DnAttendee *a)
{
  DnBuf n, v;
  dn_buf_init(&n);
  dn_buf_init(&v);
  dn_buf_adds(&n, prop);
  if (name && *name) { dn_buf_adds(&n, ";CN="); dn_ic_paramval(&n, name); }
  if (a) {
    if (a->role != DN_ROLE_REQ) dn_buf_printf(&n, ";ROLE=%s", role_names[a->role & 3]);
    dn_buf_printf(&n, ";PARTSTAT=%s", ps_names[a->partstat >= 0 && a->partstat < 7 ? a->partstat : 0]);
    if (a->rsvp) dn_buf_adds(&n, ";RSVP=TRUE");
    if (a->resource) dn_buf_adds(&n, ";CUTYPE=RESOURCE");
  }
  dn_buf_adds(&v, "mailto:");
  dn_buf_adds(&v, addr ? addr : "");
  if (n.oom || v.oom) out->oom = 1;
  else dn_ic_put(out, dn_buf_str(&n), dn_buf_str(&v));
  dn_buf_free(&n);
  dn_buf_free(&v);
}
int dn_item_write(const DnItem *it, DnBuf *out)
{
  static const char *const comp[] = { "VEVENT", "VTODO", "VJOURNAL", "VFREEBUSY" };
  const char *cn = comp[it->kind >= 0 && it->kind <= 3 ? it->kind : 0];
  int i;
  dn_buf_printf(out, "BEGIN:%s\r\n", cn);
  if (it->uid) dn_ic_put_text(out, "UID", it->uid);
  put_utc(out, "DTSTAMP", it->stamp ? it->stamp : it->modified ? it->modified : it->created ? it->created : 1);
  if (it->seq) dn_buf_printf(out, "SEQUENCE:%ld\r\n", it->seq);
  if (it->rid.kind != DN_CT_NONE) put_time(out, it->rid_future ? "RECURRENCE-ID;RANGE=THISANDFUTURE" : "RECURRENCE-ID", &it->rid);
  put_time(out, "DTSTART", &it->start);
  if (it->kind == DN_ITEM_TODO) put_time(out, "DUE", &it->end);
  else if (it->kind == DN_ITEM_EVENT || it->kind == DN_ITEM_FREEBUSY) put_time(out, "DTEND", &it->end);
  if (it->kind == DN_ITEM_JOURNAL && it->start.kind != DN_CT_NONE && it->end.kind != DN_CT_NONE) {
    long d = (long)(dn_ct_time(&it->end, NULL) - dn_ct_time(&it->start, NULL));
    char b[32];
    if (dn_ct_time(&it->end, NULL) > dn_ct_time(&it->start, NULL)) { dn_ic_duration_format(d, b); dn_buf_printf(out, "X-DISPATCH-DURATION:%s\r\n", b); }
  }
  if (it->summary) dn_ic_put_text(out, "SUMMARY", it->summary);
  if (it->location) dn_ic_put_text(out, "LOCATION", it->location);
  if (it->description) dn_ic_put_text(out, "DESCRIPTION", it->description);
  if (it->url) dn_ic_put(out, "URL", it->url);
  if (it->cls == DN_CLASS_PRIVATE) dn_buf_adds(out, "CLASS:PRIVATE\r\n");
  else if (it->cls == DN_CLASS_CONFIDENTIAL) dn_buf_adds(out, "CLASS:CONFIDENTIAL\r\n");
  if (it->priority) dn_buf_printf(out, "PRIORITY:%d\r\n", it->priority);
  if (it->status) dn_buf_printf(out, "STATUS:%s\r\n", dn_status_name(it->status));
  if (it->kind == DN_ITEM_EVENT) {
    static const char *const b[] = { "BUSY", "FREE", "TENTATIVE", "OOF", "WORKINGELSEWHERE" };
    dn_buf_adds(out, it->busy == DN_BUSY_FREE ? "TRANSP:TRANSPARENT\r\n" : "TRANSP:OPAQUE\r\n");
    dn_buf_printf(out, "X-MICROSOFT-CDO-BUSYSTATUS:%s\r\n", b[it->busy >= 0 && it->busy <= 4 ? it->busy : 0]);
  }
  if (it->ncat) {
    DnBuf v;
    dn_buf_init(&v);
    for (i = 0; i < it->ncat; i++) { if (i) dn_buf_addc(&v, ','); dn_ic_escape(&v, it->cat[i]); }
    if (v.oom) out->oom = 1; else dn_ic_put(out, "CATEGORIES", dn_buf_str(&v));
    dn_buf_free(&v);
  }
  if (it->org_addr) put_addr(out, "ORGANIZER", it->org_name, it->org_addr, NULL);
  for (i = 0; i < it->natt; i++) put_addr(out, "ATTENDEE", it->att[i].name, it->att[i].addr, &it->att[i]);
  if (it->rrule) {
    DnRRule r = *it->rrule;
    DnBuf v;
    if (r.has_until) {
      /* UNTIL as its start is: a date beside a date, UTC beside a time in a zone or UTC */
      if (it->start.kind == DN_CT_DATE) { r.until_date = 1; r.until_utc = 0; r.until.sec = 0; }
      else if ((it->start.kind == DN_CT_ZONED || it->start.kind == DN_CT_UTC) && !r.until_utc) {
        DnWall u = r.until;
        if (r.until_date) u.sec = 86399;
        u = dn_ct_utc(dn_zone_to_utc(it->start.kind == DN_CT_ZONED ? it->start.zone : dn_zone_utc(), u)).w;
        r.until = u;
        r.until_utc = 1;
        r.until_date = 0;
      } else if (it->start.kind == DN_CT_FLOAT && r.until_date) { r.until_date = 0; r.until.sec = 86399; }
    }
    dn_buf_init(&v);
    dn_rrule_format(&r, &v);
    if (v.oom) out->oom = 1; else dn_ic_put(out, "RRULE", dn_buf_str(&v));
    dn_buf_free(&v);
  }
  put_times(out, "RDATE", it->rdate, it->nrdate);
  put_times(out, "EXDATE", it->exdate, it->nexdate);
  put_utc(out, "CREATED", it->created);
  put_utc(out, "LAST-MODIFIED", it->modified);
  put_utc(out, "COMPLETED", it->completed);
  if (it->percent) dn_buf_printf(out, "PERCENT-COMPLETE:%d\r\n", it->percent);
  for (i = 0; i < it->nfb; i++) {
    static const char *const ft[] = { "BUSY", "FREE", "BUSY-TENTATIVE", "BUSY-UNAVAILABLE", "BUSY" };
    char a[24], b[24], n[48];
    DnCalTime s = dn_ct_utc(it->fb[i].start), e = dn_ct_utc(it->fb[i].end);
    dn_wall_format(s.w, DN_WP_UTC, a);
    dn_wall_format(e.w, DN_WP_UTC, b);
    sprintf(n, "FREEBUSY;FBTYPE=%s", ft[it->fb[i].type >= 0 && it->fb[i].type <= 4 ? it->fb[i].type : 0]);
    dn_buf_printf(out, "%s:%s/%s\r\n", n, a, b);
  }
  if (it->msgid) {
    DnBuf v;
    dn_buf_init(&v);
    dn_buf_printf(&v, "mid:%s", it->msgid);
    if (v.oom) out->oom = 1; else dn_ic_put(out, "X-DISPATCH-MESSAGE", dn_buf_str(&v));
    dn_buf_free(&v);
  }
  if (it->color) dn_ic_put_text(out, "X-DISPATCH-COLOR", it->color);
  if (it->activity) dn_ic_put_text(out, "X-DISPATCH-ACTIVITY", it->activity);
  if (it->extra) dn_buf_adds(out, it->extra);
  for (i = 0; i < it->nalarm; i++) {
    const DnAlarm *a = &it->alarm[i];
    static const char *const act[] = { "DISPLAY", "AUDIO", "EMAIL" };
    dn_buf_printf(out, "BEGIN:VALARM\r\nACTION:%s\r\n", act[a->action >= 0 && a->action <= 2 ? a->action : 0]);
    if (a->at) {
      char b[24];
      dn_wall_format(dn_ct_utc(a->at).w, DN_WP_UTC, b);
      dn_buf_printf(out, "TRIGGER;VALUE=DATE-TIME:%s\r\n", b);
    } else {
      char d[32];
      dn_ic_duration_format(a->offset, d);
      dn_buf_printf(out, "TRIGGER%s:%s\r\n", a->related_end ? ";RELATED=END" : "", d);
    }
    if (a->action != DN_ALARM_AUDIO) dn_ic_put_text(out, "DESCRIPTION", a->text ? a->text : it->summary ? it->summary : "Reminder");
    if (a->action == DN_ALARM_EMAIL) dn_ic_put_text(out, "SUMMARY", it->summary ? it->summary : "Reminder");
    put_utc(out, "ACKNOWLEDGED", a->ack);
    dn_buf_adds(out, "END:VALARM\r\n");
  }
  dn_buf_printf(out, "END:%s\r\n", cn);
  return out->oom ? DN_ENOMEM : DN_OK;
}

static void put_rule(DnBuf *out, const DnZoneRule *r, int from, int to, const char *kind)
{
  char b[24];
  int y = 1970;
  long day = dn_zone_rule_day(r, y);
  DnWall w;
  w.day = day;
  w.sec = r->at;
  w = dn_wall_add(w, 0);
  dn_wall_format(w, 0, b);
  dn_buf_printf(out, "BEGIN:%s\r\nDTSTART:%s\r\n", kind, b);
  dn_buf_printf(out, "TZOFFSETFROM:%c%02d%02d\r\nTZOFFSETTO:%c%02d%02d\r\n", from < 0 ? '-' : '+', (from < 0 ? -from : from) / 60, (from < 0 ? -from : from) % 60,
                to < 0 ? '-' : '+', (to < 0 ? -to : to) / 60, (to < 0 ? -to : to) % 60);
  if (r->mday < 0) dn_buf_printf(out, "RRULE:FREQ=YEARLY;BYMONTH=%d;BYDAY=-1%s\r\n", r->month, dn_wday_code(r->wday));
  else if (r->mday == 1 || r->mday == 8 || r->mday == 15 || r->mday == 22) dn_buf_printf(out, "RRULE:FREQ=YEARLY;BYMONTH=%d;BYDAY=%d%s\r\n", r->month, (r->mday + 6) / 7, dn_wday_code(r->wday));
  else {
    int d;
    dn_buf_printf(out, "RRULE:FREQ=YEARLY;BYMONTH=%d;BYDAY=%s;BYMONTHDAY=", r->month, dn_wday_code(r->wday));
    for (d = r->mday; d < r->mday + 7; d++) dn_buf_printf(out, d > r->mday ? ",%d" : "%d", d);
    dn_buf_adds(out, "\r\n");
  }
  dn_buf_printf(out, "END:%s\r\n", kind);
}
int dn_zone_write(const DnZone *z, DnBuf *out)
{
  dn_buf_adds(out, "BEGIN:VTIMEZONE\r\n");
  dn_ic_put_text(out, "TZID", z->name ? z->name : "UTC");
  if (dn_zone_has_dst(z)) {
    put_rule(out, &z->to_std, z->dst, z->std, "STANDARD");
    put_rule(out, &z->to_dst, z->std, z->dst, "DAYLIGHT");
  } else {
    int o = z->std, a = o < 0 ? -o : o;
    dn_buf_printf(out, "BEGIN:STANDARD\r\nDTSTART:19700101T000000\r\nTZOFFSETFROM:%c%02d%02d\r\nTZOFFSETTO:%c%02d%02d\r\nEND:STANDARD\r\n",
                  o < 0 ? '-' : '+', a / 60, a % 60, o < 0 ? '-' : '+', a / 60, a % 60);
  }
  dn_buf_adds(out, "END:VTIMEZONE\r\n");
  return out->oom ? DN_ENOMEM : DN_OK;
}
static void note_zone(const DnZone **zs, int *nz, const DnCalTime *t)
{
  int i;
  if (t->kind != DN_CT_ZONED || !t->zone) return;
  for (i = 0; i < *nz; i++) if (zs[i] == t->zone || !strcmp(zs[i]->name, t->zone->name)) return;
  if (*nz < 64) zs[(*nz)++] = t->zone;
}
int dn_ical_write(DnItem *const *items, int n, const char *method, const char *name, DnBuf *out)
{
  const DnZone *zs[64];
  int nz = 0, i, k;
  dn_buf_adds(out, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Dispatch//Dispatch for AmigaOS//EN\r\nCALSCALE:GREGORIAN\r\n");
  if (method) dn_buf_printf(out, "METHOD:%s\r\n", method);
  if (name) dn_ic_put_text(out, "X-WR-CALNAME", name);
  for (i = 0; i < n; i++) {
    const DnItem *it = items[i];
    note_zone(zs, &nz, &it->start);
    note_zone(zs, &nz, &it->end);
    note_zone(zs, &nz, &it->rid);
    for (k = 0; k < it->nrdate; k++) note_zone(zs, &nz, &it->rdate[k]);
    for (k = 0; k < it->nexdate; k++) note_zone(zs, &nz, &it->exdate[k]);
  }
  for (i = 0; i < nz; i++) dn_zone_write(zs[i], out);
  for (i = 0; i < n; i++) dn_item_write(items[i], out);
  dn_buf_adds(out, "END:VCALENDAR\r\n");
  return out->oom ? DN_ENOMEM : DN_OK;
}
