/* words.c - the word index (words.h)
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "words.h"
#include "mime.h"
#include "html.h"
#include "calendar.h"

typedef struct { u32 key, id; } Pair;

int dn_msg_text(DnStore *s, DnFolder *f, u32 id, DnBuf *text, DnBuf *attnames)
{
  DnBuf raw;
  DnMime mm;
  int r;
  dn_buf_init(&raw);
  if ((r = dn_msg_read(s, f, id, &raw))) { dn_buf_free(&raw); return r; }
  if ((r = dn_mime_parse(raw.p ? raw.p : "", raw.n, &mm))) { dn_buf_free(&raw); return r; }
  if (mm.text >= 0) dn_part_text(&mm, mm.text, text);
  else if (mm.html >= 0) {
    DnBuf h;
    char *t;
    dn_buf_init(&h);
    dn_part_text(&mm, mm.html, &h);
    if ((t = dn_html_to_text(h.p ? h.p : "", h.n))) { dn_buf_adds(text, t); dn_free(t); }
    dn_buf_free(&h);
  }
  if (attnames) {
    int idx[32], n, i;
    n = dn_mime_attachments(&mm, idx, NULL, 32);
    for (i = 0; i < n; i++) { char *fn = dn_part_filename(&mm, idx[i]); if (fn) { dn_buf_adds(attnames, fn); dn_buf_addc(attnames, '\n'); dn_free(fn); } }
  }
  dn_mime_free(&mm);
  dn_buf_free(&raw);
  return text->oom || (attnames && attnames->oom) ? DN_ENOMEM : DN_OK;
}

static void base_of(const DnFolder *f, char *b) { sprintf(b, "w%lu", (unsigned long)f->id); }
static int pair_cmp(const void *a, const void *b)
{
  const Pair *x = (const Pair *)a, *y = (const Pair *)b;
  if (x->key != y->key) return x->key < y->key ? -1 : 1;
  return x->id < y->id ? -1 : x->id > y->id;
}
static int load(DnStore *s, DnFolder *f, Pair **v, long *n, u32 *upto)
{
  char base[24], *d = NULL;
  size_t len, i;
  long cnt;
  *v = NULL; *n = 0; *upto = 0;
  base_of(f, base);
  if (dn_pim_file_read(s, base, "wix", &d, &len)) return DN_ENOTFOUND;
  if (len < 12 || memcmp(d, "DnW1", 4)) { dn_free(d); return DN_EFORMAT; }
  *upto = dn_get32((const u8 *)d + 4);
  cnt = (long)dn_get32((const u8 *)d + 8);
  if (cnt < 0 || cnt > DN_WIX_MAX_PAIRS || (size_t)cnt * 8 != len - 12) { dn_free(d); return DN_EFORMAT; }
  if (cnt && !(*v = (Pair *)dn_alloc((size_t)cnt * sizeof **v))) { dn_free(d); return DN_ENOMEM; }
  for (i = 0; i < (size_t)cnt; i++) { (*v)[i].key = dn_get32((const u8 *)d + 12 + i * 8); (*v)[i].id = dn_get32((const u8 *)d + 16 + i * 8); }
  *n = cnt;
  dn_free(d);
  return DN_OK;
}
static int save(DnStore *s, DnFolder *f, const Pair *v, long n, u32 upto)
{
  char base[24];
  u8 *d;
  long i;
  int r;
  if (!(d = (u8 *)dn_alloc((size_t)n * 8 + 12))) return DN_ENOMEM;
  memcpy(d, "DnW1", 4);
  dn_put32(d + 4, upto);
  dn_put32(d + 8, (u32)n);
  for (i = 0; i < n; i++) { dn_put32(d + 12 + i * 8, v[i].key); dn_put32(d + 16 + i * 8, v[i].id); }
  base_of(f, base);
  r = dn_pim_file_write(s, base, "wix", (const char *)d, (size_t)n * 8 + 12);
  dn_free(d);
  return r;
}
void dn_wix_remove(DnStore *s, DnFolder *f) { char base[24]; base_of(f, base); dn_pim_file_remove(s, base, "wix"); }

/* the keys of one message's words added to v (each once) */
static int add_words(Pair **v, long *n, long *cap, const char *text, size_t tn, u32 id)
{
  DnBuf w;
  const char *p, *e;
  long start = *n, k;
  dn_buf_init(&w);
  dn_query_words(text, tn, &w);
  if (w.oom) { dn_buf_free(&w); return DN_ENOMEM; }
  for (p = dn_buf_str(&w); *p; p = *e ? e + 1 : e) {
    size_t len, j;
    e = strchr(p, ' ');
    if (!e) e = p + strlen(p);
    len = (size_t)(e - p);
    if (len < 3) continue;
    for (j = 3; j <= 4 && j <= len; j++) {
      u32 key = dn_word_key(p, j);
      if (*n >= DN_WIX_MAX_PAIRS) { dn_buf_free(&w); return DN_ELIMIT; }
      if (*n == *cap) {
        long nc = *cap ? *cap * 2 : 1024;
        Pair *nv = (Pair *)dn_realloc(*v, (size_t)nc * sizeof *nv);
        if (!nv) { dn_buf_free(&w); return DN_ENOMEM; }
        *v = nv; *cap = nc;
      }
      (*v)[*n].key = key; (*v)[*n].id = id; (*n)++;
    }
  }
  dn_buf_free(&w);
  /* each key once for this message: its pairs sorted and the repeats dropped */
  if (*n - start > 1) {
    long o = start + 1;
    qsort(*v + start, (size_t)(*n - start), sizeof **v, pair_cmp);
    for (k = start + 1; k < *n; k++) if ((*v)[k].key != (*v)[o - 1].key) (*v)[o++] = (*v)[k];
    *n = o;
  }
  return DN_OK;
}

