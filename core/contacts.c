/* contacts.c - see contacts.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "contacts.h"
#include "calendar.h"
#include "charset.h"
#include "header.h"

static void base_of(u32 id, char *b) { sprintf(b, "ab%u", id); }

static void book_free(DnBook *b)
{
  int i;
  if (!b) return;
  for (i = 0; i < b->n; i++) dn_contact_free(b->c[i]);
  dn_free(b->c);
  dn_free(b->name);
  dn_free(b);
}
static int book_append(DnBook *b, DnContact *c)
{
  if (b->n >= DN_CONTACTS_MAX) return DN_ELIMIT;
  if (b->n == b->cap) {
    int nc = b->cap ? b->cap * 2 : 16;
    DnContact **nv = (DnContact **)dn_realloc(b->c, (size_t)nc * sizeof *nv);
    if (!nv) return DN_ENOMEM;
    b->c = nv;
    b->cap = nc;
  }
  c->id = ++b->nextid;
  b->c[b->n++] = c;
  return DN_OK;
}
static int write_section(DnPeople *p, DnBook *b)
{
  DnSection *sec = dn_section_add(p->store, "addressbook", b->id);
  if (!sec || dn_kv_set(&sec->kv, "name", b->name) || dn_kv_setint(&sec->kv, "readonly", b->readonly)) return DN_ENOMEM;
  dn_store_touch(p->store);
  return DN_OK;
}
static int load_book(DnPeople *p, DnBook *b)
{
  char base[24], *data;
  size_t n;
  DnContact **v;
  int k, i, r;
  base_of(b->id, base);
  r = dn_pim_file_read(p->store, base, "vcf", &data, &n);
  if (r == DN_ENOTFOUND) return DN_OK;
  if (r) return r;
  r = dn_vcard_read(data, n, &v, &k);
  dn_free(data);
  if (r) return r;
  for (i = 0; i < k; i++) if (book_append(b, v[i])) dn_contact_free(v[i]);
  dn_free(v);
  return DN_OK;
}
static int set_append(DnPeople *p, DnBook *b)
{
  DnBook **nb = (DnBook **)dn_realloc(p->book, (size_t)(p->nbook + 1) * sizeof *nb);
  if (!nb) return DN_ENOMEM;
  p->book = nb;
  nb[p->nbook++] = b;
  return DN_OK;
}
DnBook *dn_book_add(DnPeople *p, const char *name)
{
  DnSection *sec = dn_section_add(p->store, "addressbook", 0);
  DnBook *b;
  u32 id;
  if (!sec) return NULL;
  id = sec->id;
  if (!(b = (DnBook *)dn_calloc(1, sizeof *b)) || !(b->name = dn_strdup(name ? name : "Contacts"))) {
    dn_free(b);
    dn_section_remove(p->store, "addressbook", id);
    return NULL;
  }
  b->id = id;
  b->dirty = 1;
  if (write_section(p, b) || set_append(p, b)) { dn_section_remove(p->store, "addressbook", id); book_free(b); return NULL; }
  return b;
}

/* ---- people.txt */
static void seen_clear(DnPeople *p)
{
  int i;
  for (i = 0; i < p->nseen; i++) { dn_free(p->seen[i].addr); dn_free(p->seen[i].name); }
  dn_free(p->seen);
  p->seen = NULL;
  p->nseen = p->capseen = 0;
}
static DnAddrSeen *seen_find(const DnPeople *p, const char *addr)
{
  int i;
  for (i = 0; i < p->nseen; i++) if (!dn_casecmp(p->seen[i].addr, addr)) return &p->seen[i];
  return NULL;
}
static long seen_score(const DnAddrSeen *s, DnTime now)
{
  long sc = (long)(s->count > 1000 ? 1000 : s->count) * 10;
  if (s->last && now >= s->last) {
    long days = (long)((now - s->last) / 86400u);
    if (days < 30) sc += 300 - 10 * days;
  }
  return sc;
}
static DnAddrSeen *seen_add(DnPeople *p, const char *addr, const char *name)
{
  DnAddrSeen *s;
  if (p->nseen >= DN_ADDRIDX_MAX) {
    /* the one that counts least goes */
    int i, w = 0;
    for (i = 1; i < p->nseen; i++)
      if (seen_score(&p->seen[i], 0xFFFFFFFFu) < seen_score(&p->seen[w], 0xFFFFFFFFu) || (seen_score(&p->seen[i], 0xFFFFFFFFu) == seen_score(&p->seen[w], 0xFFFFFFFFu) && p->seen[i].last < p->seen[w].last)) w = i;
    dn_free(p->seen[w].addr);
    dn_free(p->seen[w].name);
    p->seen[w] = p->seen[--p->nseen];
  }
  if (p->nseen == p->capseen) {
    int nc = p->capseen ? p->capseen * 2 : 64;
    DnAddrSeen *nv = (DnAddrSeen *)dn_realloc(p->seen, (size_t)nc * sizeof *nv);
    if (!nv) return NULL;
    p->seen = nv;
    p->capseen = nc;
  }
  s = &p->seen[p->nseen];
  memset(s, 0, sizeof *s);
  if (!(s->addr = dn_strdup(addr)) || !(s->name = dn_strdup(name ? name : ""))) { dn_free(s->addr); dn_free(s->name); return NULL; }
  p->nseen++;
  return s;
}
static void clean_field(char *s) { for (; *s; s++) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' '; }
static int load_seen(DnPeople *p)
{
  char *data, *line, *next;
  size_t n;
  int r = dn_pim_file_read(p->store, "people", "txt", &data, &n);
  if (r == DN_ENOTFOUND) return DN_OK;
  if (r) return r;
  for (line = data; line && *line; line = next) {
    char *f[4];
    int k = 0;
    next = strchr(line, '\n');
    if (next) *next++ = 0;
    f[0] = line;
    for (k = 1; k < 4; k++) { char *t = strchr(f[k - 1], '\t'); if (!t) break; *t = 0; f[k] = t + 1; }
    if (k == 4 && strchr(f[2], '@') && !seen_find(p, f[2])) {
      DnAddrSeen *s = seen_add(p, f[2], f[3]);
      if (!s) { dn_free(data); return DN_ENOMEM; }
      s->count = (u32)strtoul(f[0], NULL, 10);
      s->last = (DnTime)strtoul(f[1], NULL, 10);
    }
  }
  dn_free(data);
  return DN_OK;
}
static int save_seen(DnPeople *p)
{
  DnBuf b;
  int i, r;
  dn_buf_init(&b);
  for (i = 0; i < p->nseen; i++) dn_buf_printf(&b, "%u\t%u\t%s\t%s\n", p->seen[i].count, p->seen[i].last, p->seen[i].addr, p->seen[i].name);
  if (b.oom) { dn_buf_free(&b); return DN_ENOMEM; }
  r = dn_pim_file_write(p->store, "people", "txt", b.p ? b.p : "", b.n);
  dn_buf_free(&b);
  if (!r) p->seen_dirty = 0;
  return r;
}
void dn_people_note_sent(DnPeople *p, const char *name, const char *addr, DnTime when)
{
  DnAddrSeen *s;
  char *a, *nm;
  if (!addr || !strchr(addr, '@') || strlen(addr) > 300) return;
  if (!(a = dn_strdup(addr))) return;
  if (!(nm = dn_strdup(name ? name : ""))) { dn_free(a); return; }
  clean_field(a);
  clean_field(nm);
  if (strlen(nm) > 200) nm[200] = 0;
  if (!(s = seen_find(p, a)) && !(s = seen_add(p, a, nm))) { dn_free(a); dn_free(nm); return; }
  s->count++;
  if (when > s->last) s->last = when;
  if (*nm && strcmp(s->name, nm)) { dn_free(s->name); s->name = nm; nm = NULL; }
  p->seen_dirty = 1;
  dn_free(a);
  dn_free(nm);
}
void dn_people_note_compose(DnPeople *p, const DnCompose *c, DnTime when)
{
  int i;
  for (i = 0; i < c->to.n; i++) dn_people_note_sent(p, c->to.a[i].name, c->to.a[i].addr, when);
  for (i = 0; i < c->cc.n; i++) dn_people_note_sent(p, c->cc.a[i].name, c->cc.a[i].addr, when);
  for (i = 0; i < c->bcc.n; i++) dn_people_note_sent(p, c->bcc.a[i].name, c->bcc.a[i].addr, when);
}
int dn_people_scan_sent(DnPeople *p, DnStore *s, DnFolder *f)
{
  static const char *const fields[3] = { "To", "Cc", "Bcc" };
  int i, k, j, r;
  DnBuf raw;
  if ((r = dn_folder_load(s, f))) return r;
  dn_buf_init(&raw);
  for (i = 0; i < f->nmsg; i++) {
    const DnMsg *m = &f->msg[i];
    DnFields fl;
    size_t body;
    if (m->flags & MF_GONE) continue;
    dn_buf_clear(&raw);
    if (dn_msg_read(s, f, m->id, &raw) || raw.oom) { if (raw.oom) { dn_buf_free(&raw); return DN_ENOMEM; } continue; }
    if (dn_fields_parse(raw.p, raw.n, &fl, &body)) continue;
    for (j = 0; j < 3; j++) {
      int nth;
      const DnField *fd;
      for (nth = 0; (fd = dn_field_find(&fl, fields[j], nth)); nth++) {
        DnAddrList l;
        char *v = dn_unfold(fd->value, fd->vlen);
        memset(&l, 0, sizeof l);
        if (v) dn_addr_parse(v, strlen(v), &l);
        dn_free(v);
        for (k = 0; k < l.n; k++) dn_people_note_sent(p, l.a[k].name, l.a[k].addr, m->date);
        dn_addrlist_free(&l);
      }
    }
    dn_fields_free(&fl);
  }
  dn_buf_free(&raw);
  return DN_OK;
}

