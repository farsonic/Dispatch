/* html.c - see html.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "html.h"

/* ---- tags */
enum { F_BLOCK = 1, F_DROP = 2, F_VOID = 4, F_RAW = 8, F_SPACE = 16 };
typedef struct { const char *name; u8 flags; } TagDef;
enum {
  T_UNKNOWN, T_A, T_ADDRESS, T_ARTICLE, T_ASIDE, T_B, T_BIG, T_BLOCKQUOTE, T_BODY, T_BR, T_CAPTION,
  T_CENTER, T_CITE, T_CODE, T_DD, T_DEL, T_DIV, T_DL, T_DT, T_EM, T_FIELDSET, T_FIGURE, T_FONT,
  T_FOOTER, T_FORM, T_H1, T_H2, T_H3, T_H4, T_H5, T_H6, T_HEAD, T_HEADER, T_HR, T_HTML, T_I, T_IMG,
  T_INS, T_KBD, T_LI, T_MAIN, T_MARK, T_NAV, T_OL, T_P, T_PRE, T_Q, T_S, T_SAMP, T_SECTION, T_SMALL,
  T_SPAN, T_STRIKE, T_STRONG, T_SUB, T_SUP, T_TABLE, T_TBODY, T_TD, T_TFOOT, T_TH, T_THEAD, T_TITLE,
  T_TR, T_TT, T_U, T_UL, T_VAR, T_XMP, T_LISTING, T_PLAINTEXT, T_TEXTAREA, T_SCRIPT, T_STYLE,
  T_IFRAME, T_NOEMBED, T_NOFRAMES, T_OBJECT, T_EMBED, T_APPLET, T_SVG, T_TEMPLATE, T_SELECT,
  T_VIDEO, T_AUDIO, T_CANVAS, T_FRAMESET, T_FRAME, T_META, T_LINK, T_BASE, T_INPUT, T_AREA, T_COL,
  T_PARAM, T_SOURCE, T_WBR, T_MENU, T_DETAILS, T_SUMMARY, T_LEGEND, T_FIGCAPTION, T_BUTTON, T_MATH,
  T_COUNT
};
static const TagDef tags[T_COUNT] = {
  { "", 0 }, { "a", 0 }, { "address", F_BLOCK }, { "article", F_BLOCK }, { "aside", F_BLOCK }, { "b", 0 },
  { "big", 0 }, { "blockquote", F_BLOCK | F_SPACE }, { "body", F_BLOCK }, { "br", F_VOID }, { "caption", F_BLOCK },
  { "center", F_BLOCK }, { "cite", 0 }, { "code", 0 }, { "dd", F_BLOCK }, { "del", 0 }, { "div", F_BLOCK },
  { "dl", F_BLOCK | F_SPACE }, { "dt", F_BLOCK }, { "em", 0 }, { "fieldset", F_BLOCK }, { "figure", F_BLOCK },
  { "font", 0 }, { "footer", F_BLOCK }, { "form", F_BLOCK }, { "h1", F_BLOCK | F_SPACE }, { "h2", F_BLOCK | F_SPACE },
  { "h3", F_BLOCK | F_SPACE }, { "h4", F_BLOCK | F_SPACE }, { "h5", F_BLOCK | F_SPACE }, { "h6", F_BLOCK | F_SPACE },
  { "head", F_BLOCK }, { "header", F_BLOCK }, { "hr", F_VOID | F_BLOCK }, { "html", F_BLOCK }, { "i", 0 },
  { "img", F_VOID }, { "ins", 0 }, { "kbd", 0 }, { "li", F_BLOCK }, { "main", F_BLOCK }, { "mark", 0 },
  { "nav", F_BLOCK }, { "ol", F_BLOCK | F_SPACE }, { "p", F_BLOCK | F_SPACE }, { "pre", F_BLOCK | F_SPACE },
  { "q", 0 }, { "s", 0 }, { "samp", 0 }, { "section", F_BLOCK }, { "small", 0 }, { "span", 0 },
  { "strike", 0 }, { "strong", 0 }, { "sub", 0 }, { "sup", 0 }, { "table", F_BLOCK | F_SPACE },
  { "tbody", F_BLOCK }, { "td", F_BLOCK }, { "tfoot", F_BLOCK }, { "th", F_BLOCK }, { "thead", F_BLOCK },
  { "title", F_RAW | F_DROP }, { "tr", F_BLOCK }, { "tt", 0 }, { "u", 0 }, { "ul", F_BLOCK | F_SPACE },
  { "var", 0 }, { "xmp", F_RAW | F_BLOCK | F_SPACE }, { "listing", F_BLOCK | F_SPACE }, { "plaintext", F_BLOCK | F_SPACE },
  { "textarea", F_RAW | F_BLOCK }, { "script", F_RAW | F_DROP }, { "style", F_RAW | F_DROP },
  { "iframe", F_RAW | F_DROP }, { "noembed", F_RAW | F_DROP }, { "noframes", F_RAW | F_DROP },
  { "object", F_DROP }, { "embed", F_VOID }, { "applet", F_DROP }, { "svg", F_DROP }, { "template", F_DROP },
  { "select", F_DROP }, { "video", F_DROP }, { "audio", F_DROP }, { "canvas", F_DROP }, { "frameset", F_DROP },
  { "frame", F_VOID }, { "meta", F_VOID }, { "link", F_VOID }, { "base", F_VOID }, { "input", F_VOID },
  { "area", F_VOID }, { "col", F_VOID }, { "param", F_VOID }, { "source", F_VOID }, { "wbr", F_VOID },
  { "menu", F_BLOCK | F_SPACE }, { "details", F_BLOCK }, { "summary", F_BLOCK }, { "legend", F_BLOCK },
  { "figcaption", F_BLOCK }, { "button", 0 }, { "math", 0 }
};

static int tag_id(const char *name)
{
  int i;
  for (i = 1; i < T_COUNT; i++) if (!strcmp(tags[i].name, name)) return i;
  return T_UNKNOWN;
}

/* ---- entities */
static const char *const lat1[96] = {
  "nbsp", "iexcl", "cent", "pound", "curren", "yen", "brvbar", "sect", "uml", "copy", "ordf", "laquo",
  "not", "shy", "reg", "macr", "deg", "plusmn", "sup2", "sup3", "acute", "micro", "para", "middot",
  "cedil", "sup1", "ordm", "raquo", "frac14", "frac12", "frac34", "iquest", "Agrave", "Aacute", "Acirc",
  "Atilde", "Auml", "Aring", "AElig", "Ccedil", "Egrave", "Eacute", "Ecirc", "Euml", "Igrave", "Iacute",
  "Icirc", "Iuml", "ETH", "Ntilde", "Ograve", "Oacute", "Ocirc", "Otilde", "Ouml", "times", "Oslash",
  "Ugrave", "Uacute", "Ucirc", "Uuml", "Yacute", "THORN", "szlig", "agrave", "aacute", "acirc", "atilde",
  "auml", "aring", "aelig", "ccedil", "egrave", "eacute", "ecirc", "euml", "igrave", "iacute", "icirc",
  "iuml", "eth", "ntilde", "ograve", "oacute", "ocirc", "otilde", "ouml", "divide", "oslash", "ugrave",
  "uacute", "ucirc", "uuml", "yacute", "thorn", "yuml"
};
static const struct { const char *n; u16 cp; } ents[] = {
  { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "AMP", '&' }, { "LT", '<' },
  { "GT", '>' }, { "QUOT", '"' }, { "hellip", 0x2026 }, { "mdash", 0x2014 }, { "ndash", 0x2013 },
  { "lsquo", 0x2018 }, { "rsquo", 0x2019 }, { "sbquo", 0x201A }, { "ldquo", 0x201C }, { "rdquo", 0x201D },
  { "bdquo", 0x201E }, { "bull", 0x2022 }, { "euro", 0x20AC }, { "trade", 0x2122 }, { "ensp", 0x2002 },
  { "emsp", 0x2003 }, { "thinsp", 0x2009 }, { "zwnj", 0x200C }, { "zwj", 0x200D }, { "lrm", 0x200E },
  { "rlm", 0x200F }, { "larr", 0x2190 }, { "rarr", 0x2192 }, { "uarr", 0x2191 }, { "darr", 0x2193 },
  { "harr", 0x2194 }, { "dagger", 0x2020 }, { "Dagger", 0x2021 }, { "permil", 0x2030 }, { "lsaquo", 0x2039 },
  { "rsaquo", 0x203A }, { "OElig", 0x152 }, { "oelig", 0x153 }, { "Scaron", 0x160 }, { "scaron", 0x161 },
  { "Yuml", 0x178 }, { "fnof", 0x192 }, { "circ", 0x2C6 }, { "tilde", 0x2DC }, { "minus", 0x2212 },
  { "le", 0x2264 }, { "ge", 0x2265 }, { "ne", 0x2260 }, { "infin", 0x221E }, { "hearts", 0x2665 },
  { "check", 0x2713 }, { "star", 0x2606 }, { "prime", 0x2032 }, { "Prime", 0x2033 }, { "oline", 0x203E },
  { "frasl", 0x2044 }, { "alpha", 0x3B1 }, { "beta", 0x3B2 }, { "pi", 0x3C0 }, { "mu", 0x3BC }, { "Omega", 0x3A9 },
  { "zwsp", 0x200B }, { "NewLine", '\n' }, { "Tab", '\t' }, { "nbsp", 0xA0 }
};

