/* xml.c - a small, bounded, namespace-aware XML reader (xml.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "xml.h"

#define MAXNODES 100000L
#define MAXDEPTH 32
#define MAXNAME 256
#define MAXBIND 256

typedef struct { char prefix[MAXNAME]; const char *uri; int depth; } Bind;
typedef struct {
  const char *s, *end;
  DnXml *x;
  Bind *bind; int nbind;
  int err;
} P;

static void node_free(DnXmlNode *n)
{
  while (n) {
    DnXmlNode *nx = n->next;
    node_free(n->child);
    dn_free((char *)n->name);
    dn_free(n->text);
    dn_free(n->name_attr);
    dn_free(n);
    n = nx;
  }
}
void dn_xml_free(DnXml *x)
{
  int i;
  if (!x) return;
  node_free(x->root);
  for (i = 0; i < x->nns; i++) dn_free(x->nsv[i]);
  memset(x, 0, sizeof *x);
}

static const char *intern(P *p, const char *u, size_t n)
{
  int i;
  for (i = 0; i < p->x->nns; i++) if (strlen(p->x->nsv[i]) == n && !memcmp(p->x->nsv[i], u, n)) return p->x->nsv[i];
  if (p->x->nns >= 64 || n > MAXNAME) { p->err = DN_ELIMIT; return NULL; }
  if (!(p->x->nsv[p->x->nns] = dn_strndup(u, n))) { p->err = DN_ENOMEM; return NULL; }
  return p->x->nsv[p->x->nns++];
}

static int is_name(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == ':' || (unsigned char)c >= 0x80; }
static void skip_ws(P *p) { while (p->s < p->end && dn_is_space((unsigned char)*p->s)) p->s++; }

/* character data from s to e, entities decoded, onto buf */
static int decode(const char *s, const char *e, DnBuf *b)
{
  while (s < e) {
    const char *amp = s;
    while (amp < e && *amp != '&') amp++;
    if (amp > s && dn_buf_add(b, s, (size_t)(amp - s))) return DN_ENOMEM;
    if (amp >= e) break;
    s = amp + 1;
    {
      const char *semi = s;
      size_t len;
      while (semi < e && *semi != ';' && semi - s < 12) semi++;
      if (semi >= e || *semi != ';') return DN_EFORMAT;
      len = (size_t)(semi - s);
      if (len == 2 && !memcmp(s, "lt", 2)) dn_buf_addc(b, '<');
      else if (len == 2 && !memcmp(s, "gt", 2)) dn_buf_addc(b, '>');
      else if (len == 3 && !memcmp(s, "amp", 3)) dn_buf_addc(b, '&');
      else if (len == 4 && !memcmp(s, "quot", 4)) dn_buf_addc(b, '"');
      else if (len == 4 && !memcmp(s, "apos", 4)) dn_buf_addc(b, '\'');
      else if (len >= 2 && s[0] == '#') {
        u32 cp = 0;
        const char *q = s + 1;
        int hex = *q == 'x' || *q == 'X', digits = 0;
        if (hex) q++;
        for (; q < semi; q++) {
          int d;
          if (*q >= '0' && *q <= '9') d = *q - '0';
          else if (hex && ((*q | 32) >= 'a' && (*q | 32) <= 'f')) d = (*q | 32) - 'a' + 10;
          else return DN_EFORMAT;
          cp = cp * (hex ? 16 : 10) + (u32)d;
          if (cp > 0x10FFFF) return DN_EFORMAT;
          digits++;
        }
        if (!digits || cp == 0) return DN_EFORMAT;
        dn_utf8_put(b, cp);
      } else return DN_EFORMAT;            /* an entity a DTD would have to define */
      s = semi + 1;
    }
  }
  return b->oom ? DN_ENOMEM : DN_OK;
}

static int add_text(DnXmlNode *n, const char *s, const char *e, int raw)
{
  DnBuf b;
  int r;
  if (!n || s >= e) return DN_OK;
  dn_buf_init(&b);
  if (n->text) dn_buf_add(&b, n->text, n->ntext);
  if (raw) dn_buf_add(&b, s, (size_t)(e - s));
  else if ((r = decode(s, e, &b))) { dn_buf_free(&b); return r; }
  if (b.oom) { dn_buf_free(&b); return DN_ENOMEM; }
  dn_free(n->text);
  n->ntext = b.n;
  n->text = dn_buf_take(&b);
  return n->text ? DN_OK : DN_ENOMEM;
}

static const char *lookup(P *p, const char *prefix, size_t plen)
{
  int i;
  for (i = p->nbind - 1; i >= 0; i--) if (strlen(p->bind[i].prefix) == plen && !memcmp(p->bind[i].prefix, prefix, plen)) return p->bind[i].uri;
  if (!plen) return "";
  if (plen == 3 && !memcmp(prefix, "xml", 3)) return "http://www.w3.org/XML/1998/namespace";
  return NULL;
}