/* ---- the books */
int dn_people_open(DnStore *s, DnPeople *p)
{
  int i, r = DN_OK;
  memset(p, 0, sizeof *p);
  p->store = s;
  for (i = 0; i < s->nsec && !r; i++) {
    DnSection *sec = &s->sec[i];
    DnBook *b;
    if (strcmp(sec->type, "addressbook")) continue;
    if (!(b = (DnBook *)dn_calloc(1, sizeof *b)) || !(b->name = dn_strdup(dn_kv_get(&sec->kv, "name") ? dn_kv_get(&sec->kv, "name") : "Contacts"))) {
      dn_free(b);
      r = DN_ENOMEM;
      break;
    }
    b->id = sec->id;
    b->readonly = dn_kv_int(&sec->kv, "readonly", 0) != 0;
    if ((r = load_book(p, b)) || (r = set_append(p, b))) book_free(b);
  }
  if (!r && !p->nbook && !dn_book_add(p, "Contacts")) r = DN_ENOMEM;
  if (!r) r = load_seen(p);
  if (r) { p->store = NULL; dn_people_close(p); memset(p, 0, sizeof *p); }
  return r;
}
static int save_book(DnPeople *p, DnBook *b)
{
  char base[24];
  int r;
  DnBuf out;
  dn_buf_init(&out);
  if ((r = dn_book_export(b, 3, &out))) { dn_buf_free(&out); return r; }
  base_of(b->id, base);
  r = dn_pim_file_write(p->store, base, "vcf", out.p ? out.p : "", out.n);
  dn_buf_free(&out);
  if (!r) b->dirty = 0;
  return r;
}
int dn_people_save(DnPeople *p)
{
  int i, r = DN_OK, e;
  for (i = 0; i < p->nbook; i++) if (p->book[i]->dirty && (e = save_book(p, p->book[i]))) r = e;
  if (p->seen_dirty && (e = save_seen(p))) r = e;
  if (p->store && (e = dn_store_save(p->store))) r = e;
  return r;
}
void dn_people_close(DnPeople *p)
{
  int i;
  if (p->store) dn_people_save(p);
  for (i = 0; i < p->nbook; i++) book_free(p->book[i]);
  dn_free(p->book);
  seen_clear(p);
  p->book = NULL;
  p->nbook = 0;
}
int dn_book_remove(DnPeople *p, u32 id)
{
  int i;
  char base[24];
  for (i = 0; i < p->nbook; i++)
    if (p->book[i]->id == id) {
      base_of(id, base);
      dn_pim_file_remove(p->store, base, "vcf");
      dn_section_remove(p->store, "addressbook", id);
      book_free(p->book[i]);
      memmove(p->book + i, p->book + i + 1, (size_t)(p->nbook - i - 1) * sizeof *p->book);
      p->nbook--;
      return DN_OK;
    }
  return DN_ENOTFOUND;
}
DnBook *dn_book_get(const DnPeople *p, u32 id)
{
  int i;
  for (i = 0; i < p->nbook; i++) if (p->book[i]->id == id) return p->book[i];
  return NULL;
}
DnBook *dn_book_default(const DnPeople *p)
{
  int i;
  for (i = 0; i < p->nbook; i++) if (!p->book[i]->readonly) return p->book[i];
  return p->nbook ? p->book[0] : NULL;
}

