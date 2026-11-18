/* mbox.c - see mbox.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include "mbox.h"
#include "datetime.h"

int dn_mbox_sniff(const char *data, size_t n) { return n >= 5 && !memcmp(data, "From ", 5); }

/* "From addr Tue Nov 17 10:00:00 2026" (or anything after the address) */
static DnTime from_line_time(const char *l, size_t n)
{
  char t[120];
  size_t i = 5;
  DnTime when = 0;
  while (i < n && l[i] != ' ') i++;       /* the address */
  while (i < n && l[i] == ' ') i++;
  if (n - i >= sizeof t) return 0;
  memcpy(t, l + i, n - i);
  t[n - i] = 0;
  if (dn_date_parse(t, &when, NULL)) when = 0;
  return when;
}

/* a line (without its end) of the mailbox: the start of a message, or part of one */
typedef struct { DnBuf msg; DnTime when; int have; DnMboxEach each; void *ctx; int r; } Rd;

static int is_from(const char *l, size_t n) { return n >= 5 && !memcmp(l, "From ", 5); }

static void finish(Rd *rd)
{
  if (rd->have && rd->r == DN_OK) {
    /* the blank line before the next From line belongs to the mailbox, not the message */
    size_t n = rd->msg.n;
    if (n && rd->msg.p[n - 1] == '\n') n--;
    if (n && rd->msg.p[n - 1] == '\r') n--;
    if (rd->msg.oom) rd->r = DN_ENOMEM;
    else rd->r = rd->each(rd->ctx, dn_buf_str(&rd->msg), n, rd->when);
  }
  dn_buf_clear(&rd->msg);
  rd->have = 0;
}

static void line(Rd *rd, const char *l, size_t n, int has_nl)
{
  size_t k = 0;
  if (is_from(l, n)) {
    finish(rd);
    rd->have = 1;
    rd->when = from_line_time(l, n && l[n - 1] == '\r' ? n - 1 : n);
    return;
  }
  if (!rd->have) {
    /* no From line first: the file is a single message */
    rd->have = 1;
    rd->when = 0;
  }
  while (k < n && l[k] == '>') k++;
  if (k && is_from(l + k, n - k)) { l++; n--; }   /* mboxrd and mboxo unquoting */
  dn_buf_add(&rd->msg, l, n);
  if (has_nl) dn_buf_addc(&rd->msg, '\n');
}

int dn_mbox_read_mem(const char *data, size_t n, DnMboxEach each, void *ctx)
{
  Rd rd;
  size_t i = 0;
  dn_buf_init(&rd.msg);
  rd.have = 0; rd.when = 0; rd.each = each; rd.ctx = ctx; rd.r = DN_OK;
  while (i < n && rd.r == DN_OK) {
    const char *e = (const char *)memchr(data + i, '\n', n - i);
    size_t len = e ? (size_t)(e - (data + i)) : n - i;
    line(&rd, data + i, len, e != NULL);
    i += len + (e ? 1 : 0);
  }
  finish(&rd);
  dn_buf_free(&rd.msg);
  return rd.r;
}

int dn_mbox_read_file(const char *path, DnMboxEach each, void *ctx)
{
  FILE *fp = fopen(path, "rb");
  Rd rd;
  DnBuf ln;
  char buf[4096];
  if (!fp) return DN_ENOTFOUND;
  dn_buf_init(&rd.msg);
  dn_buf_init(&ln);
  rd.have = 0; rd.when = 0; rd.each = each; rd.ctx = ctx; rd.r = DN_OK;
  for (;;) {
    size_t got = fread(buf, 1, sizeof buf, fp), i = 0;
    if (!got) break;
    while (i < got && rd.r == DN_OK) {
      const char *e = (const char *)memchr(buf + i, '\n', got - i);
      size_t len = e ? (size_t)(e - (buf + i)) : got - i;
      dn_buf_add(&ln, buf + i, len);
      if (e) { line(&rd, dn_buf_str(&ln), ln.n, 1); dn_buf_clear(&ln); }
      i += len + (e ? 1 : 0);
    }
    if (ln.oom) rd.r = DN_ENOMEM;
    if (rd.r) break;
  }
  if (ferror(fp) && rd.r == DN_OK) rd.r = DN_EIO;
  fclose(fp);
  if (rd.r == DN_OK && ln.n) line(&rd, dn_buf_str(&ln), ln.n, 0);
  finish(&rd);
  dn_buf_free(&ln);
  dn_buf_free(&rd.msg);
  return rd.r;
}

