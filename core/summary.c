/* summary.c - see summary.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "summary.h"
#include "header.h"
#include "mime.h"
#include "html.h"
#include "datetime.h"

void dn_summary_free(DnSummary *s)
{
  dn_free(s->from_name); dn_free(s->from_addr); dn_free(s->rcpt); dn_free(s->subject); dn_free(s->preview); dn_free(s->msgid);
  memset(s, 0, sizeof *s);
}

DnHash dn_id_hash(const char *id)
{
  size_t n = strlen(id);
  if (n && id[0] == '<') { id++; n--; }
  if (n && id[n - 1] == '>') n--;
  return dn_hash(id, n);
}

const char *dn_subject_base(const char *s)
{
  static const char *const pre[] = { "re", "fw", "fwd", "aw", "wg", "sv", "vs", "tr", "rif", "r", "antw", "odp", "res", "enc", "ynt", "rv", "doorst", 0 };
  for (;;) {
    const char *p = s;
    int k, hit = 0;
    while (*p == ' ' || *p == '\t') p++;
    for (k = 0; pre[k]; k++) {
      size_t l = strlen(pre[k]);
      const char *q = p + l;
      if (dn_ncasecmp(p, pre[k], l)) continue;
      if (*q == '[' || *q == '(') {    /* "Re[2]:" */
        char close = *q == '[' ? ']' : ')';
        q++;
        while (*q >= '0' && *q <= '9') q++;
        if (*q != close) continue;
        q++;
      }
      while (*q == ' ') q++;
      if (*q == ':' || (*q == '\357' && q[1] == '\274' && q[2] == '\232')) {   /* ':' or the full-width one */
        s = q + (*q == ':' ? 1 : 3);
        hit = 1;
        break;
      }
    }
    if (!hit) { while (*s == ' ' || *s == '\t') s++; return s; }
  }
}

/* text squeezed onto one line and cut to max bytes */
static char *one_line(const char *s, size_t n, size_t max)
{
  DnBuf b;
  size_t i;
  int sp = 0;
  dn_buf_init(&b);
  for (i = 0; i < n && b.n < max + 8; i++) {
    u8 c = (u8)s[i];
    if (c <= ' ') { sp = 1; continue; }
    if (sp && b.n) dn_buf_addc(&b, ' ');
    sp = 0;
    dn_buf_addc(&b, c);
  }
  if (b.p && b.n > max) { b.n = dn_utf8_cut(b.p, b.n, max); b.p[b.n] = 0; }
  return dn_buf_take(&b);
}

static int importance(const DnFields *f)
{
  char *v;
  int imp = DN_IMP_NORMAL;
  if ((v = dn_field_raw(f, "Importance"))) {
    if (dn_casestarts(v, "high")) imp = DN_IMP_HIGH; else if (dn_casestarts(v, "low")) imp = DN_IMP_LOW;
    dn_free(v);
    return imp;
  }
  if ((v = dn_field_raw(f, "X-Priority"))) {
    if (v[0] == '1' || v[0] == '2') imp = DN_IMP_HIGH; else if (v[0] == '4' || v[0] == '5') imp = DN_IMP_LOW;
    dn_free(v);
    return imp;
  }
  if ((v = dn_field_raw(f, "Priority"))) {
    if (dn_casestarts(v, "urgent")) imp = DN_IMP_HIGH; else if (dn_casestarts(v, "non-urgent")) imp = DN_IMP_LOW;
    dn_free(v);
    return imp;
  }
  if ((v = dn_field_raw(f, "X-MSMail-Priority"))) {
    if (dn_casestarts(v, "high")) imp = DN_IMP_HIGH; else if (dn_casestarts(v, "low")) imp = DN_IMP_LOW;
    dn_free(v);
  }
  return imp;
}

static void add_list(DnBuf *b, const DnFields *f, const char *name)
{
  int k;
  const DnField *x;
  for (k = 0; (x = dn_field_find(f, name, k)) && b->n < 255; k++) {
    DnAddrList l = { NULL, 0 };
    int i;
    char *u = dn_unfold(x->value, x->vlen);
    if (!u) { b->oom = 1; return; }
    dn_addr_parse(u, strlen(u), &l);
    dn_free(u);
    for (i = 0; i < l.n && b->n < 255; i++) {
      if (b->n) dn_buf_adds(b, ", ");
      dn_addr_display(&l.a[i], b);
    }
    dn_addrlist_free(&l);
  }
}