/* ---- contacts */
static char *urn_uid(void)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_buf_printf(&b, "urn:uuid:%08x-%04x-4%03x-%04x-%04x%08x", dn_random(), dn_random() & 0xFFFF, dn_random() & 0xFFF,
                (dn_random() & 0x3FFF) | 0x8000, dn_random() & 0xFFFF, dn_random());
  return dn_buf_take(&b);
}
int dn_contact_put(DnPeople *p, DnBook *b, DnContact *c, DnTime now, u32 *id)
{
  int r;
  if (!c->uid && !(c->uid = urn_uid())) { dn_contact_free(c); return DN_ENOMEM; }
  if (!c->rev) c->rev = now;
  if ((r = book_append(b, c))) { dn_contact_free(c); return r; }
  b->dirty = 1;
  if (id) *id = c->id;
  return DN_OK;
}
DnContact *dn_contact_get(const DnBook *b, u32 id)
{
  int i;
  for (i = 0; i < b->n; i++) if (b->c[i]->id == id) return b->c[i];
  return NULL;
}
int dn_contact_changed(DnPeople *p, DnBook *b, DnContact *c, DnTime now) { c->rev = now; b->dirty = 1; return DN_OK; }
int dn_contact_delete(DnPeople *p, DnBook *b, u32 id)
{
  int i;
  for (i = 0; i < b->n; i++)
    if (b->c[i]->id == id) {
      dn_contact_free(b->c[i]);
      memmove(b->c + i, b->c + i + 1, (size_t)(b->n - i - 1) * sizeof *b->c);
      b->n--;
      b->dirty = 1;
      return DN_OK;
    }
  return DN_ENOTFOUND;
}
DnContact *dn_people_by_addr(const DnPeople *p, const char *addr, DnBook **in)
{
  int i, j;
  for (i = 0; i < p->nbook; i++)
    for (j = 0; j < p->book[i]->n; j++) {
      DnContact *c = p->book[i]->c[j];
      if (!c->group && dn_contact_has_email(c, addr)) { if (in) *in = p->book[i]; return c; }
    }
  return NULL;
}
DnContact *dn_people_by_uid(const DnPeople *p, const char *uid, DnBook **in)
{
  int i, j;
  if (!uid) return NULL;
  for (i = 0; i < p->nbook; i++)
    for (j = 0; j < p->book[i]->n; j++) {
      DnContact *c = p->book[i]->c[j];
      if (c->uid && !strcmp(c->uid, uid)) { if (in) *in = p->book[i]; return c; }
    }
  return NULL;
}
int dn_people_add_sender(DnPeople *p, DnBook *b, const char *name, const char *addr, DnTime now, DnContact **out)
{
  DnContact *c;
  int r;
  *out = NULL;
  if (!addr || !strchr(addr, '@')) return DN_EINVAL;
  if ((c = dn_people_by_addr(p, addr, NULL))) { *out = c; return DN_OK; }
  if (!(c = dn_contact_new())) return DN_ENOMEM;
  if ((name && *name && dn_contact_set_name(c, name)) || dn_labeled_add(&c->email, &c->nemail, addr, "")) { dn_contact_free(c); return DN_ENOMEM; }
  if ((r = dn_contact_put(p, b, c, now, NULL))) return r;
  *out = c;
  return DN_OK;
}

