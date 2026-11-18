/* mime.c - see mime.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "mime.h"
#include "transfer.h"
#include "charset.h"
#include "flowed.h"

static void part_free(DnPart *p)
{
  dn_free(p->type); dn_free(p->charset); dn_free(p->name); dn_free(p->cid); dn_free(p->disposition);
}

void dn_mime_free(DnMime *m)
{
  int i;
  for (i = 0; i < m->np; i++) part_free(&m->p[i]);
  dn_free(m->p);
  dn_fields_free(&m->top);
  m->p = NULL;
  m->np = 0;
}

/* the boundary's delimiter lines in body [s, s+n): the parts between them as offsets */
static int next_delim(const char *s, size_t n, size_t from, const char *bd, size_t bl, size_t *ls, size_t *le, int *close)
{
  size_t i = from;
  while (i + 2 + bl <= n) {
    if ((i == 0 || s[i - 1] == '\n') && s[i] == '-' && s[i + 1] == '-' && !memcmp(s + i + 2, bd, bl)) {
      size_t j = i + 2 + bl;
      int cl = 0;
      if (j + 2 <= n && s[j] == '-' && s[j + 1] == '-') { cl = 1; j += 2; }
      /* only white space may follow on the line (RFC 2046 5.1.1's transport padding) */
      while (j < n && (s[j] == ' ' || s[j] == '\t')) j++;
      if (j >= n || s[j] == '\r' || s[j] == '\n') {
        if (j < n && s[j] == '\r') j++;
        if (j < n && s[j] == '\n') j++;
        *ls = i;
        *le = j;
        *close = cl;
        return 1;
      }
    }
    /* to the next line */
    while (i < n && s[i] != '\n') i++;
    i++;
  }
  return 0;
}

static int add_part(DnMime *m, int parent, int depth, size_t off, size_t len, const char *deftype);

static int split_multipart(DnMime *m, int me, size_t boff, size_t blen, const char *bd, const char *deftype)
{
  const char *s = m->raw + boff;
  size_t bl = strlen(bd), pos = 0, ls, le, start = 0;
  int cl, have = 0, r;
  if (!bl || bl > 200) return 0;
  while (next_delim(s, blen, pos, bd, bl, &ls, &le, &cl)) {
    if (have) {
      size_t end = ls;
      /* the line break before a delimiter belongs to it */
      if (end > start && s[end - 1] == '\n') end--;
      if (end > start && s[end - 1] == '\r') end--;
      if ((r = add_part(m, me, m->p[me].depth + 1, boff + start, end - start, deftype))) return r;
      m->p[me].nchild++;
    }
    if (cl) return 1;
    have = 1;
    start = le;
    pos = le;
  }
  if (have) {   /* no closing delimiter: the last part runs to the end */
    if ((r = add_part(m, me, m->p[me].depth + 1, boff + start, blen - start, deftype))) return r;
    m->p[me].nchild++;
    return 1;
  }
  return 0;
}