int dn_summarize(const char *raw, size_t n, DnSummary *s)
{
  DnMime m;
  DnBuf b;
  char *v;
  int r, idx[64], inl[64], na, i;
  memset(s, 0, sizeof *s);
  if ((r = dn_mime_parse(raw, n, &m))) return r;
  /* from (else Sender) */
  {
    const DnField *x = dn_field_find(&m.top, "From", 0);
    if (!x) x = dn_field_find(&m.top, "Sender", 0);
    if (x) {
      DnAddrList l = { NULL, 0 };
      char *u = dn_unfold(x->value, x->vlen);
      if (u) dn_addr_parse(u, strlen(u), &l);
      dn_free(u);
      if (l.n) { s->from_name = dn_strdup(l.a[0].name); s->from_addr = dn_strdup(l.a[0].addr); }
      dn_addrlist_free(&l);
    }
  }
  if (!s->from_name) s->from_name = dn_strdup("");
  if (!s->from_addr) s->from_addr = dn_strdup("");
  dn_buf_init(&b);
  add_list(&b, &m.top, "To");
  add_list(&b, &m.top, "Cc");
  if (b.p && b.n > 255) { b.n = dn_utf8_cut(b.p, b.n, 255); b.p[b.n] = 0; }
  s->rcpt = dn_buf_take(&b);
  v = dn_field_text(&m.top, "Subject");
  s->subject = one_line(v ? v : "", v ? strlen(v) : 0, 400);
  dn_free(v);
  if ((v = dn_field_raw(&m.top, "Date"))) {
    if (dn_date_parse(v, &s->date, &s->tzoff)) s->date = 0;
    dn_free(v);
  }
  /* ids for conversations */
  if ((v = dn_field_raw(&m.top, "Message-ID"))) {
    DnIds ids = { NULL, 0 };
    dn_ids_parse(v, strlen(v), &ids);
    s->msgid = dn_strdup(ids.n ? ids.id[0] : "");
    dn_ids_free(&ids);
    dn_free(v);
  } else s->msgid = dn_strdup("");
  if (s->msgid && s->msgid[0]) s->id = dn_id_hash(s->msgid);
  {
    DnIds refs = { NULL, 0 }, irt = { NULL, 0 };
    if ((v = dn_field_raw(&m.top, "References"))) { dn_ids_parse(v, strlen(v), &refs); dn_free(v); }
    if ((v = dn_field_raw(&m.top, "In-Reply-To"))) { dn_ids_parse(v, strlen(v), &irt); dn_free(v); }
    if (irt.n) s->parent = dn_id_hash(irt.id[0]);
    else if (refs.n) s->parent = dn_id_hash(refs.id[refs.n - 1]);
    if (refs.n) s->root = dn_id_hash(refs.id[0]);
    else s->root = s->parent;
    dn_ids_free(&refs);
    dn_ids_free(&irt);
  }
  /* marks from the structure */
  s->flags = (u32)importance(&m.top) << MF_IMP_SHIFT;
  if (dn_field_find(&m.top, "Disposition-Notification-To", 0)) s->flags |= MF_RECEIPT;
  if (m.html >= 0) s->flags |= MF_HTML;
  for (i = 0; i < m.np; i++) {
    const char *t = m.p[i].type;
    if (!strcmp(t, "multipart/signed")) s->flags |= MF_SIGNED;
    else if (!strcmp(t, "multipart/encrypted")) s->flags |= MF_ENCRYPTED;
    else if (!strcmp(t, "application/pkcs7-mime") || !strcmp(t, "application/x-pkcs7-mime")) {
      char *ct = NULL;
      DnFields f;
      size_t body;
      if (dn_fields_parse(raw + m.p[i].hoff, m.p[i].hlen, &f, &body) == DN_OK) { ct = dn_field_raw(&f, "Content-Type"); dn_fields_free(&f); }
      s->flags |= ct && dn_casestr(ct, "signed-data") ? MF_SIGNED : MF_ENCRYPTED;
      dn_free(ct);
    }
  }
  na = dn_mime_attachments(&m, idx, inl, 64);
  for (i = 0; i < na; i++) if (!inl[i]) { s->flags |= MF_ATTACH; break; }
  if (s->flags & MF_ENCRYPTED) s->flags &= ~(u32)MF_ATTACH;
  /* the preview */
  dn_buf_init(&b);
  if (m.text >= 0) dn_part_text(&m, m.text, &b);
  else if (m.html >= 0) {
    DnBuf h;
    dn_buf_init(&h);
    if (dn_part_text(&m, m.html, &h) == DN_OK) {
      char *t = dn_html_to_text(dn_buf_str(&h), h.n > 65536 ? 65536 : h.n);
      if (t) dn_buf_adds(&b, t);
      dn_free(t);
    }
    dn_buf_free(&h);
  }
  s->preview = one_line(dn_buf_str(&b), b.n, DN_PREVIEW_MAX);
  dn_buf_free(&b);
  dn_mime_free(&m);
  if (!s->from_name || !s->from_addr || !s->rcpt || !s->subject || !s->msgid || !s->preview) { dn_summary_free(s); return DN_ENOMEM; }
  return DN_OK;
}