/* ---- groups */
DnContact *dn_group_new(DnPeople *p, DnBook *b, const char *name, DnTime now)
{
  DnContact *g = dn_contact_new();
  if (!g) return NULL;
  g->group = 1;
  if (dn_contact_set(&g->fn, name)) { dn_contact_free(g); return NULL; }
  if (dn_contact_put(p, b, g, now, NULL)) return NULL;    /* (it freed g) */
  return g;
}
int dn_group_add_contact(DnContact *g, const DnContact *m)
{
  if (!m->uid || m == g) return DN_EINVAL;
  return dn_contact_add_member(g, m->uid);
}
int dn_group_add_address(DnContact *g, const char *name, const char *addr)
{
  DnBuf b;
  int r;
  if (!addr || !strchr(addr, '@')) return DN_EINVAL;
  dn_buf_init(&b);
  dn_buf_adds(&b, "mailto:");
  dn_buf_adds(&b, addr);
  if (b.oom) return DN_ENOMEM;
  r = dn_contact_add_member(g, dn_buf_str(&b));
  dn_buf_free(&b);
  return r;
}
int dn_group_remove_member(DnContact *g, int i)
{
  if (i < 0 || i >= g->nmember) return DN_EINVAL;
  dn_free(g->member[i]);
  memmove(g->member + i, g->member + i + 1, (size_t)(g->nmember - i - 1) * sizeof *g->member);
  g->nmember--;
  return DN_OK;
}
static int expand(const DnPeople *p, const DnContact *g, DnAddrList *out, const DnContact **path, int depth)
{
  int i, k, r;
  if (depth >= 16) return DN_OK;
  for (k = 0; k < depth; k++) if (path[k] == g) return DN_OK;   /* a loop */
  path[depth] = g;
  for (i = 0; i < g->nmember; i++) {
    const char *m = g->member[i];
    const char *addr = NULL, *name = "";
    if (dn_casestarts(m, "mailto:")) addr = m + 7;
    else {
      const DnContact *c = dn_people_by_uid(p, m, NULL);
      if (!c && dn_casestarts(m, "urn:uuid:")) c = dn_people_by_uid(p, m + 9, NULL);
      if (!c) continue;
      if (c->group) { if ((r = expand(p, c, out, path, depth + 1))) return r; continue; }
      addr = dn_contact_email(c);
      name = dn_contact_name(c);
    }
    if (!addr || !*addr) continue;
    for (k = 0; k < out->n; k++) if (dn_addr_same(out->a[k].addr, addr)) break;
    if (k < out->n) continue;
    if (!*name) { const DnContact *c = dn_people_by_addr(p, addr, NULL); if (c) name = dn_contact_name(c); }
    if ((r = dn_addrlist_add(out, name, addr))) return r;
  }
  return DN_OK;
}
int dn_group_expand(const DnPeople *p, const DnContact *g, DnAddrList *out)
{
  const DnContact *path[16];
  return expand(p, g, out, path, 0);
}