static int add_part(DnMime *m, int parent, int depth, size_t off, size_t len, const char *deftype)
{
  DnFields f;
  DnParams ct, cd;
  size_t body;
  DnPart *p;
  int me, r = DN_OK;
  char *v;
  if (m->np >= DN_MIME_PARTS || depth > DN_MIME_DEPTH) { m->truncated = 1; return DN_OK; }
  if (dn_fields_parse(m->raw + off, len, &f, &body)) return DN_ENOMEM;
  if (m->np == 0 || (m->np >= 8 && !(m->np & (m->np - 1)))) {
    /* room for 8, then doubled: one part at a time would copy the array a thousand times, and on
       AmigaOS leave the memory in pieces (vamos ran out of 8 MB on DN_MIME_PARTS parts) */
    DnPart *np = (DnPart *)dn_realloc(m->p, (size_t)(m->np ? m->np * 2 : 8) * sizeof *np);
    if (!np) { dn_fields_free(&f); return DN_ENOMEM; }
    m->p = np;
  }
  me = m->np++;
  p = &m->p[me];
  memset(p, 0, sizeof *p);
  p->parent = parent;
  p->depth = depth;
  p->hoff = off;
  p->hlen = body;
  p->boff = off + body;
  p->blen = len - body;
  memset(&ct, 0, sizeof ct);
  memset(&cd, 0, sizeof cd);
  v = dn_field_raw(&f, "Content-Type");
  if (v && dn_params_parse(v, strlen(v), &ct)) r = DN_ENOMEM;
  dn_free(v);
  if (r == DN_OK && (!ct.token || !strchr(ct.token, '/'))) {   /* none or a broken one: the default */
    dn_free(ct.token);
    ct.token = dn_strdup(deftype);
  }
  p->type = ct.token;
  ct.token = NULL;
  if (r == DN_OK && !p->type) r = DN_ENOMEM;
  if (r == DN_OK) {
    const char *cs = dn_param(&ct, "charset"), *nm = dn_param(&ct, "name"), *fmt = dn_param(&ct, "format"), *ds = dn_param(&ct, "delsp");
    char *cte = dn_field_raw(&f, "Content-Transfer-Encoding"), *cid, *disp;
    p->cte = dn_cte_id(cte);
    dn_free(cte);
    if (cs && !(p->charset = dn_strdup(cs))) r = DN_ENOMEM;
    p->flowed = fmt && !dn_casecmp(fmt, "flowed");
    p->delsp = ds && !dn_casecmp(ds, "yes");
    disp = dn_field_raw(&f, "Content-Disposition");
    if (disp && r == DN_OK) {
      if (dn_params_parse(disp, strlen(disp), &cd)) r = DN_ENOMEM;
      else {
        const char *fn = dn_param(&cd, "filename");
        if (cd.token && (!strcmp(cd.token, "inline") || !strcmp(cd.token, "attachment"))) p->disposition = dn_strdup(cd.token);
        else if (cd.token && cd.token[0]) p->disposition = dn_strdup("attachment");   /* unknown: RFC 2183 says attachment */
        if (fn && fn[0]) p->name = dn_strdup(fn);
      }
    }
    dn_free(disp);
    if (!p->name && nm && nm[0]) p->name = dn_strdup(nm);
    cid = dn_field_raw(&f, "Content-ID");
    if (cid) {
      DnIds ids = { NULL, 0 };
      if (dn_ids_parse(cid, strlen(cid), &ids) == DN_OK && ids.n) { p->cid = ids.id[0]; ids.id[0] = dn_strdup(""); }
      else if (cid[0]) p->cid = dn_strdup(cid);
      dn_ids_free(&ids);
      dn_free(cid);
    }
    if (me == 0) { m->top = f; f.f = NULL; f.n = 0; }
  }
  dn_fields_free(&f);
  if (r == DN_OK && !strncmp(p->type, "multipart/", 10)) {
    const char *bd = dn_param(&ct, "boundary");
    char *bdc = bd ? dn_strdup(bd) : NULL;
    int ok = 0;
    if (bd && !bdc) r = DN_ENOMEM;
    else if (bdc && m->p[me].cte != CTE_BASE64 && m->p[me].cte != CTE_QP) {
      r = split_multipart(m, me, m->p[me].boff, m->p[me].blen, bdc, !strcmp(m->p[me].type, "multipart/digest") ? "message/rfc822" : "text/plain");
      ok = r > 0;
      if (r > 0) r = DN_OK;
    }
    dn_free(bdc);
    p = &m->p[me];
    if (r == DN_OK && !ok && !p->nchild) {
      /* no boundary, or none found: show what there is as text */
      dn_free(p->type);
      p->type = dn_strdup("text/plain");
      if (!p->type) r = DN_ENOMEM;
    }
  } else if (r == DN_OK && !strcmp(p->type, "message/rfc822") && p->cte != CTE_BASE64 && p->cte != CTE_QP) {
    r = add_part(m, me, depth + 1, p->boff, p->blen, "text/plain");
    if (r == DN_OK) m->p[me].nchild++;
  }
  dn_params_free(&ct);
  dn_params_free(&cd);
  return r;
}

int dn_part_is_multipart(const DnMime *m, int i) { return i >= 0 && i < m->np && !strncmp(m->p[i].type, "multipart/", 10); }

int dn_part_in(const DnMime *m, int i, const char *type)
{
  if (i < 0 || i >= m->np) return 0;
  for (i = m->p[i].parent; i >= 0; i = m->p[i].parent) if (!strcmp(m->p[i].type, type)) return 1;
  return 0;
}

static int is_att_disp(const DnPart *p) { return p->disposition && !strcmp(p->disposition, "attachment"); }