int dn_mbox_write(DnBuf *out, const char *raw, size_t n, const char *from_addr, DnTime when)
{
  static const char *const wd[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
  static const char *const mo[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  DnTm tm;
  size_t i = 0;
  const char *a = from_addr && *from_addr && !strchr(from_addr, ' ') ? from_addr : "MAILER-DAEMON";
  dn_time_split(when ? when : 1, 0, &tm);
  dn_buf_printf(out, "From %s %s %s %2d %02d:%02d:%02d %d\n", a, wd[tm.wday], mo[tm.month - 1], tm.day, tm.hour, tm.min, tm.sec, tm.year);
  while (i < n) {
    const char *e = (const char *)memchr(raw + i, '\n', n - i);
    size_t len = e ? (size_t)(e - (raw + i)) : n - i, k = 0;
    while (k < len && raw[i + k] == '>') k++;
    if (is_from(raw + i + k, len - k)) dn_buf_addc(out, '>');
    dn_buf_add(out, raw + i, len);
    dn_buf_addc(out, '\n');
    i += len + (e ? 1 : 0);
  }
  dn_buf_addc(out, '\n');
  return out->oom ? DN_ENOMEM : DN_OK;
}

typedef struct { DnStore *s; DnFolder *f; int count; } Imp;
static int import_one(void *ctx, const char *raw, size_t n, DnTime when)
{
  Imp *im = (Imp *)ctx;
  int r;
  if (!n) return DN_OK;
  if ((r = dn_msg_add(im->s, im->f, raw, n, MF_READ, when, NULL))) return r;
  im->count++;
  return DN_OK;
}

int dn_mbox_import(DnStore *s, DnFolder *f, const char *path, int *count)
{
  Imp im;
  int r;
  im.s = s; im.f = f; im.count = 0;
  r = dn_mbox_read_file(path, import_one, &im);
  if (count) *count = im.count;
  return r;
}

int dn_mbox_export(DnStore *s, DnFolder *f, const char *path, int *count)
{
  FILE *fp;
  DnBuf raw, out;
  int i, r = DN_OK, k = 0;
  if ((r = dn_folder_load(s, f))) return r;
  if (!(fp = fopen(path, "wb"))) return DN_EIO;
  dn_buf_init(&raw);
  dn_buf_init(&out);
  for (i = 0; i < f->nmsg && r == DN_OK; i++) {
    DnMsg *m = &f->msg[i];
    dn_buf_clear(&raw);
    dn_buf_clear(&out);
    if ((r = dn_msg_read(s, f, m->id, &raw))) break;
    if ((r = dn_mbox_write(&out, raw.p, raw.n, m->from_addr, m->received ? m->received : m->date))) break;
    if (fwrite(out.p, 1, out.n, fp) != out.n) r = DN_EIO;
    else k++;
  }
  if (fclose(fp) && r == DN_OK) r = DN_EIO;
  dn_buf_free(&raw);
  dn_buf_free(&out);
  if (count) *count = k;
  return r;
}

int dn_eml_import(DnStore *s, DnFolder *f, const char *path, u32 *id)
{
  FILE *fp = fopen(path, "rb");
  DnBuf b;
  char buf[4096];
  size_t got;
  int r;
  if (!fp) return DN_ENOTFOUND;
  dn_buf_init(&b);
  while ((got = fread(buf, 1, sizeof buf, fp)) > 0) dn_buf_add(&b, buf, got);
  fclose(fp);
  if (b.oom) { dn_buf_free(&b); return DN_ENOMEM; }
  {
    /* an .eml saved from an mbox still has its From line: it goes */
    size_t skip = 0;
    if (dn_mbox_sniff(dn_buf_str(&b), b.n)) { const char *e = memchr(b.p, '\n', b.n); skip = e ? (size_t)(e - b.p) + 1 : b.n; }
    r = dn_msg_add(s, f, dn_buf_str(&b) + skip, b.n - skip, MF_READ, 0, id);
  }
  dn_buf_free(&b);
  return r;
}

int dn_eml_export(DnStore *s, DnFolder *f, u32 id, const char *path)
{
  DnBuf raw;
  FILE *fp;
  int r;
  dn_buf_init(&raw);
  if ((r = dn_msg_read(s, f, id, &raw))) { dn_buf_free(&raw); return r; }
  if (!(fp = fopen(path, "wb"))) { dn_buf_free(&raw); return DN_EIO; }
  if (raw.n && fwrite(raw.p, 1, raw.n, fp) != raw.n) r = DN_EIO;
  if (fclose(fp) && !r) r = DN_EIO;
  dn_buf_free(&raw);
  return r;
}