/* ---- finding */
static void hay_add(DnBuf *b, const char *s) { if (s && *s) { dn_buf_adds(b, s); dn_buf_addc(b, '\n'); } }
static void contact_hay(const DnContact *c, DnBuf *h)
{
  int k;
  hay_add(h, c->fn); hay_add(h, c->given); hay_add(h, c->family); hay_add(h, c->middle); hay_add(h, c->nickname);
  hay_add(h, c->org); hay_add(h, c->dept); hay_add(h, c->title); hay_add(h, c->note);
  for (k = 0; k < c->nemail; k++) hay_add(h, c->email[k].value);
  for (k = 0; k < c->ntel; k++) hay_add(h, c->tel[k].value);
  for (k = 0; k < c->nadr; k++) { hay_add(h, c->adr[k].street); hay_add(h, c->adr[k].city); hay_add(h, c->adr[k].country); }
  for (k = 0; k < c->ncat; k++) hay_add(h, c->cat[k]);
}
typedef struct SortKey { char *key; DnPeopleHit hit; } SortKey;
static int sk_cmp(const void *a, const void *b)
{
  const SortKey *x = (const SortKey *)a, *y = (const SortKey *)b;
  int r = strcmp(x->key, y->key);
  return r ? r : (x->hit.c->id < y->hit.c->id ? -1 : x->hit.c->id > y->hit.c->id);
}
static int collect(const DnPeople *p, const char *const *w, int nw, int favorites_only, DnPeopleHit **out, int *n)
{
  SortKey *keys = NULL;
  int i, j, k = 0, cap = 0, r = DN_OK;
  DnBuf h, f;
  *out = NULL;
  *n = 0;
  dn_buf_init(&h);
  dn_buf_init(&f);
  for (i = 0; i < p->nbook && !r; i++)
    for (j = 0; j < p->book[i]->n && !r; j++) {
      DnContact *c = p->book[i]->c[j];
      if (favorites_only && !c->favorite) continue;
      if (nw) {
        dn_buf_clear(&h);
        contact_hay(c, &h);
        if (h.oom) { r = DN_ENOMEM; break; }
        if (!dn_pim_match(w, nw, dn_buf_str(&h))) continue;
      }
      if (k == cap) {
        int nc = cap ? cap * 2 : 32;
        SortKey *nv = (SortKey *)dn_realloc(keys, (size_t)nc * sizeof *nv);
        if (!nv) { r = DN_ENOMEM; break; }
        keys = nv;
        cap = nc;
      }
      dn_buf_clear(&h);
      dn_buf_clear(&f);
      dn_contact_file_as(c, &h);
      dn_fold(dn_buf_str(&h), h.n, &f);
      if (f.oom || h.oom || !(keys[k].key = dn_strdup(dn_buf_str(&f)))) { r = DN_ENOMEM; break; }
      keys[k].hit.book = p->book[i];
      keys[k].hit.c = c;
      k++;
    }
  dn_buf_free(&h);
  dn_buf_free(&f);
  if (!r && k) {
    qsort(keys, (size_t)k, sizeof *keys, sk_cmp);
    if (!(*out = (DnPeopleHit *)dn_alloc((size_t)k * sizeof **out))) r = DN_ENOMEM;
    else { for (i = 0; i < k; i++) (*out)[i] = keys[i].hit; *n = k; }
  }
  for (i = 0; i < k; i++) dn_free(keys[i].key);
  dn_free(keys);
  return r;
}
int dn_people_search(const DnPeople *p, const char *q, DnPeopleHit **out, int *n)
{
  char **w;
  int nw, r;
  if ((r = dn_pim_words(q, &w, &nw))) return r;
  r = collect(p, (const char *const *)w, nw, 0, out, n);
  dn_ic_strings_free(w, nw);
  return r;
}
int dn_people_favorites(const DnPeople *p, DnPeopleHit **out, int *n) { return collect(p, NULL, 0, 1, out, n); }