int dn_wix_update(DnStore *s, DnFolder *f, int *added)
{
  Pair *v = NULL;
  long n = 0, cap;
  u32 upto = 0, hi = 0;
  int i, r, k = 0;
  if (added) *added = 0;
  if ((r = dn_folder_load(s, f))) return r;
  r = load(s, f, &v, &n, &upto);
  if (r == DN_EFORMAT || r == DN_ENOTFOUND) { dn_free(v); v = NULL; n = 0; upto = 0; }
  else if (r) return r;
  cap = n;
  for (i = 0; i < f->nmsg; i++) {
    DnMsg *m = &f->msg[i];
    DnBuf t, a;
    if (m->flags & MF_GONE || m->id <= upto) continue;
    dn_buf_init(&t); dn_buf_init(&a);
    dn_buf_adds(&t, m->from_name); dn_buf_addc(&t, ' '); dn_buf_adds(&t, m->from_addr); dn_buf_addc(&t, ' ');
    dn_buf_adds(&t, m->rcpt); dn_buf_addc(&t, ' '); dn_buf_adds(&t, m->subject); dn_buf_addc(&t, '\n');
    dn_msg_text(s, f, m->id, &t, &a);          /* a message that can't be read is indexed by its summary */
    dn_buf_add(&t, a.p ? a.p : "", a.n);
    r = t.oom ? DN_ENOMEM : add_words(&v, &n, &cap, t.p ? t.p : "", t.n, m->id);
    dn_buf_free(&t); dn_buf_free(&a);
    if (r) { dn_free(v); return r; }
    if (m->id > hi) hi = m->id;
    k++;
  }
  if (hi < upto) hi = upto;
  if (f->nextid && f->nextid - 1 > hi) hi = f->nextid - 1;
  if (!k && hi == upto) { dn_free(v); return DN_OK; }
  if (n > 1) qsort(v, (size_t)n, sizeof *v, pair_cmp);
  r = save(s, f, v, n, hi);
  dn_free(v);
  if (added) *added = k;
  return r;
}

int dn_wix_filter(DnStore *s, DnFolder *f, const DnQuery *q, u8 **mask, u32 *upto)
{
  u32 keys[16];
  int nk = dn_query_index_keys(q, keys, 16), j, r;
  Pair *v;
  long n, i;
  u32 top;
  u8 *m, *cur;
  *mask = NULL;
  if (!nk) return DN_ENOTFOUND;
  if ((r = load(s, f, &v, &n, upto))) return r == DN_EFORMAT ? DN_ENOTFOUND : r;
  top = f->nextid > *upto ? f->nextid : *upto + 1;
  if (!(m = (u8 *)dn_alloc((size_t)top + 1)) || !(cur = (u8 *)dn_alloc((size_t)top + 1))) { dn_free(m); dn_free(v); return DN_ENOMEM; }
  memset(m, 1, (size_t)top + 1);
  for (j = 0; j < nk; j++) {
    long lo = 0, hi = n;
    memset(cur, 0, (size_t)top + 1);
    while (lo < hi) { long mid = (lo + hi) / 2; if (v[mid].key < keys[j]) lo = mid + 1; else hi = mid; }
    for (i = lo; i < n && v[i].key == keys[j]; i++) if (v[i].id <= top) cur[v[i].id] = 1;
    for (i = 0; i <= (long)top; i++) if ((u32)i <= *upto) m[i] &= cur[i];
  }
  dn_free(cur);
  dn_free(v);
  *mask = m;
  return DN_OK;
}
