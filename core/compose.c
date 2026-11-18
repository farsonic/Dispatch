/* compose.c - see compose.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "compose.h"
#include "transfer.h"
#include "flowed.h"
#include "datetime.h"
#include "mime.h"
#include "html.h"
#include "summary.h"
#include "charset.h"

void dn_compose_init(DnCompose *c)
{
  memset(c, 0, sizeof *c);
  c->flowed = 1;
}

void dn_compose_free(DnCompose *c)
{
  int i;
  dn_free(c->from.name); dn_free(c->from.addr);
  dn_addrlist_free(&c->to); dn_addrlist_free(&c->cc); dn_addrlist_free(&c->bcc); dn_addrlist_free(&c->reply_to);
  dn_free(c->subject); dn_free(c->text); dn_free(c->html);
  for (i = 0; i < c->natt; i++) { dn_free(c->att[i].name); dn_free(c->att[i].type); dn_free(c->att[i].data); dn_free(c->att[i].cid); }
  dn_free(c->att);
  dn_free(c->in_reply_to); dn_free(c->references); dn_free(c->message_id);
  dn_kv_free(&c->extra);
  dn_free(c->calendar); dn_free(c->calendar_method);
  dn_compose_init(c);
}

int dn_compose_set(char **field, const char *value)
{
  char *d = value ? dn_strdup(value) : NULL;
  if (value && !d) return DN_ENOMEM;
  dn_free(*field);
  *field = d;
  return DN_OK;
}

int dn_compose_attach(DnCompose *c, const char *name, const char *type, const void *data, size_t n, const char *cid)
{
  DnAttach *na = (DnAttach *)dn_realloc(c->att, (size_t)(c->natt + 1) * sizeof *na), *a;
  if (!na) return DN_ENOMEM;
  c->att = na;
  a = &c->att[c->natt];
  memset(a, 0, sizeof *a);
  a->name = dn_strdup(name ? name : "attachment");
  a->type = type ? dn_strdup(type) : NULL;
  a->cid = cid ? dn_strdup(cid) : NULL;
  a->data = (char *)dn_alloc(n + 1);
  if (!a->name || (type && !a->type) || (cid && !a->cid) || !a->data) {
    dn_free(a->name); dn_free(a->type); dn_free(a->cid); dn_free(a->data);
    return DN_ENOMEM;
  }
  if (n) memcpy(a->data, data, n);
  a->n = n;
  c->natt++;
  return DN_OK;
}

const char *dn_mime_type_for(const char *name)
{
  static const struct { const char *e, *t; } x[] = {
    { "pdf", "application/pdf" }, { "png", "image/png" }, { "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" },
    { "gif", "image/gif" }, { "bmp", "image/bmp" }, { "webp", "image/webp" }, { "iff", "image/x-iff" }, { "ilbm", "image/x-ilbm" },
    { "txt", "text/plain" }, { "htm", "text/html" }, { "html", "text/html" }, { "ics", "text/calendar" }, { "vcf", "text/vcard" },
    { "zip", "application/zip" }, { "lha", "application/x-lha" }, { "lzh", "application/x-lha" }, { "lzx", "application/x-lzx" },
    { "doc", "application/msword" }, { "docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document" },
    { "xls", "application/vnd.ms-excel" }, { "xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet" },
    { "pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation" }, { "odt", "application/vnd.oasis.opendocument.text" },
    { "eml", "message/rfc822" }, { "mp3", "audio/mpeg" }, { "mod", "audio/x-mod" }, { "rtf", "application/rtf" },
    { "csv", "text/csv" }, { "md", "text/markdown" }, { "8svx", "audio/x-8svx" }, { "adf", "application/x-amiga-disk-format" }
  };
  const char *dot = name ? strrchr(name, '.') : NULL;
  size_t i;
  if (dot && !strchr(dot, '/'))
    for (i = 0; i < sizeof x / sizeof x[0]; i++) if (!dn_casecmp(dot + 1, x[i].e)) return x[i].t;
  return "application/octet-stream";
}

/* ---- header writing */
static int is_ascii_text(const char *s)
{
  for (; *s; s++) if ((u8)*s >= 127 || ((u8)*s < 32 && *s != '\t')) return 0;
  return 1;
}