int dn_people_duplicates(const DnBook *bk, int **a, int **b, int *n)
{
  char **names;
  int i, j, k = 0, cap = 0, e, f;
  *a = *b = NULL;
  *n = 0;
  if (!bk->n) return DN_OK;
  if (!(names = (char **)dn_calloc((size_t)bk->n, sizeof *names))) return DN_ENOMEM;
  for (i = 0; i < bk->n; i++) {
    DnBuf fb;
    const char *nm = dn_contact_name(bk->c[i]);
    dn_buf_init(&fb);
    dn_fold(nm, strlen(nm), &fb);
    if (fb.oom || !(names[i] = dn_buf_take(&fb))) { dn_ic_strings_free(names, bk->n); return DN_ENOMEM; }
  }
  for (i = 0; i < bk->n && k < 1000; i++) {
    const DnContact *x = bk->c[i];
    if (x->group) continue;
    for (j = i + 1; j < bk->n && k < 1000; j++) {
      const DnContact *y = bk->c[j];
      int dup = 0;
      if (y->group) continue;
      if (names[i][0] && !strcmp(names[i], names[j]) && strchr(names[i], ' ')) dup = 1;
      for (e = 0; e < x->nemail && !dup; e++) for (f = 0; f < y->nemail && !dup; f++) if (!dn_casecmp(x->email[e].value, y->email[f].value)) dup = 1;
      if (!dup) continue;
      if (k == cap) {
        int nc = cap ? cap * 2 : 16;
        int *na = (int *)dn_realloc(*a, (size_t)nc * sizeof *na), *nb;
        if (na) *a = na;
        nb = na ? (int *)dn_realloc(*b, (size_t)nc * sizeof *nb) : NULL;
        if (!na || !nb) { dn_free(*a); dn_free(*b); *a = *b = NULL; dn_ic_strings_free(names, bk->n); return DN_ENOMEM; }
        *b = nb;
        cap = nc;
      }
      (*a)[k] = i;
      (*b)[k] = j;
      k++;
    }
  }
  dn_ic_strings_free(names, bk->n);
  *n = k;
  return DN_OK;
}
static int fill(char **dst, const char *src) { return (!*dst || !**dst) && src && *src ? dn_contact_set(dst, src) : DN_OK; }
int dn_contact_merge(DnPeople *p, DnBook *bk, u32 keep, u32 drop, DnTime now)
{
  DnContact *k = dn_contact_get(bk, keep), *d = dn_contact_get(bk, drop), *m;
  int i, r = DN_OK;
  if (!k || !d || k == d) return DN_EINVAL;
  /* on a copy, so that running out of memory leaves both as they were */
  if (!(m = dn_contact_dup(k))) return DN_ENOMEM;
  m->id = k->id;
  r |= fill(&m->fn, d->fn) | fill(&m->family, d->family) | fill(&m->given, d->given) | fill(&m->middle, d->middle);
  r |= fill(&m->prefix, d->prefix) | fill(&m->suffix, d->suffix) | fill(&m->nickname, d->nickname) | fill(&m->org, d->org);
  r |= fill(&m->dept, d->dept) | fill(&m->title, d->title) | fill(&m->role, d->role) | fill(&m->photo_uri, d->photo_uri);
  for (i = 0; i < d->nemail && !r; i++) r = dn_labeled_add(&m->email, &m->nemail, d->email[i].value, d->email[i].type) == DN_ENOMEM;
  for (i = 0; i < d->ntel && !r; i++) r = dn_labeled_add(&m->tel, &m->ntel, d->tel[i].value, d->tel[i].type) == DN_ENOMEM;
  for (i = 0; i < d->nurl && !r; i++) r = dn_labeled_add(&m->url, &m->nurl, d->url[i].value, d->url[i].type) == DN_ENOMEM;
  for (i = 0; i < d->nimpp && !r; i++) r = dn_labeled_add(&m->impp, &m->nimpp, d->impp[i].value, d->impp[i].type) == DN_ENOMEM;
  for (i = 0; i < d->nadr && !r; i++) {
    int j, same = 0;
    for (j = 0; j < m->nadr; j++)
      if (!dn_casecmp(m->adr[j].street ? m->adr[j].street : "", d->adr[i].street ? d->adr[i].street : "") &&
          !dn_casecmp(m->adr[j].city ? m->adr[j].city : "", d->adr[i].city ? d->adr[i].city : "")) same = 1;
    if (!same) r = dn_contact_add_adr(m, &d->adr[i]) == DN_ENOMEM;
  }
  for (i = 0; i < d->ncat && !r; i++) r = dn_contact_add_cat(m, d->cat[i]) == DN_ENOMEM;
  if (!r && d->note && *d->note && (!m->note || !strstr(m->note, d->note))) {
    DnBuf nb;
    dn_buf_init(&nb);
    if (m->note && *m->note) { dn_buf_adds(&nb, m->note); dn_buf_adds(&nb, "\n\n"); }
    dn_buf_adds(&nb, d->note);
    if (nb.oom) r = 1;
    else { dn_free(m->note); m->note = dn_buf_take(&nb); }
  }
  if (!r && !m->nphoto && d->nphoto) {
    if (!(m->photo = (char *)dn_alloc(d->nphoto)) || fill(&m->photo_type, d->photo_type)) r = 1;
    else { memcpy(m->photo, d->photo, d->nphoto); m->nphoto = d->nphoto; }
  }
  if (!m->bday_m) { m->bday_y = d->bday_y; m->bday_m = d->bday_m; m->bday_d = d->bday_d; }
  if (!m->anniv_m) { m->anniv_y = d->anniv_y; m->anniv_m = d->anniv_m; m->anniv_d = d->anniv_d; }
  m->favorite |= d->favorite;
  if (r) { dn_contact_free(m); return DN_ENOMEM; }
  for (i = 0; i < bk->n; i++) if (bk->c[i] == k) { bk->c[i] = m; dn_contact_free(k); break; }
  /* lists that named the dropped one name the kept one */
  {
    int b2, j, x;
    for (b2 = 0; b2 < p->nbook; b2++)
      for (j = 0; j < p->book[b2]->n; j++) {
        DnContact *g = p->book[b2]->c[j];
        if (!g->group || !d->uid) continue;
        for (x = 0; x < g->nmember; x++) if (!strcmp(g->member[x], d->uid) && m->uid) { dn_contact_set(&g->member[x], m->uid); p->book[b2]->dirty = 1; }
      }
  }
  dn_contact_changed(p, bk, m, now);
  return dn_contact_delete(p, bk, drop);
}