static const char *find(const char *s, const char *e, const char *what)
{
  size_t n = strlen(what);
  for (; s + n <= e; s++) if (!memcmp(s, what, n)) return s;
  return NULL;
}

int dn_xml_parse(const char *s, size_t n, DnXml *out)
{
  P p;
  DnXmlNode *cur = NULL;
  int depth = 0, r = DN_OK, rooted = 0;
  memset(out, 0, sizeof *out);
  if (!s || (long)n > DN_XML_MAX) return DN_ELIMIT;
  memset(&p, 0, sizeof p);
  p.s = s; p.end = s + n; p.x = out;
  if (n >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) p.s += 3;
  if (!(p.bind = (Bind *)dn_alloc(MAXBIND * sizeof *p.bind))) return DN_ENOMEM;
  while (p.s < p.end && !r) {
    const char *lt = p.s;
    while (lt < p.end && *lt != '<') lt++;
    if (lt > p.s) {
      if (cur) { if ((r = add_text(cur, p.s, lt, 0))) break; }
      else { const char *q; for (q = p.s; q < lt; q++) if (!dn_is_space((unsigned char)*q)) { r = DN_EFORMAT; break; } if (r) break; }
    }
    p.s = lt;
    if (p.s >= p.end) break;
    if (p.end - p.s >= 4 && !memcmp(p.s, "<!--", 4)) {
      const char *e = find(p.s + 4, p.end, "-->");
      if (!e) { r = DN_EFORMAT; break; }
      p.s = e + 3;
    } else if (p.end - p.s >= 9 && !memcmp(p.s, "<![CDATA[", 9)) {
      const char *e = find(p.s + 9, p.end, "]]>");
      if (!e || !cur) { r = DN_EFORMAT; break; }
      if ((r = add_text(cur, p.s + 9, e, 1))) break;
      p.s = e + 3;
    } else if (p.end - p.s >= 2 && p.s[1] == '!') {
      r = DN_EFORMAT;                       /* <!DOCTYPE and its entities: refused */
    } else if (p.end - p.s >= 2 && p.s[1] == '?') {
      const char *e = find(p.s + 2, p.end, "?>");
      if (!e) { r = DN_EFORMAT; break; }
      p.s = e + 2;
    } else if (p.end - p.s >= 2 && p.s[1] == '/') {
      const char *ns = p.s + 2, *ne = ns, *colon = NULL, *lname, *uri;
      while (ne < p.end && is_name((unsigned char)*ne)) { if (*ne == ':' && !colon) colon = ne; ne++; }
      p.s = ne;
      skip_ws(&p);
      if (p.s >= p.end || *p.s != '>' || !cur || ne == ns) { r = DN_EFORMAT; break; }
      lname = colon ? colon + 1 : ns;
      uri = lookup(&p, ns, colon ? (size_t)(colon - ns) : 0);
      if (!uri || strcmp(uri, cur->ns) || strlen(cur->name) != (size_t)(ne - lname) || memcmp(cur->name, lname, (size_t)(ne - lname))) { r = DN_EFORMAT; break; }
      p.s++;
      while (p.nbind && p.bind[p.nbind - 1].depth >= depth) p.nbind--;
      depth--;
      cur = cur->parent;
    } else {
      /* a start tag: name, attributes (namespace declarations first bound), then the name resolved */
      const char *ns = p.s + 1, *ne = ns, *colon = NULL, *uri;
      DnXmlNode *nd;
      int selfclose = 0;
      char *nattr = NULL;
      while (ne < p.end && is_name((unsigned char)*ne)) { if (*ne == ':' && !colon) colon = ne; ne++; }
      if (ne == ns || ne - ns > MAXNAME) { r = ne == ns ? DN_EFORMAT : DN_ELIMIT; break; }
      if (rooted && !cur) { r = DN_EFORMAT; break; }   /* a second root */
      if (depth >= MAXDEPTH || out->nodes >= MAXNODES) { r = DN_ELIMIT; break; }
      depth++;
      p.s = ne;
      for (;;) {
        const char *an, *ae, *v, *ve;
        char q;
        skip_ws(&p);
        if (p.s >= p.end) { r = DN_EFORMAT; break; }
        if (*p.s == '>') { p.s++; break; }
        if (*p.s == '/' ) { if (p.s + 1 < p.end && p.s[1] == '>') { p.s += 2; selfclose = 1; break; } r = DN_EFORMAT; break; }
        an = p.s;
        while (p.s < p.end && is_name((unsigned char)*p.s)) p.s++;
        ae = p.s;
        if (ae == an || ae - an > MAXNAME) { r = DN_EFORMAT; break; }
        skip_ws(&p);
        if (p.s >= p.end || *p.s != '=') { r = DN_EFORMAT; break; }
        p.s++;
        skip_ws(&p);
        if (p.s >= p.end || (*p.s != '"' && *p.s != '\'')) { r = DN_EFORMAT; break; }
        q = *p.s++;
        v = p.s;
        while (p.s < p.end && *p.s != q && *p.s != '<') p.s++;
        if (p.s >= p.end || *p.s != q) { r = DN_EFORMAT; break; }
        ve = p.s++;
        if ((ae - an == 5 && !memcmp(an, "xmlns", 5)) || (ae - an > 6 && !memcmp(an, "xmlns:", 6))) {
          DnBuf u;
          Bind *b;
          if (p.nbind >= MAXBIND) { r = DN_ELIMIT; break; }
          b = &p.bind[p.nbind];
          if (ae - an == 5) b->prefix[0] = 0;
          else { memcpy(b->prefix, an + 6, (size_t)(ae - an - 6)); b->prefix[ae - an - 6] = 0; }
          dn_buf_init(&u);
          if ((r = decode(v, ve, &u))) { dn_buf_free(&u); break; }
          b->uri = intern(&p, u.p ? u.p : "", u.n);
          dn_buf_free(&u);
          if (!b->uri) { r = p.err; break; }
          b->depth = depth;
          p.nbind++;
        } else if (ae - an == 4 && !memcmp(an, "name", 4) && !nattr) {
          DnBuf u;
          dn_buf_init(&u);
          if ((r = decode(v, ve, &u))) { dn_buf_free(&u); break; }
          if (!(nattr = dn_buf_take(&u))) { r = DN_ENOMEM; break; }
        }
      }
      if (r) { dn_free(nattr); break; }
      uri = lookup(&p, ns, colon ? (size_t)(colon - ns) : 0);
      if (!uri || (colon && colon + 1 == ne)) { dn_free(nattr); r = DN_EFORMAT; break; }
      if (!(nd = (DnXmlNode *)dn_calloc(1, sizeof *nd))) { dn_free(nattr); r = DN_ENOMEM; break; }
      nd->ns = uri;
      nd->name_attr = nattr;
      if (!(nd->name = colon ? dn_strndup(colon + 1, (size_t)(ne - colon - 1)) : dn_strndup(ns, (size_t)(ne - ns)))) { dn_free(nattr); dn_free(nd); r = DN_ENOMEM; break; }
      out->nodes++;
      nd->parent = cur;
      if (cur) { if (cur->last) cur->last->next = nd; else cur->child = nd; cur->last = nd; }
      else { out->root = nd; rooted = 1; }
      if (selfclose) {
        while (p.nbind && p.bind[p.nbind - 1].depth >= depth) p.nbind--;
        depth--;
      } else cur = nd;
    }
  }
  if (!r && (cur || !out->root)) r = DN_EFORMAT;   /* left open, or no element at all */
  dn_free(p.bind);
  if (r) dn_xml_free(out);
  return r;
}