/* the bodies inside part i: the best plain text and HTML (-1 if none) */
static void choose(const DnMime *m, int i, int *text, int *html, int level)
{
  const DnPart *p = &m->p[i];
  int c;
  *text = *html = -1;
  if (level > DN_MIME_DEPTH) return;
  if (!strcmp(p->type, "text/plain") || !strcmp(p->type, "text/html") || !strcmp(p->type, "text/enriched")) {
    if (is_att_disp(p) && i != 0) return;
    if (p->name && i != 0 && p->disposition && strcmp(p->disposition, "inline")) return;
    if (!strcmp(p->type, "text/html")) *html = i; else *text = i;
    return;
  }
  if (strncmp(p->type, "multipart/", 10)) return;
  if (!strcmp(p->type, "multipart/alternative")) {
    /* the last of the alternatives is the one preferred (RFC 2046 5.1.4) */
    for (c = i + 1; c < m->np; c++) {
      int t, h;
      if (m->p[c].parent != i) continue;
      choose(m, c, &t, &h, level + 1);
      if (t >= 0) *text = t;
      if (h >= 0) *html = h;
    }
    return;
  }
  if (!strcmp(p->type, "multipart/encrypted")) return;
  /* mixed, related, signed, report and the rest: the first part that has a body */
  for (c = i + 1; c < m->np; c++) {
    int t, h;
    if (m->p[c].parent != i) continue;
    if (!strcmp(m->p[c].type, "message/rfc822")) continue;
    choose(m, c, &t, &h, level + 1);
    if (t >= 0 || h >= 0) { *text = t; *html = h; return; }
  }
}

int dn_mime_parse(const char *raw, size_t n, DnMime *out)
{
  int r;
  memset(out, 0, sizeof *out);
  out->raw = raw;
  out->n = n;
  out->text = out->html = -1;
  r = add_part(out, -1, 0, 0, n, "text/plain");
  if (r) { dn_mime_free(out); return r; }
  if (out->np) choose(out, 0, &out->text, &out->html, 0);
  return DN_OK;
}

int dn_part_bytes(const DnMime *m, int i, DnBuf *out)
{
  if (i < 0 || i >= m->np) return DN_EINVAL;
  return dn_cte_decode(m->p[i].cte, m->raw + m->p[i].boff, m->p[i].blen, out);
}

int dn_part_text(const DnMime *m, int i, DnBuf *out)
{
  DnBuf raw, txt;
  const DnPart *p;
  int id, r;
  size_t k;
  if (i < 0 || i >= m->np) return DN_EINVAL;
  p = &m->p[i];
  dn_buf_init(&raw);
  dn_buf_init(&txt);
  if ((r = dn_part_bytes(m, i, &raw))) { dn_buf_free(&raw); return r; }
  id = p->charset ? dn_charset_id(p->charset) : CS_UNKNOWN;
  if (id == CS_WIN1252 && p->charset && (dn_casestarts(p->charset, "us-ascii") || dn_casestarts(p->charset, "ascii"))
      && dn_utf8_valid(dn_buf_str(&raw), raw.n)) id = CS_UTF8;
  dn_decode_id(id, dn_buf_str(&raw), raw.n, &txt);
  dn_buf_free(&raw);
  /* line ends to LF; NULs out */
  for (k = 0; k < txt.n; k++) {
    char c = txt.p[k];
    if (c == '\r') { if (k + 1 < txt.n && txt.p[k + 1] == '\n') continue; c = '\n'; }
    if (!c) c = ' ';
    if (!p->flowed) dn_buf_addc(out, c);
    else dn_buf_addc(&raw, c);
  }
  if (p->flowed) { dn_flowed_decode(dn_buf_str(&raw), raw.n, p->delsp, out); dn_buf_free(&raw); }
  dn_buf_free(&txt);
  return out->oom ? DN_ENOMEM : DN_OK;
}

static int is_signature(const char *t)
{
  return !strcmp(t, "application/pgp-signature") || !strcmp(t, "application/pkcs7-signature") || !strcmp(t, "application/x-pkcs7-signature");
}

int dn_mime_attachments(const DnMime *m, int *idx, int *inl, int max)
{
  int i, k = 0;
  for (i = 0; i < m->np && k < max; i++) {
    const DnPart *p = &m->p[i];
    int a, keep = 1;
    if (i == m->text || i == m->html) continue;
    if (!strncmp(p->type, "multipart/", 10)) continue;
    if (i == 0 && strcmp(p->type, "message/rfc822") && !p->name && !is_att_disp(p)) {
      if (!strncmp(p->type, "text/", 5)) continue;   /* a message that is just text */
    }
    /* inside a nested message: that message is the attachment */
    for (a = p->parent; a >= 0; a = m->p[a].parent) if (!strcmp(m->p[a].type, "message/rfc822")) { keep = 0; break; }
    if (!keep) continue;
    /* the other alternatives of the body, a signature, empty text */
    if (dn_part_in(m, i, "multipart/alternative") && !strncmp(p->type, "text/", 5) && !p->name) continue;
    if (is_signature(p->type) && dn_part_in(m, i, "multipart/signed")) continue;
    if (!strncmp(p->type, "text/", 5) && !p->name && !is_att_disp(p) && p->blen == 0) continue;
    if (!strcmp(p->type, "application/pgp-encrypted") && dn_part_in(m, i, "multipart/encrypted")) continue;
    idx[k] = i;
    if (inl) inl[k] = p->cid && (dn_part_in(m, i, "multipart/related") || (p->disposition && !strcmp(p->disposition, "inline"))) && !strncmp(p->type, "image/", 6);
    k++;
  }
  return k;
}