/* ---- in and out */
int dn_book_import(DnPeople *p, DnBook *b, const char *vcf, size_t n, DnTime now, int *added, int *updated)
{
  DnContact **v;
  int k, i, r, a = 0, u = 0;
  if (added) *added = 0;
  if (updated) *updated = 0;
  if ((r = dn_vcard_read(vcf, n, &v, &k))) return r;
  for (i = 0; i < k; i++) {
    DnContact *old = NULL;
    int j;
    if (!r && v[i]->uid) for (j = 0; j < b->n; j++) if (b->c[j]->uid && !strcmp(b->c[j]->uid, v[i]->uid)) { old = b->c[j]; break; }
    if (r) { dn_contact_free(v[i]); continue; }
    if (old) {
      v[i]->id = old->id;
      b->c[j] = v[i];
      dn_contact_free(old);
      b->dirty = 1;
      u++;
    } else if ((r = dn_contact_put(p, b, v[i], now, NULL)) == DN_OK) a++;
  }
  dn_free(v);
  if (added) *added = a;
  if (updated) *updated = u;
  return r == DN_ELIMIT ? DN_OK : r;
}
int dn_book_export(const DnBook *b, int version, DnBuf *out)
{
  int i;
  for (i = 0; i < b->n; i++) dn_vcard_write(b->c[i], version, out);
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* ---- completion */
void dn_suggest_free(DnSuggestList *l)
{
  int i;
  for (i = 0; i < l->n; i++) { dn_free(l->v[i].name); dn_free(l->v[i].addr); }
  dn_free(l->v);
  l->v = NULL;
  l->n = 0;
}
static int is_sep(int c) { return c == ' ' || c == '.' || c == '_' || c == '-' || c == '+' || c == '@' || c == ',' || c == '(' || c == ')' || c == '"' || c == '<' || c == '\''; }
/* prefix (folded) starts a word of s */
static int word_starts(const char *pre, size_t pn, const char *s)
{
  DnBuf f;
  const char *h;
  size_t i, n;
  int ok = 0;
  if (!s || !*s) return 0;
  dn_buf_init(&f);
  dn_fold(s, strlen(s), &f);
  h = dn_buf_str(&f);
  n = f.n;
  for (i = 0; i + pn <= n && !ok; i++) if ((i == 0 || is_sep((u8)h[i - 1])) && !memcmp(h + i, pre, pn)) ok = 1;
  dn_buf_free(&f);
  return ok;
}
static int sug_add(DnSuggestList *l, int *cap, const char *name, const char *addr, DnContact *c, long score)
{
  int i;
  for (i = 0; i < l->n; i++)
    if (*addr ? !dn_casecmp(l->v[i].addr, addr) : (!l->v[i].addr[0] && l->v[i].c == c)) {
      l->v[i].score += score;
      if (c && !l->v[i].c) {
        char *nm = dn_strdup(name);
        if (!nm) return DN_ENOMEM;
        dn_free(l->v[i].name);
        l->v[i].name = nm;
        l->v[i].c = c;
      }
      return DN_OK;
    }
  if (l->n == *cap) {
    int nc = *cap ? *cap * 2 : 16;
    DnSuggest *nv = (DnSuggest *)dn_realloc(l->v, (size_t)nc * sizeof *nv);
    if (!nv) return DN_ENOMEM;
    l->v = nv;
    *cap = nc;
  }
  l->v[l->n].name = dn_strdup(name ? name : "");
  l->v[l->n].addr = dn_strdup(addr);
  if (!l->v[l->n].name || !l->v[l->n].addr) { dn_free(l->v[l->n].name); dn_free(l->v[l->n].addr); return DN_ENOMEM; }
  l->v[l->n].c = c;
  l->v[l->n].score = score;
  l->n++;
  return DN_OK;
}
static int sug_cmp(const void *a, const void *b)
{
  const DnSuggest *x = (const DnSuggest *)a, *y = (const DnSuggest *)b;
  if (x->score != y->score) return x->score > y->score ? -1 : 1;
  return dn_casecmp(x->name, y->name);
}
int dn_people_complete(const DnPeople *p, const char *prefix, int max, DnTime now, DnSuggestList *out)
{
  DnBuf pf;
  const char *pre;
  size_t pn;
  int i, j, e, cap = 0, r = DN_OK;
  memset(out, 0, sizeof *out);
  dn_buf_init(&pf);
  while (prefix && (*prefix == ' ' || *prefix == '"')) prefix++;
  if (!prefix || !*prefix) return DN_OK;
  if (dn_fold(prefix, strlen(prefix), &pf)) { dn_buf_free(&pf); return DN_ENOMEM; }
  pre = dn_buf_str(&pf);
  pn = pf.n;
  while (pn && pre[pn - 1] == ' ') pn--;
  for (i = 0; i < p->nseen && !r; i++) {
    const DnAddrSeen *s = &p->seen[i];
    if (word_starts(pre, pn, s->name) || word_starts(pre, pn, s->addr)) r = sug_add(out, &cap, s->name, s->addr, NULL, seen_score(s, now));
  }
  for (i = 0; i < p->nbook && !r; i++)
    for (j = 0; j < p->book[i]->n && !r; j++) {
      DnContact *c = p->book[i]->c[j];
      const char *nm = dn_contact_name(c);
      int name_hit = word_starts(pre, pn, nm) || word_starts(pre, pn, c->nickname) || word_starts(pre, pn, c->org);
      long bonus = 50 + (c->favorite ? 200 : 0);
      if (c->group) {
        if (name_hit) r = sug_add(out, &cap, nm, "", c, bonus + 100);
        continue;
      }
      for (e = 0; e < c->nemail && !r; e++) {
        const DnAddrSeen *s;
        if (!name_hit && !word_starts(pre, pn, c->email[e].value)) continue;
        s = seen_find(p, c->email[e].value);
        /* the score of its use is added once, where the index entry already gave it */
        r = sug_add(out, &cap, nm, c->email[e].value, c, bonus + (s && !(word_starts(pre, pn, s->name) || word_starts(pre, pn, s->addr)) ? seen_score(s, now) : 0));
      }
    }
  dn_buf_free(&pf);
  if (r) { dn_suggest_free(out); return r; }
  if (out->n > 1) qsort(out->v, (size_t)out->n, sizeof *out->v, sug_cmp);
  while (out->n > max && max >= 0) { out->n--; dn_free(out->v[out->n].name); dn_free(out->v[out->n].addr); }
  return DN_OK;
}
int dn_people_resolve(const DnPeople *p, const char *text, DnTime now, DnAddrList *out)
{
  DnSuggestList l;
  int i, j, r;
  char *t;
  if (!text) return DN_ENOTFOUND;
  if (strchr(text, '@')) {
    DnAddrList a;
    memset(&a, 0, sizeof a);
    if ((r = dn_addr_parse(text, strlen(text), &a))) { dn_addrlist_free(&a); return r; }
    for (i = 0; i < a.n && !r; i++) if (a.a[i].addr[0]) r = dn_addrlist_add(out, a.a[i].name, a.a[i].addr);
    j = a.n;
    dn_addrlist_free(&a);
    return r ? r : j ? DN_OK : DN_ENOTFOUND;
  }
  if (!(t = dn_strdup(text))) return DN_ENOMEM;
  dn_trim(t);
  /* a name given whole */
  for (i = 0; i < p->nbook; i++)
    for (j = 0; j < p->book[i]->n; j++) {
      DnContact *c = p->book[i]->c[j];
      if (dn_casecmp(dn_contact_name(c), t) && (!c->nickname || dn_casecmp(c->nickname, t))) continue;
      dn_free(t);
      if (c->group) return dn_group_expand(p, c, out);
      if (!dn_contact_email(c)) return DN_ENOTFOUND;
      return dn_addrlist_add(out, dn_contact_name(c), dn_contact_email(c));
    }
  r = dn_people_complete(p, t, 8, now, &l);
  dn_free(t);
  if (r) return r;
  if (!l.n) r = DN_ENOTFOUND;
  else if (l.n > 1) r = DN_EINVAL;
  else if (!l.v[0].addr[0] && l.v[0].c) r = dn_group_expand(p, l.v[0].c, out);
  else r = dn_addrlist_add(out, l.v[0].name, l.v[0].addr);
  dn_suggest_free(&l);
  return r;
}