int dn_xml_is(const DnXmlNode *n, const char *ns, const char *name) { return n && !strcmp(n->ns, ns) && !strcmp(n->name, name); }
DnXmlNode *dn_xml_child(const DnXmlNode *n, const char *ns, const char *name)
{
  DnXmlNode *c;
  if (!n) return NULL;
  for (c = n->child; c; c = c->next) if (dn_xml_is(c, ns, name)) return c;
  return NULL;
}
DnXmlNode *dn_xml_next(const DnXmlNode *n, const char *ns, const char *name)
{
  DnXmlNode *c;
  if (!n) return NULL;
  for (c = n->next; c; c = c->next) if (dn_xml_is(c, ns, name)) return c;
  return NULL;
}
DnXmlNode *dn_xml_path(const DnXmlNode *n, const char *ns1, const char *name1, const char *ns2, const char *name2)
{
  return dn_xml_child(dn_xml_child(n, ns1, name1), ns2, name2);
}
const char *dn_xml_trim(const DnXmlNode *n, char *out, size_t cap)
{
  const char *s, *e;
  size_t len;
  out[0] = 0;
  if (!n || !n->text) return out;
  s = n->text; e = n->text + n->ntext;
  while (s < e && dn_is_space((unsigned char)*s)) s++;
  while (e > s && dn_is_space((unsigned char)e[-1])) e--;
  len = (size_t)(e - s);
  if (len >= cap) len = cap - 1;
  memcpy(out, s, len);
  out[len] = 0;
  return out;
}
int dn_xml_escape(DnBuf *out, const char *s)
{
  for (; *s; s++) {
    switch (*s) {
    case '&': dn_buf_adds(out, "&amp;"); break;
    case '<': dn_buf_adds(out, "&lt;"); break;
    case '>': dn_buf_adds(out, "&gt;"); break;
    case '"': dn_buf_adds(out, "&quot;"); break;
    case '\'': dn_buf_adds(out, "&apos;"); break;
    default: dn_buf_addc(out, *s);
    }
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}