int dn_mime_by_cid(const DnMime *m, const char *cid)
{
  int i;
  size_t n;
  if (!cid) return -1;
  if (!dn_ncasecmp(cid, "cid:", 4)) cid += 4;
  n = strlen(cid);
  if (n && cid[0] == '<') { cid++; n--; }
  if (n && cid[n - 1] == '>') n--;
  for (i = 0; i < m->np; i++) if (m->p[i].cid && strlen(m->p[i].cid) == n && !dn_ncasecmp(m->p[i].cid, cid, n)) return i;
  return -1;
}

static const char *ext_for(const char *type)
{
  static const struct { const char *t, *e; } x[] = {
    { "application/pdf", "pdf" }, { "image/png", "png" }, { "image/jpeg", "jpg" }, { "image/jpg", "jpg" },
    { "image/gif", "gif" }, { "image/bmp", "bmp" }, { "image/webp", "webp" }, { "image/tiff", "tif" },
    { "text/plain", "txt" }, { "text/html", "html" }, { "text/calendar", "ics" }, { "text/vcard", "vcf" },
    { "text/x-vcard", "vcf" }, { "application/zip", "zip" }, { "application/x-lha", "lha" }, { "application/x-lzh", "lha" },
    { "application/msword", "doc" }, { "application/vnd.ms-excel", "xls" },
    { "application/vnd.openxmlformats-officedocument.wordprocessingml.document", "docx" },
    { "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "xlsx" },
    { "application/vnd.openxmlformats-officedocument.presentationml.presentation", "pptx" },
    { "message/rfc822", "eml" }, { "audio/mpeg", "mp3" }, { "application/rtf", "rtf" }, { "text/rtf", "rtf" },
    { "application/ics", "ics" }, { "application/pgp-keys", "asc" }
  };
  size_t i;
  for (i = 0; i < sizeof x / sizeof x[0]; i++) if (!strcmp(type, x[i].t)) return x[i].e;
  return "dat";
}

/* a name that is safe as an Amiga (or any) file name: no paths, devices or control characters */
static char *safe_name(const char *s, int strip_path)
{
  DnBuf b;
  const char *base = s, *q;
  size_t i;
  if (strip_path) for (q = s; *q; q++) if (*q == '/' || *q == '\\' || *q == ':') base = q + 1;
  dn_buf_init(&b);
  for (i = 0; base[i] && b.n < 100; i++) {
    u8 c = (u8)base[i];
    if (c < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || c == '#' || c == '`') c = '_';
    dn_buf_addc(&b, c);
  }
  /* cut at a character boundary, keep it from starting with dots */
  b.n = dn_utf8_cut(dn_buf_str(&b), b.n, b.n);
  if (b.p) b.p[b.n] = 0;
  while (b.n && b.p[0] == '.') { memmove(b.p, b.p + 1, b.n); b.n--; }
  if (!b.n) { dn_buf_free(&b); return NULL; }
  return dn_buf_take(&b);
}

char *dn_part_filename_of(const char *name) { return name ? safe_name(name, 1) : NULL; }
char *dn_part_filename(const DnMime *m, int i)
{
  char *s = NULL;
  const DnPart *p;
  if (i < 0 || i >= m->np) return NULL;
  p = &m->p[i];
  if (p->name && (s = safe_name(p->name, 1))) return s;
  if (!strcmp(p->type, "message/rfc822")) {
    DnFields f;
    size_t body;
    if (dn_fields_parse(m->raw + p->boff, p->blen, &f, &body) == DN_OK) {
      char *subj = dn_field_text(&f, "Subject");
      dn_fields_free(&f);
      if (subj && subj[0]) {
        DnBuf b;
        char *safe = safe_name(subj, 0);
        dn_buf_init(&b);
        dn_buf_printf(&b, "%s.eml", safe ? safe : "message");
        dn_free(safe);
        dn_free(subj);
        return dn_buf_take(&b);
      }
      dn_free(subj);
    }
  }
  {
    DnBuf b;
    dn_buf_init(&b);
    dn_buf_printf(&b, "%s.%s", !strcmp(p->type, "message/rfc822") ? "message" : "attachment", ext_for(p->type));
    return dn_buf_take(&b);
  }
}