size_t dn_html_entity(const char *s, size_t n, u32 *cp)
{
  size_t i;
  char name[12];
  int k;
  if (n < 2 || s[0] != '&') return 0;
  if (s[1] == '#') {
    u32 v = 0;
    int hex = 0, digits = 0;
    i = 2;
    if (i < n && (s[i] == 'x' || s[i] == 'X')) { hex = 1; i++; }
    for (; i < n; i++) {
      int c = (u8)s[i], d;
      if (c >= '0' && c <= '9') d = c - '0';
      else if (hex && (c | 32) >= 'a' && (c | 32) <= 'f') d = (c | 32) - 'a' + 10;
      else break;
      if (v < 0x110000) v = v * (hex ? 16 : 10) + (u32)d;
      digits++;
    }
    if (!digits) return 0;
    if (i < n && s[i] == ';') i++;
    /* HTML5: 0x80-0x9F as Windows-1252, NUL/surrogates/too large as U+FFFD */
    if (v >= 0x80 && v <= 0x9F) {
      static const u16 w[32] = { 0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039,
        0x152, 0x8D, 0x17D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161,
        0x203A, 0x153, 0x9D, 0x17E, 0x178 };
      v = w[v - 0x80];
    }
    if (!v || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) v = 0xFFFD;
    *cp = v;
    return i;
  }
  for (i = 1, k = 0; i < n && k < (int)sizeof name - 1 && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9')); i++) name[k++] = s[i];
  name[k] = 0;
  if (!k) return 0;
  {
    int semi = i < n && s[i] == ';';
    size_t j;
    for (j = 0; j < sizeof ents / sizeof ents[0]; j++)
      if (!strcmp(ents[j].n, name) && (semi || j < 9)) { *cp = ents[j].cp; return i + (size_t)semi; }
    for (j = 0; j < 96; j++)
      if (!strcmp(lat1[j], name)) { *cp = 0xA0 + (u32)j; return i + (size_t)semi; }   /* legacy: these work without ';' */
    /* "&amp" "&lt" etc. at the start of a longer word without ';' (&ampx): the HTML5 prefix rule */
    if (!semi) {
      static const char *const pre[] = { "amp", "lt", "gt", "quot", "nbsp", "copy", "reg" };
      static const u16 pcp[] = { '&', '<', '>', '"', 0xA0, 0xA9, 0xAE };
      for (j = 0; j < 7; j++) if (!strncmp(name, pre[j], strlen(pre[j]))) { *cp = pcp[j]; return 1 + strlen(pre[j]); }
    }
  }
  return 0;
}

/* ---- colours */
int dn_html_face(const char *v, size_t n)
{
  size_t e = 0;
  const char *s = v;
  while (n && (*s == ' ' || *s == '"' || *s == '\'')) { s++; n--; }
  while (e < n && s[e] != ',') e++;
  if (dn_memcasemem(s, e, "narrow", 6) || dn_memcasemem(s, e, "condensed", 9)) return DN_FACE_NARROW;
  if (dn_memcasemem(s, e, "mono", 4) || dn_memcasemem(s, e, "courier", 7) || dn_memcasemem(s, e, "consolas", 8)) return DN_FACE_MONO;
  if (dn_memcasemem(s, e, "sans", 4) || dn_memcasemem(s, e, "arial", 5) || dn_memcasemem(s, e, "helvetica", 9) || dn_memcasemem(s, e, "verdana", 7)
      || dn_memcasemem(s, e, "calibri", 7) || dn_memcasemem(s, e, "tahoma", 6) || dn_memcasemem(s, e, "segoe", 5)) return DN_FACE_SANS;
  if (dn_memcasemem(s, e, "serif", 5) || dn_memcasemem(s, e, "times", 5) || dn_memcasemem(s, e, "georgia", 7) || dn_memcasemem(s, e, "cambria", 7)
      || dn_memcasemem(s, e, "garamond", 8)) return DN_FACE_SERIF;
  return DN_FACE_NONE;
}
u32 dn_html_color(const char *s, size_t n)
{
  static const struct { const char *n; u32 v; } names[] = {
    { "black", 0x000000 }, { "white", 0xFFFFFF }, { "red", 0xFF0000 }, { "green", 0x008000 }, { "blue", 0x0000FF },
    { "yellow", 0xFFFF00 }, { "gray", 0x808080 }, { "grey", 0x808080 }, { "silver", 0xC0C0C0 }, { "maroon", 0x800000 },
    { "purple", 0x800080 }, { "fuchsia", 0xFF00FF }, { "magenta", 0xFF00FF }, { "lime", 0x00FF00 }, { "olive", 0x808000 },
    { "navy", 0x000080 }, { "teal", 0x008080 }, { "aqua", 0x00FFFF }, { "cyan", 0x00FFFF }, { "orange", 0xFFA500 },
    { "darkgray", 0xA9A9A9 }, { "darkgrey", 0xA9A9A9 }, { "lightgray", 0xD3D3D3 }, { "lightgrey", 0xD3D3D3 },
    { "darkblue", 0x00008B }, { "darkred", 0x8B0000 }, { "darkgreen", 0x006400 }, { "pink", 0xFFC0CB },
    { "brown", 0xA52A2A }, { "gold", 0xFFD700 }, { "whitesmoke", 0xF5F5F5 }, { "lightblue", 0xADD8E6 },
    { "dimgray", 0x696969 }, { "steelblue", 0x4682B4 }, { "royalblue", 0x4169E1 }, { "crimson", 0xDC143C }
  };
  char t[24];
  size_t k = 0, i;
  while (n && dn_is_space((u8)*s)) s++, n--;
  while (n && (dn_is_space((u8)s[n - 1]) || s[n - 1] == ';')) n--;
  if (n >= 4 && !dn_ncasecmp(s + n - 10 < s ? s : s + n - 10, "!important", 10)) { n -= 10; while (n && dn_is_space((u8)s[n - 1])) n--; }
  if (!n) return 0;
  if (s[0] == '#' || (n == 6 && strspn(s, "0123456789abcdefABCDEF") >= 6)) {
    u32 v = 0;
    size_t st = s[0] == '#';
    int d = 0;
    for (i = st; i < n; i++) {
      int c = (u8)s[i], x;
      if (c >= '0' && c <= '9') x = c - '0';
      else if ((c | 32) >= 'a' && (c | 32) <= 'f') x = (c | 32) - 'a' + 10;
      else return 0;
      v = v << 4 | (u32)x;
      d++;
    }
    if (d == 3) v = ((v >> 8) & 15) * 0x110000 + ((v >> 4) & 15) * 0x1100 + (v & 15) * 0x11;
    else if (d != 6) return 0;
    return v | DN_COLOR_SET;
  }
  if (n > 4 && !dn_ncasecmp(s, "rgb", 3)) {
    int c[3] = { 0, 0, 0 }, k2 = 0;
    i = 3;
    while (i < n && s[i] != '(') i++;
    for (i++; i < n && k2 < 3; i++) {
      if (s[i] >= '0' && s[i] <= '9') {
        int v = 0;
        while (i < n && s[i] >= '0' && s[i] <= '9') { if (v < 1000) v = v * 10 + (s[i] - '0'); i++; }
        if (i < n && s[i] == '%') v = v * 255 / 100;
        c[k2++] = v > 255 ? 255 : v;
        while (i < n && s[i] != ',' && s[i] != ' ' && s[i] != ')') i++;
        if (i < n && s[i] == ')') break;
      }
    }
    if (k2 < 3) return 0;
    return ((u32)c[0] << 16 | (u32)c[1] << 8 | (u32)c[2]) | DN_COLOR_SET;
  }
  for (i = 0; i < n && k < sizeof t - 1; i++) t[k++] = (char)dn_lower((u8)s[i]);
  t[k] = 0;
  if (i < n) return 0;
  for (i = 0; i < sizeof names / sizeof names[0]; i++) if (!strcmp(t, names[i].n)) return names[i].v | DN_COLOR_SET;
  return 0;
}

/* ---- the parser's state */
typedef struct Ctx {
  u8 tag, hidden, pre, align, quote, heading, ordered, drop;
  u16 style, indent;
  s16 link, li, table, row, col, colspan;
  s16 counter;          /* an <ol>'s next number */
  s16 number;           /* an <li>'s own number */
  u8 li_used;
  u32 color, bg, blockbg;
  u8 face, pt;
} Ctx;

typedef struct P {
  DnDoc *d;
  Ctx st[DN_HTML_MAX_DEPTH];
  int sp;               /* st[sp-1] is the innermost element; st[0] is the document */
  int open;             /* a block is open: d->blocks[d->nblocks-1] */
  int space_pending;    /* white space seen since the last text */
  int gap;              /* the next block gets space above it */
  int *curcol;          /* per table: the next column in its current row */
  int oom;
  /* (round 4) the rules of its <style> sheets with simple selectors (tag, .class, #id and those
     joined: "p.note"), applied before an element's own style attribute */
  struct CssRule { int tag; char cls[40], id[40]; char *decl; size_t dn; } *rules;
  int nrules;
} P;

static Ctx *top(P *p) { return &p->st[p->sp - 1]; }

static int grow(void **arr, int *cap, int need, size_t size)
{
  void *n;
  int c;
  if (need <= *cap) return 1;
  c = *cap ? *cap * 2 : 16;
  while (c < need) c *= 2;
  if (!(n = dn_realloc(*arr, (size_t)c * size))) return 0;
  *arr = n;
  *cap = c;
  return 1;
}

/* close the open block: trailing spaces off; an empty one is taken back */
static void flush(P *p)
{
  DnDoc *d = p->d;
  DnBlock *b;
  int br = 0;
  if (!p->open) return;
  p->open = 0;
  if (!d->text.p || d->text.oom) return;    /* out of memory: the parse is failing anyway */
  b = &d->blocks[d->nblocks - 1];
  while (b->nrun) {
    DnRun *r = &d->runs[b->run + b->nrun - 1];
    while (r->len && (d->text.p[r->off + r->len - 1] == ' ' || d->text.p[r->off + r->len - 1] == '\n')) { if (d->text.p[r->off + r->len - 1] == '\n') br = 1; r->len--; }
    if (r->len) break;
    b->nrun--;
    d->nruns--;
  }
  if (!b->nrun && b->kind != DN_BK_RULE && b->kind != DN_BK_IMAGE) {
    d->nblocks--;
    if (b->space || br) p->gap = 1;          /* a block of a <br> alone (<div><br></div>): a blank line */
  }
  /* text after the last run kept belongs to nothing: take it back */
  if (d->nruns) {
    DnRun *r = &d->runs[d->nruns - 1];
    if (r->off + r->len <= d->text.n) d->text.n = r->off + r->len;
  } else d->text.n = 0;
  if (d->text.p) d->text.p[d->text.n] = 0;
}

static DnBlock *new_block(P *p, int kind)
{
  DnDoc *d = p->d;
  Ctx *c = top(p);
  DnBlock *b;
  if (d->nblocks >= DN_HTML_MAX_BLOCKS) { d->truncated = 1; return NULL; }
  if (!grow((void **)&d->blocks, &d->cap_b, d->nblocks + 1, sizeof *b)) { p->oom = 1; return NULL; }
  b = &d->blocks[d->nblocks++];
  memset(b, 0, sizeof *b);
  b->kind = (u8)kind;
  b->align = c->align;
  b->quote = c->quote;
  b->indent = c->indent;
  b->table = c->table;
  b->row = (u16)(c->row < 0 ? 0 : c->row);
  b->col = (u16)(c->col < 0 ? 0 : c->col);
  b->colspan = (u16)(c->colspan < 1 ? 1 : c->colspan);
  b->bg = c->blockbg;
  b->image = -1;
  b->run = (u32)d->nruns;
  b->space = (u8)p->gap;
  p->gap = 0;
  return b;
}

static DnBlock *ensure(P *p)
{
  Ctx *c = top(p);
  DnBlock *b;
  int kind = DN_BK_PARA;
  if (p->open) return &p->d->blocks[p->d->nblocks - 1];
  if (c->pre) kind = DN_BK_PRE;
  else if (c->heading) kind = DN_BK_HEADING;
  else if (c->li >= 0 && !p->st[c->li].li_used) kind = DN_BK_ITEM;
  if (!(b = new_block(p, kind))) return NULL;
  if (kind == DN_BK_HEADING) b->level = c->heading;
  if (kind == DN_BK_ITEM) {
    p->st[c->li].li_used = 1;
    b->number = p->st[c->li].number;
    b->level = (u8)(c->indent ? c->indent : 1);
  }
  p->open = 1;
  return b;
}

static void add_text(P *p, const char *s, size_t n)
{
  DnDoc *d = p->d;
  Ctx *c = top(p);
  DnBlock *b;
  DnRun *r;
  if (!n || c->hidden || c->drop) return;
  if (!(b = ensure(p))) return;
  if (b->nrun) {
    r = &d->runs[b->run + b->nrun - 1];
    if (r->style == c->style && r->link == c->link && r->color == c->color && r->bg == c->bg && r->face == c->face && r->pt == c->pt && r->off + r->len == d->text.n) {
      if (dn_buf_add(&d->text, s, n)) { p->oom = 1; return; }
      r->len += (u32)n;
      return;
    }
  }
  if (d->nruns >= DN_HTML_MAX_RUNS) { d->truncated = 1; return; }
  if (!grow((void **)&d->runs, &d->cap_r, d->nruns + 1, sizeof *r)) { p->oom = 1; return; }
  if (dn_buf_add(&d->text, s, n)) { p->oom = 1; return; }
  r = &d->runs[d->nruns++];
  b->nrun++;
  r->off = (u32)(d->text.n - n);
  r->len = (u32)n;
  r->style = c->style;
  r->link = c->link;
  r->color = c->color;
  r->bg = c->bg;
  r->face = c->face;
  r->pt = c->pt;
}

/* text as it is in the source: entities decoded, white space collapsed (except in <pre>) */
static void text(P *p, const char *s, size_t n, int raw)
{
  DnBuf t;
  size_t i = 0;
  Ctx *c = top(p);
  if (c->hidden || c->drop) return;
  dn_buf_init(&t);
  while (i < n) {
    u32 cp;
    size_t k;
    int ch = (u8)s[i];
    if (!c->pre && (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f')) { p->space_pending = 1; i++; continue; }
    if (p->space_pending) {
      if (t.n ? t.p[t.n - 1] != '\n' : (p->open && p->d->text.n && p->d->text.p[p->d->text.n - 1] != '\n')) dn_buf_addc(&t, ' ');
      p->space_pending = 0;
    }
    if (ch == '\r') { i++; continue; }
    if (ch == '&' && !raw && (k = dn_html_entity(s + i, n - i, &cp))) {
      if (cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0xAD || cp == 0x34F) { i += k; continue; }   /* invisible */
      dn_utf8_put(&t, cp);
      i += k;
      continue;
    }
    if (!ch) { i++; continue; }
    /* the zero-width characters newsletters pad previews with */
    if (ch == 0xE2 && i + 2 < n && (u8)s[i + 1] == 0x80 && ((u8)s[i + 2] == 0x8B || (u8)s[i + 2] == 0x8C || (u8)s[i + 2] == 0x8D)) { i += 3; continue; }
    if (ch == 0xC2 && i + 1 < n && (u8)s[i + 1] == 0xAD) { i += 2; continue; }   /* soft hyphen */
    if (ch == 0xCD && i + 1 < n && (u8)s[i + 1] == 0x8F) { i += 2; continue; }   /* U+034F */
    dn_buf_addc(&t, ch);
    i++;
  }
  if (t.oom) p->oom = 1;
  else add_text(p, dn_buf_str(&t), t.n);
  dn_buf_free(&t);
}

/* ---- attributes */
typedef struct { const char *n; size_t nl; const char *v; size_t vl; } Attr;
#define MAX_ATTRS 32

static int parse_tag(const char *s, size_t n, size_t *len, char *name, int *closing, int *selfclose, Attr *at, int *nat)
{
  size_t i = 1, k = 0;
  *closing = 0;
  *selfclose = 0;
  *nat = 0;
  if (i < n && s[i] == '/') { *closing = 1; i++; }
  while (i < n && k < 15 && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') || s[i] == ':' || s[i] == '-')) name[k++] = (char)dn_lower((u8)s[i++]);
  name[k] = 0;
  while (i < n && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') || s[i] == ':' || s[i] == '-')) i++;
  while (i < n && s[i] != '>') {
    size_t ns, ne;
    if (dn_is_space((u8)s[i]) || s[i] == '/') { if (s[i] == '/' && i + 1 < n && s[i + 1] == '>') *selfclose = 1; i++; continue; }
    ns = i;
    while (i < n && !dn_is_space((u8)s[i]) && s[i] != '=' && s[i] != '>' && s[i] != '/') i++;
    if (i == ns) { i++; continue; }   /* a stray '=' */
    ne = i;
    while (i < n && dn_is_space((u8)s[i])) i++;
    if (*nat < MAX_ATTRS) { at[*nat].n = s + ns; at[*nat].nl = ne - ns; at[*nat].v = ""; at[*nat].vl = 0; }
    if (i < n && s[i] == '=') {
      i++;
      while (i < n && dn_is_space((u8)s[i])) i++;
      if (i < n && (s[i] == '"' || s[i] == '\'')) {
        char q = s[i++];
        size_t vs = i;
        while (i < n && s[i] != q) i++;
        if (*nat < MAX_ATTRS) { at[*nat].v = s + vs; at[*nat].vl = i - vs; }
        if (i < n) i++;
      } else {
        size_t vs = i;
        while (i < n && !dn_is_space((u8)s[i]) && s[i] != '>') i++;
        if (*nat < MAX_ATTRS) { at[*nat].v = s + vs; at[*nat].vl = i - vs; }
      }
    }
    if (*nat < MAX_ATTRS) (*nat)++;
  }
  *len = i < n ? i + 1 : n;
  return 1;
}

static const Attr *attr(const Attr *at, int nat, const char *name)
{
  size_t nl = strlen(name);
  int i;
  for (i = 0; i < nat; i++) if (at[i].nl == nl && !dn_ncasecmp(at[i].n, name, nl)) return &at[i];
  return NULL;
}

/* an attribute's value with its entities decoded: new string */
static char *attr_text(const Attr *a)
{
  DnBuf b;
  size_t i = 0;
  dn_buf_init(&b);
  while (i < a->vl) {
    u32 cp;
    size_t k;
    if (a->v[i] == '&' && (k = dn_html_entity(a->v + i, a->vl - i, &cp))) { dn_utf8_put(&b, cp); i += k; continue; }
    if (a->v[i] != '\n' && a->v[i] != '\r' && a->v[i] != '\t' && a->v[i]) dn_buf_addc(&b, a->v[i]);
    i++;
  }
  return dn_buf_take(&b);
}

static int attr_int(const Attr *at, int nat, const char *name, int def)
{
  const Attr *a = attr(at, nat, name);
  int v = 0, k = 0;
  size_t i = 0;
  if (!a) return def;
  while (i < a->vl && dn_is_space((u8)a->v[i])) i++;
  for (; i < a->vl && a->v[i] >= '0' && a->v[i] <= '9' && k < 6; i++, k++) v = v * 10 + (a->v[i] - '0');
  return k ? v : def;
}

/* the facts read from a style attribute */
static void apply_style(Ctx *c, const char *s, size_t n, u32 *blockbg)
{
  size_t i = 0;
  int mh0 = 0, ovh = 0;
  while (i < n) {
    size_t ps, pe, vs, ve;
    char prop[32];
    size_t k = 0, j;
    while (i < n && (dn_is_space((u8)s[i]) || s[i] == ';')) i++;
    ps = i;
    while (i < n && s[i] != ':' && s[i] != ';') i++;
    pe = i;
    if (i >= n || s[i] != ':') continue;
    i++;
    vs = i;
    while (i < n && s[i] != ';') i++;
    ve = i;
    while (pe > ps && dn_is_space((u8)s[pe - 1])) pe--;
    while (vs < ve && dn_is_space((u8)s[vs])) vs++;
    while (ve > vs && dn_is_space((u8)s[ve - 1])) ve--;
    for (j = ps; j < pe && k < sizeof prop - 1; j++) prop[k++] = (char)dn_lower((u8)s[j]);
    prop[k] = 0;
    {
      const char *v = s + vs;
      size_t vl = ve - vs;
#define VIS(w) (dn_memcasemem(v, vl, w, strlen(w)) != NULL)
      if (!strcmp(prop, "color")) { u32 x = dn_html_color(v, vl); if (x) c->color = x; }
      else if (!strcmp(prop, "background-color") || !strcmp(prop, "background")) {
        u32 x = dn_html_color(v, vl);
        if (!x && !strcmp(prop, "background")) {
          /* "background: #fff url(...)": the first word that is a colour */
          size_t a = 0;
          while (a < vl && !x) {
            size_t b2 = a;
            while (b2 < vl && v[b2] != ' ') b2++;
            x = dn_html_color(v + a, b2 - a);
            a = b2 + 1;
          }
        }
        if (x) { c->bg = x; if (blockbg) *blockbg = x; }
      }
      else if (!strcmp(prop, "font-weight")) {
        if (VIS("bold") || (vl == 3 && v[0] >= '6' && v[0] <= '9')) c->style |= DN_ST_BOLD;
        else if (VIS("normal") || (vl == 3 && v[0] >= '1' && v[0] <= '4')) c->style &= (u16)~DN_ST_BOLD;
      }
      else if (!strcmp(prop, "font-style")) { if (VIS("italic") || VIS("oblique")) c->style |= DN_ST_ITALIC; else if (VIS("normal")) c->style &= (u16)~DN_ST_ITALIC; }
      else if (!strcmp(prop, "text-decoration") || !strcmp(prop, "text-decoration-line")) {
        if (VIS("underline")) c->style |= DN_ST_UNDER;
        if (VIS("line-through")) c->style |= DN_ST_STRIKE;
        if (VIS("none")) c->style &= (u16)~(DN_ST_UNDER | DN_ST_STRIKE);
      }
      else if (!strcmp(prop, "text-align")) { if (VIS("center")) c->align = DN_AL_CENTER; else if (VIS("right")) c->align = DN_AL_RIGHT; else if (VIS("left")) c->align = DN_AL_LEFT; }
      else if (!strcmp(prop, "display")) { if (VIS("none")) c->hidden = 1; }
      else if (!strcmp(prop, "visibility")) { if (VIS("hidden") || VIS("collapse")) c->hidden = 1; }
      else if (!strcmp(prop, "mso-hide")) { if (VIS("all")) c->hidden = 1; }
      else if (!strcmp(prop, "opacity")) { if (vl >= 1 && v[0] == '0' && (vl == 1 || strspn(v + 1, ".0") >= vl - 1)) c->hidden = 1; }
      else if (!strcmp(prop, "font-size")) {
        double x = atof(v);
        if (vl && (v[0] >= '0' && v[0] <= '9') && ((VIS("px") && x <= 2) || (VIS("pt") && x <= 1.5) || (VIS("em") && x <= 0.15) || x == 0)) c->hidden = 1;
        else if (VIS("px") && x >= 20) c->style |= DN_ST_BIG;
        else if (VIS("px") && x <= 11 && x > 2) c->style |= DN_ST_SMALL;
        else if (VIS("pt") && x >= 14) c->style |= DN_ST_BIG;
        else if (VIS("pt") && x <= 8 && x > 1.5) c->style |= DN_ST_SMALL;
        if (!c->hidden && x > 0 && x < 100) { if (VIS("pt")) c->pt = (u8)(x + 0.5); else if (VIS("px")) c->pt = (u8)(x * 0.75 + 0.5); }
      }
      else if (!strcmp(prop, "max-height") || !strcmp(prop, "height")) { if (vl && v[0] == '0' && (vl == 1 || !(v[1] >= '0' && v[1] <= '9') ) && atof(v) == 0) mh0 = 1; }
      else if (!strcmp(prop, "overflow")) { if (VIS("hidden")) ovh = 1; }
      else if (!strcmp(prop, "font-family")) { if (VIS("monospace") || VIS("courier") || VIS("consolas")) c->style |= DN_ST_MONO; c->face = (u8)dn_html_face(v, vl); }
#undef VIS
    }
  }
  if (mh0 && ovh) c->hidden = 1;
}

/* pop elements until (and including) stack index k */
static void pop_to(P *p, int k)
{
  if (k < 1) return;
  while (p->sp > k) {
    int t = top(p)->tag;
    p->sp--;
    if (tags[t].flags & F_BLOCK || t == T_BR) { flush(p); if (tags[t].flags & F_SPACE) p->gap = 1; }
    if (t == T_Q) { /* closing quote handled at the end tag */ }
  }
}

/* the innermost open element with tag t, not looking past one of the stoppers; -1 if none */
static int find_open(P *p, int t, const int *stop)
{
  int i, k;
  for (i = p->sp - 1; i >= 1; i--) {
    if (p->st[i].tag == t) return i;
    for (k = 0; stop[k]; k++) if (p->st[i].tag == stop[k]) return -1;
  }
  return -1;
}

static int add_link(P *p, const char *href)
{
  DnDoc *d = p->d;
  char *h;
  const char *q = href;
  while (*q == ' ') q++;
  /* only places people go: no scripts, no data */
  if (!*q || dn_casestarts(q, "javascript:") || dn_casestarts(q, "vbscript:") || dn_casestarts(q, "data:") || dn_casestarts(q, "file:")) return -1;
  if (d->nlinks >= 5000) return -1;
  if (!grow((void **)&d->links, &d->cap_l, d->nlinks + 1, sizeof *d->links) || !(h = dn_strdup(q))) { p->oom = 1; return -1; }
  d->links[d->nlinks] = h;
  return d->nlinks++;
}

static void add_image(P *p, const Attr *at, int nat)
{
  DnDoc *d = p->d;
  Ctx *c = top(p);
  const Attr *a = attr(at, nat, "src");
  char *src, *alt = NULL;
  int kind, w, h;
  DnBlock *b;
  if (c->hidden || c->drop || !a) return;
  if (!(src = attr_text(a))) { p->oom = 1; return; }
  if (dn_casestarts(src, "cid:")) kind = DN_IMG_CID;
  else if (dn_casestarts(src, "data:image/")) kind = DN_IMG_DATA;
  else if (dn_casestarts(src, "http://") || dn_casestarts(src, "https://") || !strncmp(src, "//", 2)) kind = DN_IMG_REMOTE;
  else kind = DN_IMG_OTHER;
  w = attr_int(at, nat, "width", -1);
  h = attr_int(at, nat, "height", -1);
  if (kind == DN_IMG_REMOTE) d->remote++;
  /* tracking pixels and spacers get no block */
  if ((w >= 0 && w <= 2) || (h >= 0 && h <= 2) || kind == DN_IMG_OTHER) { dn_free(src); return; }
  if ((a = attr(at, nat, "alt")) && !(alt = attr_text(a))) { dn_free(src); p->oom = 1; return; }
  if (d->nimages >= 2000 || !grow((void **)&d->images, &d->cap_i, d->nimages + 1, sizeof *d->images)) {
    dn_free(src); dn_free(alt);
    if (d->nimages >= 2000) d->truncated = 1; else p->oom = 1;
    return;
  }
  flush(p);
  if (!(b = new_block(p, DN_BK_IMAGE))) { dn_free(src); dn_free(alt); return; }
  b->image = (s16)d->nimages;
  d->images[d->nimages].src = src;
  d->images[d->nimages].alt = alt;
  d->images[d->nimages].width = w;
  d->images[d->nimages].height = h;
  d->images[d->nimages].kind = kind;
  d->images[d->nimages].link = c->link;
  d->nimages++;
}

/* (round 4) a <style> sheet's simple rules kept (at most 300, 64 KB of sheet); @media and the like,
   and selectors with descendants, children, attributes or pseudo-classes, are passed over */
#define CSS_MAX_RULES 300
static void parse_sheet(P *p, const char *s, size_t n)
{
  size_t i = 0;
  if (n > 65536) n = 65536;
  while (i < n && p->nrules < CSS_MAX_RULES && !p->oom) {
    size_t sel, se, b, e, k;
    int depth;
    /* comments and white space */
    while (i < n && (dn_is_space((u8)s[i]) || s[i] == '<' || s[i] == '>' || s[i] == '!' || s[i] == '-')) i++;
    if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') { const char *c = dn_memcasemem(s + i + 2, n - i - 2, "*/", 2); i = c ? (size_t)(c - s) + 2 : n; continue; }
    if (i >= n) break;
    sel = i;
    while (i < n && s[i] != '{' && s[i] != ';') i++;
    if (i >= n) break;
    if (s[i] == ';') { i++; continue; }                  /* @import ...; */
    se = i;
    b = ++i;
    for (depth = 1, e = b; e < n && depth; e++) { if (s[e] == '{') depth++; else if (s[e] == '}') depth--; }
    i = e;
    if (depth || s[sel] == '@') continue;                /* @media { ... } and broken blocks: passed over */
    e--;                                                 /* the closing brace */
    /* each selector of the list */
    for (k = sel; k < se;) {
      size_t a = k, z;
      while (k < se && s[k] != ',') k++;
      z = k;
      k++;
      while (a < z && dn_is_space((u8)s[a])) a++;
      while (z > a && dn_is_space((u8)s[z - 1])) z--;
      if (z <= a || z - a > 60) continue;
      {
        struct CssRule r, *nv;
        size_t q = a;
        char tag[16];
        int tl = 0, ok = 1;
        memset(&r, 0, sizeof r);
        while (q < z && tl < 15 && (((s[q] | 32) >= 'a' && (s[q] | 32) <= 'z') || (s[q] >= '0' && s[q] <= '9'))) tag[tl++] = (char)(s[q++] | 32);
        tag[tl] = 0;
        if (tl) { r.tag = tag_id(tag); if (r.tag < 0) ok = 0; } else { r.tag = -1; if (q < z && s[q] == '*') q++; }
        while (ok && q < z) {
          char *dst; size_t dl = 0;
          if (s[q] == '.') dst = r.cls; else if (s[q] == '#') dst = r.id; else { ok = 0; break; }
          if (dst[0]) { ok = 0; break; }                 /* two classes: passed over */
          q++;
          while (q < z && dl < 39 && (((s[q] | 32) >= 'a' && (s[q] | 32) <= 'z') || (s[q] >= '0' && s[q] <= '9') || s[q] == '-' || s[q] == '_')) dst[dl++] = s[q++];
          dst[dl] = 0;
          if (!dl) ok = 0;
        }
        if (!ok || (r.tag == -1 && !r.cls[0] && !r.id[0] && !(z - a == 1 && s[a] == '*'))) continue;
        if (!(r.decl = dn_strndup(s + b, e - b))) { p->oom = 1; return; }
        r.dn = e - b;
        if (!(nv = (struct CssRule *)dn_realloc(p->rules, (size_t)(p->nrules + 1) * sizeof *nv))) { dn_free(r.decl); p->oom = 1; return; }
        p->rules = nv;
        p->rules[p->nrules++] = r;
        if (p->nrules >= CSS_MAX_RULES) return;
      }
    }
  }
}
static int has_class(const Attr *a, const char *cls)
{
  size_t i = 0, cl = strlen(cls);
  if (!a) return 0;
  while (i < a->vl) {
    size_t j;
    while (i < a->vl && dn_is_space((u8)a->v[i])) i++;
    j = i;
    while (j < a->vl && !dn_is_space((u8)a->v[j])) j++;
    if (j - i == cl && !memcmp(a->v + i, cls, cl)) return 1;
    i = j;
  }
  return 0;
}
static void apply_sheet(P *p, Ctx *nc, int t, const Attr *at, int nat, u32 *bbg)
{
  int i;
  const Attr *ca = p->nrules ? attr(at, nat, "class") : NULL, *ia = p->nrules ? attr(at, nat, "id") : NULL;
  for (i = 0; i < p->nrules; i++) {
    const struct CssRule *r = &p->rules[i];
    if (r->tag >= 0 && r->tag != t) continue;
    if (r->cls[0] && !has_class(ca, r->cls)) continue;
    if (r->id[0] && !(ia && ia->vl == strlen(r->id) && !memcmp(ia->v, r->id, ia->vl))) continue;
    apply_style(nc, r->decl, r->dn, bbg);
  }
}
static void start_tag(P *p, int t, const Attr *at, int nat, int selfclose)
{
  static const int stop_p[] = { T_TABLE, T_TD, T_TH, T_LI, T_BLOCKQUOTE, T_DIV, T_BUTTON, 0 };
  static const int stop_li[] = { T_UL, T_OL, T_MENU, T_TABLE, 0 };
  static const int stop_cell[] = { T_TABLE, 0 };
  static const int stop_dl[] = { T_DL, T_TABLE, 0 };
  Ctx *c, nc;
  const Attr *a;
  int k;
  /* elements that close their open sibling */
  if (t == T_P || (tags[t].flags & F_BLOCK && t != T_TD && t != T_TH && t != T_TR && t != T_LI && t != T_BODY && t != T_HTML && t != T_TBODY && t != T_THEAD && t != T_TFOOT && t != T_DT && t != T_DD)) {
    if ((k = find_open(p, T_P, stop_p)) > 0 && (t == T_P || (t >= T_H1 && t <= T_H6) || t == T_UL || t == T_OL || t == T_TABLE || t == T_PRE || t == T_BLOCKQUOTE || t == T_HR || t == T_DIV)) pop_to(p, k);
  }
  if (t == T_LI && (k = find_open(p, T_LI, stop_li)) > 0) pop_to(p, k);
  if ((t == T_DT || t == T_DD) && ((k = find_open(p, T_DD, stop_dl)) > 0 || (k = find_open(p, T_DT, stop_dl)) > 0)) pop_to(p, k);
  if (t == T_TD || t == T_TH) {
    int k1 = find_open(p, T_TD, stop_cell), k2 = find_open(p, T_TH, stop_cell);
    k = k1 > k2 ? k1 : k2;
    if (k > 0) pop_to(p, k);
  }
  if (t == T_TR) {
    int kt;
    if ((k = find_open(p, T_TR, stop_cell)) > 0) pop_to(p, k);
    else {
      int k1 = find_open(p, T_TD, stop_cell), k2 = find_open(p, T_TH, stop_cell);
      kt = k1 > k2 ? k1 : k2;
      if (kt > 0) pop_to(p, kt);
    }
  }
  c = top(p);
  if (t == T_BR) {
    if (c->hidden || c->drop) return;
    if (ensure(p)) add_text(p, "\n", 1);
    p->space_pending = 0;
    return;
  }
  if (t == T_HR) {
    if (c->hidden || c->drop) return;
    flush(p);
    new_block(p, DN_BK_RULE);
    p->gap = 0;
    return;
  }
  if (t == T_IMG) { add_image(p, at, nat); return; }
  if (tags[t].flags & F_VOID) return;
  if (tags[t].flags & F_BLOCK) {
    flush(p);
    p->space_pending = 0;
    if (tags[t].flags & F_SPACE) p->gap = 1;
  }
  nc = *c;
  nc.tag = (u8)t;
  nc.li_used = 0;
  if (tags[t].flags & F_DROP) nc.drop = 1;
  switch (t) {
  case T_B: case T_STRONG: nc.style |= DN_ST_BOLD; break;
  case T_I: case T_EM: case T_CITE: case T_VAR: case T_ADDRESS: nc.style |= DN_ST_ITALIC; break;
  case T_U: case T_INS: nc.style |= DN_ST_UNDER; break;
  case T_S: case T_STRIKE: case T_DEL: nc.style |= DN_ST_STRIKE; break;
  case T_CODE: case T_TT: case T_KBD: case T_SAMP: nc.style |= DN_ST_MONO; break;
  case T_SUP: nc.style |= DN_ST_SUP; break;
  case T_SUB: nc.style |= DN_ST_SUB; break;
  case T_SMALL: nc.style |= DN_ST_SMALL; break;
  case T_BIG: nc.style |= DN_ST_BIG; break;
  case T_MARK: nc.bg = 0xFFFF00 | DN_COLOR_SET; break;
  case T_PRE: case T_XMP: case T_LISTING: case T_PLAINTEXT: case T_TEXTAREA: nc.pre = 1; nc.style |= DN_ST_MONO; break;
  case T_H1: case T_H2: case T_H3: case T_H4: case T_H5: case T_H6: nc.heading = (u8)(t - T_H1 + 1); nc.style |= DN_ST_BOLD; break;
  case T_CENTER: nc.align = DN_AL_CENTER; break;
  case T_BLOCKQUOTE: if (nc.quote < 20) nc.quote++; break;
  case T_UL: case T_MENU: case T_OL:
    if (nc.indent < 20) nc.indent++;
    nc.ordered = t == T_OL;
    nc.counter = (s16)(t == T_OL ? attr_int(at, nat, "start", 1) : 0);
    break;
  case T_DD: if (nc.indent < 20) nc.indent++; break;
  case T_DT: nc.style |= DN_ST_BOLD; break;
  case T_LI: {
    int list = -1, i;
    for (i = p->sp - 1; i >= 1; i--) if (p->st[i].tag == T_OL || p->st[i].tag == T_UL || p->st[i].tag == T_MENU) { list = i; break; }
    nc.li = (s16)p->sp;
    if (list >= 0 && p->st[list].ordered) {
      int v = attr_int(at, nat, "value", -1);
      if (v >= 0) p->st[list].counter = (s16)v;
      nc.number = p->st[list].counter;
      if (p->st[list].counter < 32000) p->st[list].counter++;
    } else nc.number = 0;
    if (list < 0 && nc.indent < 20) nc.indent++;
    break;
  }
  case T_A:
    if ((a = attr(at, nat, "href"))) {
      char *h = attr_text(a);
      if (!h) p->oom = 1;
      else { nc.link = (s16)add_link(p, h); dn_free(h); }
    }
    break;
  case T_FONT:
    if ((a = attr(at, nat, "color"))) { u32 x = dn_html_color(a->v, a->vl); if (x) nc.color = x; }
    if ((a = attr(at, nat, "face"))) { if (dn_memcasemem(a->v, a->vl, "courier", 7) || dn_memcasemem(a->v, a->vl, "mono", 4)) nc.style |= DN_ST_MONO; nc.face = (u8)dn_html_face(a->v, a->vl); }
    if ((a = attr(at, nat, "size")) && a->vl) {
      static const u8 fpt[8] = { 0, 8, 10, 12, 14, 18, 24, 36 };
      if (a->v[0] == '1') nc.style |= DN_ST_SMALL; else if (a->v[0] >= '5' || (a->v[0] == '+' && a->vl > 1 && a->v[1] >= '2')) nc.style |= DN_ST_BIG;
      if (a->v[0] >= '1' && a->v[0] <= '7') nc.pt = fpt[a->v[0] - '0'];
    }
    break;
  case T_TABLE: {
    DnDoc *d = p->d;
    if (d->ntables < DN_HTML_MAX_TABLES && grow((void **)&d->tables, &d->cap_t, d->ntables + 1, sizeof *d->tables)) {
      int *cc = (int *)dn_realloc(p->curcol, (size_t)(d->ntables + 1) * sizeof *cc);
      if (!cc) { p->oom = 1; break; }
      p->curcol = cc;
      cc[d->ntables] = 0;
      d->tables[d->ntables].parent = c->table;
      d->tables[d->ntables].depth = c->table >= 0 ? d->tables[c->table].depth + 1 : 1;
      d->tables[d->ntables].rows = 0;
      d->tables[d->ntables].cols = 0;
      d->tables[d->ntables].border = attr_int(at, nat, "border", 0);
      nc.table = (s16)d->ntables++;
      nc.row = -1;
      nc.col = 0;
      nc.colspan = 1;
    } else if (d->ntables >= DN_HTML_MAX_TABLES) d->truncated = 1;
    else p->oom = 1;
    break;
  }
  case T_TR:
    if (nc.table >= 0) {
      DnTable *tb = &p->d->tables[nc.table];
      nc.row = (s16)(tb->rows < 32000 ? tb->rows : 31999);
      if (tb->rows < 32000) tb->rows++;
      p->curcol[nc.table] = 0;
    }
    break;
  case T_TD: case T_TH:
    if (nc.table >= 0) {
      DnTable *tb = &p->d->tables[nc.table];
      int span = attr_int(at, nat, "colspan", 1);
      if (span < 1) span = 1;
      if (span > 64) span = 64;
      if (nc.row < 0) { nc.row = (s16)tb->rows; if (tb->rows < 32000) tb->rows++; }
      nc.col = (s16)(p->curcol[nc.table] < 1000 ? p->curcol[nc.table] : 999);
      nc.colspan = (s16)span;
      p->curcol[nc.table] += span;
      if (p->curcol[nc.table] > tb->cols) tb->cols = p->curcol[nc.table] > 1000 ? 1000 : p->curcol[nc.table];
      nc.blockbg = 0;
    }
    if (t == T_TH) { nc.style |= DN_ST_BOLD; nc.align = DN_AL_CENTER; }
    break;
  }
  /* old attributes and the style attribute */
  if ((a = attr(at, nat, "align"))) {
    if (dn_memcasemem(a->v, a->vl, "center", 6)) nc.align = DN_AL_CENTER;
    else if (dn_memcasemem(a->v, a->vl, "right", 5)) nc.align = DN_AL_RIGHT;
    else if (dn_memcasemem(a->v, a->vl, "left", 4)) nc.align = DN_AL_LEFT;
  }
  if ((a = attr(at, nat, "bgcolor"))) { u32 x = dn_html_color(a->v, a->vl); if (x) { nc.blockbg = x; if (t == T_BODY) p->d->bgcolor = x; } }
  if (attr(at, nat, "hidden")) nc.hidden = 1;
  if (p->nrules || (a = attr(at, nat, "style"))) {
    u32 bbg = 0;
    if (p->nrules) apply_sheet(p, &nc, t, at, nat, &bbg);
    if ((a = attr(at, nat, "style"))) apply_style(&nc, a->v, a->vl, &bbg);
    if (bbg && (tags[t].flags & F_BLOCK)) { nc.blockbg = bbg; if (t == T_BODY) p->d->bgcolor = bbg; }
    if (bbg && (tags[t].flags & F_BLOCK)) nc.bg = 0;   /* a block's background is the block's, not its text's */
  }
  if (t == T_Q && !nc.hidden) text(p, "\"", 1, 1);
  if (selfclose && !(tags[t].flags & F_BLOCK)) return;
  if (p->sp < DN_HTML_MAX_DEPTH) p->st[p->sp++] = nc;
  else p->d->truncated = 1;
}

static void end_tag(P *p, int t)
{
  int i;
  if (t == T_BR) { start_tag(p, T_BR, NULL, 0, 0); return; }     /* </br> is a <br> (HTML5) */
  static const int stop_p[] = { T_TABLE, T_TD, T_TH, 0 };
  if (t == T_P && find_open(p, T_P, stop_p) < 0) { flush(p); p->gap = 1; return; }
  for (i = p->sp - 1; i >= 1; i--) {
    if (p->st[i].tag == t) {
      if (t == T_Q && !p->st[i].hidden) text(p, "\"", 1, 1);
      pop_to(p, i);
      return;
    }
    /* an end tag does not close past a table or cell it is outside of */
    if ((p->st[i].tag == T_TABLE || p->st[i].tag == T_TD || p->st[i].tag == T_TH) && t != T_TABLE && t != T_TD && t != T_TH && t != T_TR) return;
  }
}

static DnDoc *doc_new(void)
{
  DnDoc *d = (DnDoc *)dn_calloc(1, sizeof *d);
  if (d) dn_buf_init(&d->text);
  return d;
}

void dn_doc_free(DnDoc *d)
{
  int i;
  if (!d) return;
  dn_buf_free(&d->text);
  for (i = 0; i < d->nimages; i++) { dn_free(d->images[i].src); dn_free(d->images[i].alt); }
  for (i = 0; i < d->nlinks; i++) dn_free(d->links[i]);
  dn_free(d->blocks); dn_free(d->runs); dn_free(d->images); dn_free(d->links); dn_free(d->tables); dn_free(d->title);
  dn_free(d);
}

static void init_ctx(Ctx *c)
{
  memset(c, 0, sizeof *c);
  c->tag = T_UNKNOWN;
  c->link = -1;
  c->li = -1;
  c->table = -1;
  c->row = -1;
  c->colspan = 1;
}

int dn_html_parse(const char *s, size_t n, DnDoc **out)
{
  P *p;
  size_t i = 0, run = 0;
  int r = DN_OK;
  *out = NULL;
  if (!(p = (P *)dn_calloc(1, sizeof *p))) return DN_ENOMEM;
  if (!(p->d = doc_new())) { dn_free(p); return DN_ENOMEM; }
  if (n > DN_HTML_MAX_INPUT) { n = DN_HTML_MAX_INPUT; p->d->truncated = 1; }
  init_ctx(&p->st[0]);
  p->sp = 1;
  while (i < n && !p->oom) {
    if (s[i] != '<') { i++; continue; }
    /* what can follow '<' to make it markup */
    if (i + 1 < n && (s[i + 1] == '!' || s[i + 1] == '?' || s[i + 1] == '/' || ((s[i + 1] | 32) >= 'a' && (s[i + 1] | 32) <= 'z'))) {
      if (i > run) text(p, s + run, i - run, 0);
      if (s[i + 1] == '!' && i + 3 < n && s[i + 2] == '-' && s[i + 3] == '-') {
        const char *e = NULL;
        size_t j;
        for (j = i + 4; j + 2 < n; j++) {
          if (s[j] == '-' && s[j + 1] == '-' && s[j + 2] == '>') { e = s + j + 3; break; }
          if (j + 3 < n && s[j] == '-' && s[j + 1] == '-' && s[j + 2] == '!' && s[j + 3] == '>') { e = s + j + 4; break; }
        }
        i = e ? (size_t)(e - s) : n;
        run = i;
        continue;
      }
      if (s[i + 1] == '!' || s[i + 1] == '?') {     /* doctype, CDATA, processing instructions: skipped */
        const char *e = (const char *)memchr(s + i, '>', n - i);
        i = e ? (size_t)(e - s) + 1 : n;
        run = i;
        continue;
      }
      {
        char name[16];
        int closing, selfclose, nat, t;
        Attr at[MAX_ATTRS];
        size_t len;
        parse_tag(s + i, n - i, &len, name, &closing, &selfclose, at, &nat);
        t = tag_id(name);
        if (!name[0]) { /* "</ >" and such */ i += len; run = i; continue; }
        if (closing) end_tag(p, t);
        else {
          start_tag(p, t, at, nat, selfclose);
          if (tags[t].flags & F_RAW) {
            /* raw text up to its end tag */
            size_t j = i + len, nl = strlen(name), e = n, after = n;
            for (; j + 2 + nl <= n; j++)
              if (s[j] == '<' && s[j + 1] == '/' && !dn_ncasecmp(s + j + 2, name, nl) && (j + 2 + nl == n || !(((s[j + 2 + nl]) | 32) >= 'a' && ((s[j + 2 + nl]) | 32) <= 'z'))) {
                const char *g = (const char *)memchr(s + j, '>', n - j);
                e = j;
                after = g ? (size_t)(g - s) + 1 : n;
                break;
              }
            if (t == T_TITLE && !p->d->title) {
              DnBuf tb;
              size_t q = i + len;
              dn_buf_init(&tb);
              while (q < e) {
                u32 cp;
                size_t k;
                if (s[q] == '&' && (k = dn_html_entity(s + q, e - q, &cp))) { dn_utf8_put(&tb, cp); q += k; continue; }
                dn_buf_addc(&tb, dn_is_space((u8)s[q]) ? ' ' : s[q]);
                q++;
              }
              p->d->title = dn_buf_take(&tb);
              if (p->d->title) { char *tt = dn_trim(p->d->title); memmove(p->d->title, tt, strlen(tt) + 1); }
            } else if (t == T_STYLE) parse_sheet(p, s + i + len, e - (i + len));
            else if (!(tags[t].flags & F_DROP)) text(p, s + i + len, e - (i + len), t != T_TEXTAREA);
            end_tag(p, t);
            i = after;
            run = i;
            continue;
          }
        }
        i += len;
        run = i;
        continue;
      }
    }
    i++;
  }
  if (run < n && !p->oom) text(p, s + run, n - run, 0);
  flush(p);
  if (p->oom || p->d->text.oom) r = DN_ENOMEM;
  dn_free(p->curcol);
  { int k; for (k = 0; k < p->nrules; k++) dn_free(p->rules[k].decl); dn_free(p->rules); }
  if (r) dn_doc_free(p->d);
  else *out = p->d;
  dn_free(p);
  return r;
}

/* ---- plain text */
static int is_url_start(const char *s, size_t n)
{
  return (n > 7 && !dn_ncasecmp(s, "http://", 7)) || (n > 8 && !dn_ncasecmp(s, "https://", 8)) || (n > 4 && !dn_ncasecmp(s, "www.", 4)) || (n > 7 && !dn_ncasecmp(s, "mailto:", 7));
}

int dn_text_doc(const char *s, size_t n, DnDoc **out)
{
  P *p;
  size_t i = 0;
  int r = DN_OK;
  *out = NULL;
  if (!(p = (P *)dn_calloc(1, sizeof *p))) return DN_ENOMEM;
  if (!(p->d = doc_new())) { dn_free(p); return DN_ENOMEM; }
  if (n > DN_HTML_MAX_INPUT) { n = DN_HTML_MAX_INPUT; p->d->truncated = 1; }
  init_ctx(&p->st[0]);
  p->sp = 1;
  while (i < n && !p->oom && !p->d->truncated) {
    size_t e = i, a;
    int depth = 0;
    while (e < n && s[e] != '\n') e++;
    a = i;
    while (a < e && s[a] == '>') { depth++; a++; if (a < e && s[a] == ' ' && a + 1 < e && s[a + 1] == '>') a++; }
    if (depth && a < e && s[a] == ' ') a++;
    {
      size_t ce = e;
      Ctx *c = top(p);
      if (ce > a && s[ce - 1] == '\r') ce--;
      c->quote = (u8)(depth > 20 ? 20 : depth);
      if (ce == a) { p->gap = 1; }
      else {
        size_t k = a, run = a;
        if (!new_block(p, DN_BK_PARA)) break;
        p->open = 1;
        while (k < ce) {
          if ((k == a || s[k - 1] == ' ' || s[k - 1] == '<' || s[k - 1] == '(') && is_url_start(s + k, ce - k)) {
            size_t u = k;
            char *href;
            DnBuf hb;
            while (u < ce && s[u] != ' ' && s[u] != '>' && s[u] != '<' && s[u] != '"') u++;
            while (u > k && (s[u - 1] == '.' || s[u - 1] == ',' || s[u - 1] == ')' || s[u - 1] == ';' || s[u - 1] == ':')) u--;
            if (k > run) add_text(p, s + run, k - run);
            dn_buf_init(&hb);
            if (!dn_ncasecmp(s + k, "www.", 4)) dn_buf_adds(&hb, "http://");
            dn_buf_add(&hb, s + k, u - k);
            href = dn_buf_take(&hb);
            if (!href) { p->oom = 1; break; }
            c->link = (s16)add_link(p, href);
            dn_free(href);
            add_text(p, s + k, u - k);
            c->link = -1;
            k = run = u;
            continue;
          }
          k++;
        }
        if (ce > run) add_text(p, s + run, ce - run);
        flush(p);
      }
    }
    i = e < n ? e + 1 : e;
  }
  if (p->oom || p->d->text.oom) r = DN_ENOMEM;
  if (r) dn_doc_free(p->d);
  else *out = p->d;
  dn_free(p->curcol);
  dn_free(p);
  return r;
}

const char *dn_block_text(const DnDoc *d, const DnBlock *b, size_t *len)
{
  if (!b->nrun) { *len = 0; return ""; }
  {
    const DnRun *f = &d->runs[b->run], *l = &d->runs[b->run + b->nrun - 1];
    *len = l->off + l->len - f->off;
    return d->text.p + f->off;
  }
}

char *dn_doc_text(const DnDoc *d)
{
  DnBuf o;
  int i;
  dn_buf_init(&o);
  for (i = 0; i < d->nblocks; i++) {
    const DnBlock *b = &d->blocks[i];
    size_t len, k;
    const char *t = dn_block_text(d, b, &len);
    int q, same_row = i > 0 && b->table >= 0 && d->blocks[i - 1].table == b->table && d->blocks[i - 1].row == b->row;
    if (i > 0) {
      if (same_row && d->blocks[i - 1].col != b->col) dn_buf_addc(&o, '\t');
      else {
        dn_buf_addc(&o, '\n');
        if (b->space && !same_row) {
          for (q = 0; q < b->quote; q++) dn_buf_addc(&o, '>');
          dn_buf_addc(&o, '\n');
        }
      }
    }
    if (!same_row || d->blocks[i - 1].col == b->col) for (q = 0; q < b->quote; q++) dn_buf_adds(&o, q + 1 == b->quote ? "> " : ">");
    if (b->kind == DN_BK_ITEM) {
      for (q = 1; q < b->level; q++) dn_buf_adds(&o, "  ");
      if (b->number) dn_buf_printf(&o, "%d. ", b->number); else dn_buf_adds(&o, "- ");
    } else if (b->indent && b->kind != DN_BK_PRE) for (q = 0; q < b->indent; q++) dn_buf_adds(&o, "  ");
    if (b->kind == DN_BK_RULE) { dn_buf_adds(&o, "----------------------------------------"); continue; }
    if (b->kind == DN_BK_IMAGE) {
      const DnImage *im = &d->images[b->image];
      dn_buf_printf(&o, "[%s]", im->alt && im->alt[0] ? im->alt : "picture");
      continue;
    }
    for (k = 0; k < len; k++) {
      dn_buf_addc(&o, t[k]);
      if (t[k] == '\n' && b->quote && k + 1 < len) for (q = 0; q < b->quote; q++) dn_buf_adds(&o, q + 1 == b->quote ? "> " : ">");
    }
  }
  if (o.n) dn_buf_addc(&o, '\n');
  return dn_buf_take(&o);
}

char *dn_html_to_text(const char *html, size_t n)
{
  DnDoc *d;
  char *t;
  if (dn_html_parse(html, n, &d)) return NULL;
  t = dn_doc_text(d);
  dn_doc_free(d);
  return t;
}

/* ---- (round 4) the inside of <body> for quoting */
static const char *ci_find(const char *s, const char *e, const char *w)
{
  size_t n = strlen(w);
  for (; s + n <= e; s++) if (!dn_ncasecmp(s, w, n)) return s;
  return NULL;
}
int dn_html_body_inner(const char *html, size_t n, DnBuf *out)
{
  const char *s = html, *e = html + (n > DN_HTML_MAX_INPUT ? DN_HTML_MAX_INPUT : n), *b, *q;
  static const char *const drop[] = { "script", "style", "head", "title", "object", "iframe", "applet", "noscript" };
  dn_buf_clear(out);
  if ((b = ci_find(s, e, "<body")) && (b[5] == '>' || dn_is_space((unsigned char)b[5]))) {
    const char *gt = memchr(b, '>', (size_t)(e - b));
    if (gt) s = gt + 1;
    if ((q = ci_find(s, e, "</body"))) e = q;
  }
  while (s < e) {
    const char *lt = memchr(s, '<', (size_t)(e - s));
    int i, skipped = 0;
    if (!lt) { dn_buf_add(out, s, (size_t)(e - s)); break; }
    dn_buf_add(out, s, (size_t)(lt - s));
    s = lt;
    if (e - s >= 4 && !memcmp(s, "<!--", 4)) { const char *c = ci_find(s + 4, e, "-->"); s = c ? c + 3 : e; continue; }
    for (i = 0; i < (int)(sizeof drop / sizeof drop[0]); i++) {
      size_t k = strlen(drop[i]);
      if ((size_t)(e - s) > k + 1 && !dn_ncasecmp(s + 1, drop[i], k) && (s[k + 1] == '>' || s[k + 1] == '/' || dn_is_space((unsigned char)s[k + 1]))) {
        char close[24];
        const char *c;
        snprintf(close, sizeof close, "</%s", drop[i]);
        c = ci_find(s, e, close);
        if (c) { const char *gt = memchr(c, '>', (size_t)(e - c)); s = gt ? gt + 1 : e; }
        else s = e;                     /* never closed: the rest is its */
        skipped = 1;
        break;
      }
    }
    if (skipped) continue;
    if ((size_t)(e - s) > 5 && (!dn_ncasecmp(s, "<html", 5) || !dn_ncasecmp(s, "</html", 6) || !dn_ncasecmp(s, "<meta", 5) || !dn_ncasecmp(s, "<base", 5) || !dn_ncasecmp(s, "<link", 5) || !dn_ncasecmp(s, "<embed", 6) || !dn_ncasecmp(s, "<!doctype", 9))) {
      const char *gt = memchr(s, '>', (size_t)(e - s));
      s = gt ? gt + 1 : e;
      continue;
    }
    dn_buf_addc(out, '<');
    s++;
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}