/* where line col is: counted from the last CRLF in out */
static size_t col_of(const DnBuf *b)
{
  size_t i = b->n;
  while (i > 0 && b->p[i - 1] != '\n') i--;
  return b->n - i;
}

/* text as encoded words, each at most 75 characters, folded between them */
static void encoded_words(DnBuf *out, const char *s, size_t n)
{
  size_t i = 0, high = 0, k;
  int b64;
  for (k = 0; k < n; k++) if ((u8)s[k] >= 128) high++;
  b64 = high * 3 > n;
  while (i < n) {
    size_t take, len;
    DnBuf w;
    if (b64) {
      take = dn_utf8_cut(s + i, n - i, 45);
      if (!take) take = 1;
    } else {
      /* Q: count the encoded length as it grows */
      take = 0;
      len = 0;
      while (i + take < n) {
        size_t cl = 1, j, add = 0;
        u8 c = (u8)s[i + take];
        if (c >= 0xF0) cl = 4; else if (c >= 0xE0) cl = 3; else if (c >= 0xC0) cl = 2;
        if (i + take + cl > n) cl = n - i - take;
        for (j = 0; j < cl; j++) {
          u8 d = (u8)s[i + take + j];
          add += ((d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') || (d >= '0' && d <= '9') || d == ' ' || d == '!' || d == '*' || d == '+' || d == '-' || d == '/') ? 1 : 3;
        }
        if (len + add > 63) break;
        len += add;
        take += cl;
      }
      if (!take) take = 1;
    }
    if (col_of(out) + 75 > 78 && col_of(out) > 1) dn_buf_adds(out, "\r\n ");
    dn_buf_init(&w);
    if (b64) {
      dn_buf_adds(out, "=?UTF-8?B?");
      dn_base64_encode(s + i, take, 0, NULL, &w);
      dn_buf_add(out, w.p ? w.p : "", w.n);
    } else {
      static const char hex[] = "0123456789ABCDEF";
      dn_buf_adds(out, "=?UTF-8?Q?");
      for (k = 0; k < take; k++) {
        u8 d = (u8)s[i + k];
        if ((d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') || (d >= '0' && d <= '9') || d == '!' || d == '*' || d == '+' || d == '-' || d == '/') dn_buf_addc(out, d);
        else if (d == ' ') dn_buf_addc(out, '_');
        else { dn_buf_addc(out, '='); dn_buf_addc(out, hex[d >> 4]); dn_buf_addc(out, hex[d & 15]); }
      }
    }
    dn_buf_free(&w);
    dn_buf_adds(out, "?=");
    i += take;
  }
}

/* plain words, folded at spaces */
static void folded_words(DnBuf *out, const char *s)
{
  int first = 1;
  while (*s) {
    const char *e;
    size_t wl;
    while (*s == ' ') s++;
    if (!*s) break;
    e = s;
    while (*e && *e != ' ') e++;
    wl = (size_t)(e - s);
    if (!first) {
      if (col_of(out) + 1 + wl > 78) dn_buf_adds(out, "\r\n "); else dn_buf_addc(out, ' ');
    }
    dn_buf_add(out, s, wl);
    first = 0;
    s = e;
  }
}

int dn_header_write(DnBuf *out, const char *name, const char *v)
{
  dn_buf_printf(out, "%s: ", name);
  if (!v) v = "";
  if (is_ascii_text(v) && !strstr(v, "=?")) folded_words(out, v);
  else encoded_words(out, v, strlen(v));
  dn_buf_adds(out, "\r\n");
  return out->oom ? DN_ENOMEM : DN_OK;
}

static int atext_phrase(const char *s)
{
  for (; *s; s++) {
    u8 c = (u8)*s;
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || strchr("!#$%&'*+-/=?^_`{|}~", c))) return 0;
  }
  return 1;
}

static void addr_one(DnBuf *t, const DnAddr *a)
{
  if (a->name && a->name[0]) {
    if (!is_ascii_text(a->name)) encoded_words(t, a->name, strlen(a->name));
    else if (atext_phrase(a->name)) dn_buf_adds(t, a->name);
    else {
      const char *p;
      dn_buf_addc(t, '"');
      for (p = a->name; *p; p++) { if (*p == '"' || *p == '\\') dn_buf_addc(t, '\\'); dn_buf_addc(t, *p); }
      dn_buf_addc(t, '"');
    }
    dn_buf_printf(t, " <%s>", a->addr);
  } else dn_buf_adds(t, a->addr);
}

int dn_addrs_write(DnBuf *out, const char *name, const DnAddrList *l)
{
  int i;
  dn_buf_printf(out, "%s: ", name);
  for (i = 0; i < l->n; i++) {
    DnBuf t;
    dn_buf_init(&t);
    addr_one(&t, &l->a[i]);
    if (i) {
      dn_buf_addc(out, ',');
      if (col_of(out) + 1 + t.n > 78) dn_buf_adds(out, "\r\n "); else dn_buf_addc(out, ' ');
    }
    dn_buf_add(out, t.p ? t.p : "", t.n);
    if (t.oom) out->oom = 1;
    dn_buf_free(&t);
  }
  dn_buf_adds(out, "\r\n");
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* ---- bodies */
static int all_ascii(const char *s, size_t n, size_t *longest)
{
  size_t i, run = 0;
  int ok = 1;
  *longest = 0;
  for (i = 0; i < n; i++) {
    if ((u8)s[i] >= 128 || !s[i]) ok = 0;
    if (s[i] == '\n') run = 0; else if (++run > *longest) *longest = run;
  }
  return ok;
}

static void text_part(DnCompose *c, const char *text, DnBuf *out)
{
  DnBuf body;
  size_t n = strlen(text), longest;
  int ascii = all_ascii(text, n, &longest);
  dn_buf_init(&body);
  if (c->flowed) dn_flowed_encode(text, n, 72, "\n", &body);
  else dn_buf_add(&body, text, n);
  all_ascii(dn_buf_str(&body), body.n, &longest);
  dn_buf_printf(out, "Content-Type: text/plain; charset=%s%s\r\n", ascii ? "us-ascii" : "UTF-8", c->flowed ? "; format=flowed" : "");
  if (ascii && longest <= 998) {
    size_t i;
    dn_buf_adds(out, "Content-Transfer-Encoding: 7bit\r\n\r\n");
    for (i = 0; i < body.n; i++) { if (body.p[i] == '\n') dn_buf_addc(out, '\r'); if (body.p[i] != '\r') dn_buf_addc(out, body.p[i]); }
  } else {
    dn_buf_adds(out, "Content-Transfer-Encoding: quoted-printable\r\n\r\n");
    dn_qp_encode(dn_buf_str(&body), body.n, 0, "\r\n", out);
  }
  if (out->n < 2 || out->p[out->n - 1] != '\n') dn_buf_adds(out, "\r\n");
  dn_buf_free(&body);
}

static void html_part(const char *html, DnBuf *out)
{
  dn_buf_adds(out, "Content-Type: text/html; charset=UTF-8\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n");
  dn_qp_encode(html, strlen(html), 0, "\r\n", out);
  dn_buf_adds(out, "\r\n");
}

static void pct(DnBuf *out, const char *s)
{
  static const char hex[] = "0123456789ABCDEF";
  for (; *s; s++) {
    u8 c = (u8)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("!#$&+-.^_`|~", c)) dn_buf_addc(out, c);
    else { dn_buf_addc(out, '%'); dn_buf_addc(out, hex[c >> 4]); dn_buf_addc(out, hex[c & 15]); }
  }
}

static void attach_part(const DnAttach *a, DnBuf *out)
{
  const char *type = a->type ? a->type : dn_mime_type_for(a->name);
  int plain = is_ascii_text(a->name) && !strchr(a->name, '"') && !strchr(a->name, '\\') && strlen(a->name) < 60;
  dn_buf_printf(out, "Content-Type: %s;\r\n name=\"", type);
  if (plain) dn_buf_adds(out, a->name); else encoded_words(out, a->name, strlen(a->name));
  dn_buf_adds(out, "\"\r\n");
  dn_buf_adds(out, a->cid ? "Content-Disposition: inline" : "Content-Disposition: attachment");
  if (plain) dn_buf_printf(out, ";\r\n filename=\"%s\"\r\n", a->name);
  else { dn_buf_adds(out, ";\r\n filename*=UTF-8''"); pct(out, a->name); dn_buf_adds(out, "\r\n"); }
  if (a->cid) dn_buf_printf(out, "Content-ID: <%s>\r\n", a->cid);
  if (!strcmp(type, "message/rfc822")) {
    /* a message is sent as it is (RFC 2046 5.2.1 allows no base64 here) */
    size_t i;
    dn_buf_adds(out, "\r\n");
    for (i = 0; i < a->n; i++) {
      if (a->data[i] == '\n' && (i == 0 || a->data[i - 1] != '\r')) dn_buf_addc(out, '\r');
      dn_buf_addc(out, a->data[i]);
    }
    if (out->n && out->p[out->n - 1] != '\n') dn_buf_adds(out, "\r\n");
    return;
  }
  dn_buf_adds(out, "Content-Transfer-Encoding: base64\r\n\r\n");
  dn_base64_encode(a->data, a->n, 76, "\r\n", out);
}

static void boundary(char *b, int level)
{
  sprintf(b, "=_Dispatch_%d_%08x%08x", level, dn_random(), dn_random());
}

static void related(DnCompose *c, DnBuf *out)
{
  char bd[48];
  int i, any = 0;
  for (i = 0; i < c->natt; i++) if (c->att[i].cid) any = 1;
  if (!any) { html_part(c->html, out); return; }
  boundary(bd, 3);
  dn_buf_printf(out, "Content-Type: multipart/related;\r\n boundary=\"%s\"; type=\"text/html\"\r\n\r\n", bd);
  dn_buf_printf(out, "--%s\r\n", bd);
  html_part(c->html, out);
  for (i = 0; i < c->natt; i++) if (c->att[i].cid) { dn_buf_printf(out, "--%s\r\n", bd); attach_part(&c->att[i], out); }
  dn_buf_printf(out, "--%s--\r\n", bd);
}

/* an iMIP calendar part (RFC 6047): 7bit when it is ASCII, else base64 */
static void calendar_part(DnCompose *c, DnBuf *out)
{
  size_t n = strlen(c->calendar), longest;
  int ascii = all_ascii(c->calendar, n, &longest);
  dn_buf_printf(out, "Content-Type: text/calendar; charset=UTF-8; method=%s\r\n", c->calendar_method ? c->calendar_method : "PUBLISH");
  if (ascii && longest <= 998) {
    dn_buf_adds(out, "Content-Transfer-Encoding: 7bit\r\n\r\n");
    dn_buf_add(out, c->calendar, n);
    if (n && c->calendar[n - 1] != '\n') dn_buf_adds(out, "\r\n");
  } else {
    dn_buf_adds(out, "Content-Transfer-Encoding: base64\r\n\r\n");
    dn_base64_encode(c->calendar, n, 76, "\r\n", out);
  }
}
static void body_part(DnCompose *c, const char *text, DnBuf *out)
{
  char bd[48];
  if (!c->html && !c->calendar) { text_part(c, text, out); return; }
  boundary(bd, 2);
  dn_buf_printf(out, "Content-Type: multipart/alternative;\r\n boundary=\"%s\"\r\n\r\n", bd);
  dn_buf_printf(out, "--%s\r\n", bd);
  text_part(c, text, out);
  if (c->html) {
    dn_buf_printf(out, "--%s\r\n", bd);
    related(c, out);
  }
  if (c->calendar) {
    dn_buf_printf(out, "--%s\r\n", bd);
    calendar_part(c, out);
  }
  dn_buf_printf(out, "--%s--\r\n", bd);
}

int dn_compose_build(DnCompose *c, int keep_bcc, DnBuf *out)
{
  char date[40], bd[48];
  char *text = NULL;
  int i, mixed = 0;
  if (!c->message_id) {
    DnBuf id;
    const char *dom = c->from.addr ? dn_addr_domain(c->from.addr) : "";
    dn_buf_init(&id);
    dn_buf_printf(&id, "%08x.%08x%08x@%s", c->date, dn_random(), dn_random(), dom[0] ? dom : "dispatch.invalid");
    if (!(c->message_id = dn_buf_take(&id))) return DN_ENOMEM;
  }
  if (c->text) text = dn_strdup(c->text);
  else if (c->html) text = dn_html_to_text(c->html, strlen(c->html));
  else text = dn_strdup("");
  if (!text) return DN_ENOMEM;
  dn_date_format(c->date ? c->date : 1, c->tzoff, date);
  dn_buf_printf(out, "Date: %s\r\n", date);
  {
    DnAddrList one;
    one.a = &c->from;
    one.n = c->from.addr ? 1 : 0;
    if (one.n) dn_addrs_write(out, "From", &one);
  }
  if (c->reply_to.n) dn_addrs_write(out, "Reply-To", &c->reply_to);
  if (c->to.n) dn_addrs_write(out, "To", &c->to);
  if (c->cc.n) dn_addrs_write(out, "Cc", &c->cc);
  if (keep_bcc && c->bcc.n) dn_addrs_write(out, "Bcc", &c->bcc);
  if (!c->to.n && !c->cc.n && !keep_bcc) dn_buf_adds(out, "To: undisclosed-recipients:;\r\n");
  dn_header_write(out, "Subject", c->subject ? c->subject : "");
  dn_buf_printf(out, "Message-ID: <%s>\r\n", c->message_id);
  if (c->in_reply_to && c->in_reply_to[0]) dn_buf_printf(out, "In-Reply-To: <%s>\r\n", c->in_reply_to);
  if (c->references && c->references[0]) { dn_buf_adds(out, "References: "); folded_words(out, c->references); dn_buf_adds(out, "\r\n"); }
  if (c->importance == DN_IMP_HIGH) dn_buf_adds(out, "Importance: high\r\nX-Priority: 1\r\n");
  else if (c->importance == DN_IMP_LOW) dn_buf_adds(out, "Importance: low\r\nX-Priority: 5\r\n");
  if (c->read_receipt && c->from.addr) dn_buf_printf(out, "Disposition-Notification-To: <%s>\r\n", c->from.addr);
  if (c->mailer) dn_header_write(out, "User-Agent", c->mailer);
  for (i = 0; i < c->extra.n; i++) dn_header_write(out, c->extra.k[i], c->extra.v[i]);
  dn_buf_adds(out, "MIME-Version: 1.0\r\n");
  for (i = 0; i < c->natt; i++) if (!c->att[i].cid || !c->html) mixed = 1;
  if (!mixed) body_part(c, text, out);
  else {
    boundary(bd, 1);
    dn_buf_printf(out, "Content-Type: multipart/mixed;\r\n boundary=\"%s\"\r\n\r\nThis is a multi-part message in MIME format.\r\n\r\n", bd);
    dn_buf_printf(out, "--%s\r\n", bd);
    body_part(c, text, out);
    for (i = 0; i < c->natt; i++) if (!c->att[i].cid || !c->html) { dn_buf_printf(out, "--%s\r\n", bd); attach_part(&c->att[i], out); }
    dn_buf_printf(out, "--%s--\r\n", bd);
  }
  dn_free(text);
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* ---- replies and forwards */
static int is_me(const DnAddrList *me, const char *addr)
{
  int i;
  if (!me) return 0;
  for (i = 0; i < me->n; i++) if (dn_addr_same(me->a[i].addr, addr)) return 1;
  return 0;
}
static int listed(const DnAddrList *l, const char *addr)
{
  int i;
  for (i = 0; i < l->n; i++) if (dn_addr_same(l->a[i].addr, addr)) return 1;
  return 0;
}
static void add_from_field(const DnFields *f, const char *name, DnAddrList *dst, const DnAddrList *me, const DnAddrList *also)
{
  int k;
  const DnField *x;
  for (k = 0; (x = dn_field_find(f, name, k)); k++) {
    DnAddrList l = { NULL, 0 };
    int i;
    char *u = dn_unfold(x->value, x->vlen);
    if (!u) continue;
    dn_addr_parse(u, strlen(u), &l);
    dn_free(u);
    for (i = 0; i < l.n; i++) {
      if (!l.a[i].addr[0] || is_me(me, l.a[i].addr) || listed(dst, l.a[i].addr) || (also && listed(also, l.a[i].addr))) continue;
      dn_addrlist_add(dst, l.a[i].name, l.a[i].addr);
    }
    dn_addrlist_free(&l);
  }
}

static void quote_lines(DnBuf *out, const char *t)
{
  while (*t) {
    const char *e = strchr(t, '\n');
    size_t len = e ? (size_t)(e - t) : strlen(t);
    dn_buf_adds(out, len && t[0] == '>' ? ">" : len ? "> " : ">");
    dn_buf_add(out, t, len);
    dn_buf_addc(out, '\n');
    t += len + (e ? 1 : 0);
  }
}

static void long_date(DnBuf *out, DnTime t, int tzoff)
{
  static const char *const wd[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
  static const char *const mo[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
  DnTm tm;
  dn_time_split(t, tzoff, &tm);
  dn_buf_printf(out, "%s, %d %s %d %02d:%02d", wd[tm.wday], tm.day, mo[tm.month - 1], tm.year, tm.hour, tm.min);
}

int dn_compose_respond(DnCompose *c, const char *raw, size_t n, int mode, int quote, const DnAddrList *me, int tzoff)
{
  DnMime m;
  DnBuf t, orig;
  char *subj, *from, *to, *cc, *v;
  DnTime date = 0;
  int r, fwd = mode == DN_FORWARD || mode == DN_FORWARD_ATTACH;
  DnSummary sm;
  if ((r = dn_mime_parse(raw, n, &m))) return r;
  if ((r = dn_summarize(raw, n, &sm))) { dn_mime_free(&m); return r; }
  subj = dn_field_text(&m.top, "Subject");
  from = dn_field_text(&m.top, "From");
  to = dn_field_text(&m.top, "To");
  cc = dn_field_text(&m.top, "Cc");
  if ((v = dn_field_raw(&m.top, "Date"))) { dn_date_parse(v, &date, NULL); dn_free(v); }
  /* the subject: one prefix, Outlook's */
  dn_buf_init(&t);
  dn_buf_adds(&t, fwd ? "FW: " : "RE: ");
  dn_buf_adds(&t, dn_subject_base(subj ? subj : ""));
  dn_free(c->subject);
  c->subject = dn_buf_take(&t);
  if (!fwd) {
    /* who it goes to */
    if (dn_field_find(&m.top, "Reply-To", 0)) add_from_field(&m.top, "Reply-To", &c->to, NULL, NULL);
    else add_from_field(&m.top, "From", &c->to, NULL, NULL);
    if (c->to.n == 1 && is_me(me, c->to.a[0].addr)) {   /* answering one's own message: to its recipients */
      dn_addrlist_free(&c->to);
      add_from_field(&m.top, "To", &c->to, me, NULL);
    }
    if (mode == DN_REPLY_ALL) {
      add_from_field(&m.top, "To", &c->to, me, NULL);
      add_from_field(&m.top, "Cc", &c->cc, me, &c->to);
    }
    /* the thread */
    if (sm.msgid[0]) {
      DnIds refs = { NULL, 0 };
      int i, first;
      dn_buf_init(&t);
      if ((v = dn_field_raw(&m.top, "References"))) { dn_ids_parse(v, strlen(v), &refs); dn_free(v); }
      if (!refs.n && (v = dn_field_raw(&m.top, "In-Reply-To"))) { dn_ids_parse(v, strlen(v), &refs); dn_free(v); }
      /* the first and the last 18: References doesn't grow without end */
      first = refs.n > 19 ? refs.n - 18 : 1;
      for (i = 0; i < refs.n; i++) if (i == 0 || i >= first) dn_buf_printf(&t, "%s<%s>", t.n ? " " : "", refs.id[i]);
      dn_buf_printf(&t, "%s<%s>", t.n ? " " : "", sm.msgid);
      dn_ids_free(&refs);
      dn_free(c->references);
      c->references = dn_buf_take(&t);
      dn_compose_set(&c->in_reply_to, sm.msgid);
    }
  }
  /* the original's text */
  dn_buf_init(&orig);
  if (mode != DN_FORWARD_ATTACH) {
    if (m.text >= 0) dn_part_text(&m, m.text, &orig);
    else if (m.html >= 0) {
      DnBuf h;
      char *x;
      dn_buf_init(&h);
      dn_part_text(&m, m.html, &h);
      x = dn_html_to_text(dn_buf_str(&h), h.n);
      if (x) dn_buf_adds(&orig, x);
      dn_free(x);
      dn_buf_free(&h);
    }
  }
  dn_buf_init(&t);
  dn_buf_adds(&t, c->text ? c->text : "");
  dn_buf_adds(&t, "\n\n");
  if (mode == DN_FORWARD_ATTACH) {
    /* the message itself, as an attachment */
    char *name;
    DnBuf nb;
    dn_buf_init(&nb);
    dn_buf_printf(&nb, "%s.eml", subj && subj[0] ? subj : "message");
    name = dn_buf_take(&nb);
    if (name) { char *q; for (q = name; *q; q++) if (*q == '/' || *q == ':' || *q == '\\') *q = '_'; }
    r = dn_compose_attach(c, name ? name : "message.eml", "message/rfc822", raw, n, NULL);
    dn_free(name);
  } else if (quote == DN_QUOTE_PREFIX && !fwd) {
    dn_buf_adds(&t, "On ");
    long_date(&t, date, tzoff);
    dn_buf_printf(&t, ", %s wrote:\n", sm.from_name[0] ? sm.from_name : sm.from_addr);
    quote_lines(&t, dn_buf_str(&orig));
  } else {
    dn_buf_adds(&t, "________________________________\n");
    dn_buf_printf(&t, "From: %s\n", from ? from : "");
    dn_buf_adds(&t, "Sent: ");
    long_date(&t, date, tzoff);
    dn_buf_printf(&t, "\nTo: %s\n", to ? to : "");
    if (cc && cc[0]) dn_buf_printf(&t, "Cc: %s\n", cc);
    dn_buf_printf(&t, "Subject: %s\n\n", subj ? subj : "");
    dn_buf_add(&t, orig.p ? orig.p : "", orig.n);
  }
  if (fwd && mode == DN_FORWARD && r == DN_OK) {
    /* a forward takes the attachments along */
    int idx[64], inl[64], na, i;
    na = dn_mime_attachments(&m, idx, inl, 64);
    for (i = 0; i < na && r == DN_OK; i++) {
      DnBuf data;
      char *name = dn_part_filename(&m, idx[i]);
      dn_buf_init(&data);
      if (inl[i]) { dn_free(name); continue; }
      if (!strcmp(m.p[idx[i]].type, "message/rfc822")) dn_buf_add(&data, raw + m.p[idx[i]].boff, m.p[idx[i]].blen);
      else dn_part_bytes(&m, idx[i], &data);
      r = data.oom || !name ? DN_ENOMEM : dn_compose_attach(c, name, m.p[idx[i]].type, dn_buf_str(&data), data.n, NULL);
      dn_free(name);
      dn_buf_free(&data);
    }
  }
  dn_free(c->text);
  c->text = dn_buf_take(&t);
  if (!c->text || !c->subject) r = DN_ENOMEM;
  dn_buf_free(&orig);
  dn_free(subj); dn_free(from); dn_free(to); dn_free(cc);
  dn_summary_free(&sm);
  dn_mime_free(&m);
  return r;
}

/* ---- (round 4) mailto: */
static char *pct_decode(const char *s, size_t n, int plus)
{
  DnBuf b;
  size_t i;
  dn_buf_init(&b);
  for (i = 0; i < n; i++) {
    int c = (unsigned char)s[i];
    if (c == '%' && i + 2 < n) {
      int h1 = s[i + 1], h2 = s[i + 2], v1, v2;
      v1 = h1 >= '0' && h1 <= '9' ? h1 - '0' : (h1 | 32) >= 'a' && (h1 | 32) <= 'f' ? (h1 | 32) - 'a' + 10 : -1;
      v2 = h2 >= '0' && h2 <= '9' ? h2 - '0' : (h2 | 32) >= 'a' && (h2 | 32) <= 'f' ? (h2 | 32) - 'a' + 10 : -1;
      if (v1 >= 0 && v2 >= 0) { c = v1 * 16 + v2; i += 2; }
    } else if (c == '+' && plus) c = ' ';
    if (c == 0) continue;
    dn_buf_addc(&b, c);
  }
  if (b.oom) { dn_buf_free(&b); return NULL; }
  if (!dn_utf8_valid(b.p ? b.p : "", b.n)) {
    DnBuf u;
    dn_buf_init(&u);
    dn_latin1_to_utf8(b.p ? b.p : "", b.n, &u);
    dn_buf_free(&b);
    return dn_buf_take(&u);
  }
  return dn_buf_take(&b);
}
int dn_mailto_parse(const char *url, DnCompose *c)
{
  const char *p, *q, *e;
  char *v;
  if (!url || dn_ncasecmp(url, "mailto:", 7)) return DN_EINVAL;
  if (strlen(url) > 32768) return DN_ELIMIT;
  p = url + 7;
  q = strchr(p, '?');
  e = q ? q : p + strlen(p);
  if (e > p) {
    if (!(v = pct_decode(p, (size_t)(e - p), 0))) return DN_ENOMEM;
    dn_addr_parse(v, strlen(v), &c->to);
    dn_free(v);
  }
  for (p = q ? q + 1 : e; *p;) {
    const char *amp = strchr(p, '&'), *eq;
    size_t n = amp ? (size_t)(amp - p) : strlen(p);
    eq = memchr(p, '=', n);
    if (eq) {
      size_t kn = (size_t)(eq - p);
      if (!(v = pct_decode(eq + 1, n - kn - 1, 0))) return DN_ENOMEM;
      if (kn == 2 && !dn_ncasecmp(p, "to", 2)) dn_addr_parse(v, strlen(v), &c->to);
      else if (kn == 2 && !dn_ncasecmp(p, "cc", 2)) dn_addr_parse(v, strlen(v), &c->cc);
      else if (kn == 3 && !dn_ncasecmp(p, "bcc", 3)) dn_addr_parse(v, strlen(v), &c->bcc);
      else if (kn == 7 && !dn_ncasecmp(p, "subject", 7)) dn_compose_set(&c->subject, v);
      else if (kn == 4 && !dn_ncasecmp(p, "body", 4)) {
        /* CRLF or LF as the text's newlines */
        char *w = v, *r;
        for (r = v; *r; r++) if (*r != '\r') *w++ = *r;
        *w = 0;
        dn_compose_set(&c->text, v);
      }
      dn_free(v);
    }
    p += n + (amp ? 1 : 0);
  }
  return DN_OK;
}
