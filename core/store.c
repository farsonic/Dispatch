/* store.c - see store.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "store.h"
#include "summary.h"

/* ---- the files' layout */
#define IDX_HEAD 16
#define DAT_HEAD 20
enum { R_ID = 4, R_FLAGS = 8, R_CATS = 12, R_DUE = 16, R_SNOOZE = 20, R_UID = 24, R_DATE = 28, R_RECV = 32,
       R_OFF = 36, R_LEN = 40, R_MSGID = 44, R_PARENT = 52, R_ROOT = 60, R_STR = 68 };
#define NSTR 6

/* ---- an arena for the strings of messages added while a folder is open */
typedef struct Chunk { struct Chunk *next; size_t used, cap; } Chunk;
struct DnArena { Chunk *head; };

static const char *arena_str(DnArena **ap, const char *s)
{
  size_t n = strlen(s) + 1;
  Chunk *c;
  char *d;
  if (!*ap && !(*ap = (DnArena *)dn_calloc(1, sizeof **ap))) return NULL;
  c = (*ap)->head;
  if (!c || c->cap - c->used < n) {
    size_t cap = n > 16000 ? n : 16000;
    if (!(c = (Chunk *)dn_alloc(sizeof *c + cap))) return NULL;
    c->next = (*ap)->head;
    c->used = 0;
    c->cap = cap;
    (*ap)->head = c;
  }
  d = (char *)(c + 1) + c->used;
  memcpy(d, s, n);
  c->used += n;
  return d;
}
static void arena_free(DnArena *a)
{
  Chunk *c, *n;
  if (!a) return;
  for (c = a->head; c; c = n) { n = c->next; dn_free(c); }
  dn_free(a);
}

/* ---- files */
char *dn_store_path(const DnStore *s, const char *name)
{
  DnBuf b;
  size_t n = strlen(s->dir);
  dn_buf_init(&b);
  dn_buf_adds(&b, s->dir);
  if (n && s->dir[n - 1] != '/' && s->dir[n - 1] != ':') dn_buf_addc(&b, '/');
  dn_buf_adds(&b, name);
  return dn_buf_take(&b);
}
static char *fpath(const DnStore *s, const DnFolder *f, const char *ext)
{
  char name[40];
  sprintf(name, "f%u.%s", f->id, ext);
  return dn_store_path(s, name);
}
static long file_size(const char *path)
{
  FILE *fp = fopen(path, "rb");
  long n;
  if (!fp) return -1;
  if (fseek(fp, 0, SEEK_END)) { fclose(fp); return -1; }
  n = ftell(fp);
  fclose(fp);
  return n;
}
static int read_file(const char *path, char **out, size_t *n)
{
  FILE *fp = fopen(path, "rb");
  long len;
  char *p;
  *out = NULL;
  *n = 0;
  if (!fp) return DN_ENOTFOUND;
  if (fseek(fp, 0, SEEK_END) || (len = ftell(fp)) < 0 || fseek(fp, 0, SEEK_SET)) { fclose(fp); return DN_EIO; }
  if (!(p = (char *)dn_alloc((size_t)len + 1))) { fclose(fp); return DN_ENOMEM; }
  if (len && fread(p, 1, (size_t)len, fp) != (size_t)len) { fclose(fp); dn_free(p); return DN_EIO; }
  fclose(fp);
  p[len] = 0;
  *out = p;
  *n = (size_t)len;
  return DN_OK;
}
/* an existing file opened to be changed in place; dn_store_test_update_fails(1) makes it fail, as it
   does under vamos or while another program has the file open on AmigaOS */
static int update_fails;
void dn_store_test_update_fails(int on) { update_fails = on; }
static FILE *open_update(const char *path)
{
  return update_fails ? NULL : fopen(path, "r+b");
}
/* append to a file (made if missing); *at gets where the data went. A file that is there but can't
   be opened for update is an error, never made again: "w+b" would empty it. (vbcc's C library opens
   "r+b" with Open(MODE_OLDFILE) and then ChangeMode() to an exclusive lock, so on AmigaOS this fails
   while anything else has the file open, and always under vamos, which has no ChangeMode.) */
static int append_file(const char *path, const void *a, size_t an, const void *b, size_t bn, u32 *at)
{
  FILE *fp = file_size(path) >= 0 ? open_update(path) : fopen(path, "wb");
  long pos;
  if (!fp) return DN_EIO;
  if (fseek(fp, 0, SEEK_END) || (pos = ftell(fp)) < 0) { fclose(fp); return DN_EIO; }
  if ((an && fwrite(a, 1, an, fp) != an) || (bn && fwrite(b, 1, bn, fp) != bn)) { fclose(fp); return DN_EIO; }
  if (fclose(fp)) return DN_EIO;
  if (at) *at = (u32)pos;
  return DN_OK;
}
static int write_at(const char *path, u32 at, const void *data, size_t n)
{
  FILE *fp = open_update(path);
  if (!fp) return DN_EIO;
  if (fseek(fp, (long)at, SEEK_SET) || fwrite(data, 1, n, fp) != n) { fclose(fp); return DN_EIO; }
  return fclose(fp) ? DN_EIO : DN_OK;
}
/* replace path by tmp (Amiga's Rename won't replace a file, so the old one goes first) */
static int replace_file(const char *tmp, const char *path)
{
  remove(path);
  return rename(tmp, path) ? DN_EIO : DN_OK;
}

/* ---- store.txt */
static void put_value(FILE *fp, const char *v)
{
  for (; *v; v++) {
    if (*v == '\\') fputs("\\\\", fp);
    else if (*v == '\n') fputs("\\n", fp);
    else if (*v == '\r') fputs("\\r", fp);
    else fputc(*v, fp);
  }
}
static void put_kv(FILE *fp, const char *k, const char *v)
{
  fputs(k, fp);
  fputc('=', fp);
  put_value(fp, v ? v : "");
  fputc('\n', fp);
}
static void put_int(FILE *fp, const char *k, unsigned long v) { fprintf(fp, "%s=%lu\n", k, v); }
static void put_rest(FILE *fp, const DnKV *kv)
{
  int i;
  for (i = 0; i < kv->n; i++) put_kv(fp, kv->k[i], kv->v[i]);
}

static const char *const acc_kinds[] = { "local", "imap", "pop3" };

static int write_store(DnStore *s)
{
  char *path = dn_store_path(s, "store.txt"), *tmp = dn_store_path(s, "store.new"), *old = dn_store_path(s, "store.old");
  FILE *fp;
  int i, r = DN_OK;
  if (!path || !tmp || !old) { r = DN_ENOMEM; goto done; }
  if (!(fp = fopen(tmp, "wb"))) { r = DN_EIO; goto done; }
  fputs("# Dispatch's mail store: accounts, folders, categories, rules and settings.\n"
        "# Written by Dispatch; change it only while Dispatch is not running.\n", fp);
  fputs("[store]\n", fp);
  put_int(fp, "version", DN_STORE_VERSION);
  put_int(fp, "next.account", s->next_account);
  put_int(fp, "next.folder", s->next_folder);
  put_rest(fp, &s->kv);
  for (i = 0; i < s->nacc; i++) {
    DnAccount *a = s->acc[i];
    fprintf(fp, "\n[account %u]\n", a->id);
    put_kv(fp, "kind", acc_kinds[a->kind >= 0 && a->kind <= 2 ? a->kind : 0]);
    put_kv(fp, "name", a->name);
    put_kv(fp, "address", a->address);
    put_kv(fp, "fullname", a->fullname);
    put_rest(fp, &a->kv);
  }
  for (i = 0; i < s->nfold; i++) {
    DnFolder *f = s->fold[i];
    fprintf(fp, "\n[folder %u]\n", f->id);
    put_int(fp, "account", f->account);
    put_int(fp, "parent", f->parent);
    put_kv(fp, "kind", dn_folder_kind_name(f->kind));
    put_kv(fp, "name", f->name);
    put_int(fp, "flags", f->fflags);
    put_int(fp, "total", f->total);
    put_int(fp, "unread", f->unread);
    put_rest(fp, &f->kv);
  }
  for (i = 0; i < DN_MAX_CATS; i++) {
    if (!s->cat[i].name) continue;
    fprintf(fp, "\n[category %d]\n", i);
    put_kv(fp, "name", s->cat[i].name);
    fprintf(fp, "color=%06x\n", s->cat[i].rgb & 0xFFFFFF);
  }
  for (i = 0; i < s->nsec; i++) {
    fprintf(fp, "\n[%s %u]\n", s->sec[i].type, s->sec[i].id);
    put_rest(fp, &s->sec[i].kv);
  }
  if (ferror(fp)) { fclose(fp); remove(tmp); r = DN_EIO; goto done; }
  if (fclose(fp)) { remove(tmp); r = DN_EIO; goto done; }
  remove(old);
  rename(path, old);
  if (rename(tmp, path)) { r = DN_EIO; goto done; }
  s->dirty = 0;
done:
  dn_free(path); dn_free(tmp); dn_free(old);
  return r;
}

int dn_store_save_force(DnStore *s) { return write_store(s); }
int dn_store_save(DnStore *s) { return s->dirty ? write_store(s) : DN_OK; }
void dn_store_touch(DnStore *s) { s->dirty = 1; }

static char *unescape_value(const char *v)
{
  DnBuf b;
  dn_buf_init(&b);
  for (; *v; v++) {
    if (*v == '\\' && v[1]) {
      v++;
      dn_buf_addc(&b, *v == 'n' ? '\n' : *v == 'r' ? '\r' : *v);
    } else dn_buf_addc(&b, *v);
  }
  return dn_buf_take(&b);
}

static DnAccount *new_account(void)
{
  DnAccount *a = (DnAccount *)dn_calloc(1, sizeof *a);
  if (a && (!(a->name = dn_strdup("")) || !(a->address = dn_strdup("")) || !(a->fullname = dn_strdup("")))) {
    dn_free(a->name); dn_free(a->address); dn_free(a); return NULL;
  }
  return a;
}
static void free_account(DnAccount *a)
{
  if (!a) return;
  dn_free(a->name); dn_free(a->address); dn_free(a->fullname);
  dn_kv_free(&a->kv);
  dn_free(a);
}
static DnFolder *new_folder(void)
{
  DnFolder *f = (DnFolder *)dn_calloc(1, sizeof *f);
  if (f && !(f->name = dn_strdup(""))) { dn_free(f); return NULL; }
  return f;
}
static void free_folder(DnStore *s, DnFolder *f)
{
  if (!f) return;
  dn_folder_unload(s, f);
  dn_free(f->name);
  dn_kv_free(&f->kv);
  dn_free(f);
}

static int push_ptr(void ***arr, int *n, void *p)
{
  void **na = (void **)dn_realloc(*arr, (size_t)(*n + 1) * sizeof *na);
  if (!na) return DN_ENOMEM;
  *arr = na;
  na[(*n)++] = p;
  return DN_OK;
}

/* one key=value of a section into what it describes */
static int set_field(DnStore *s, const char *type, void *obj, const char *k, const char *v)
{
  char *e;
  if (!strcmp(type, "store")) {
    if (!strcmp(k, "version")) return DN_OK;
    if (!strcmp(k, "next.account")) { s->next_account = (u32)strtoul(v, &e, 10); return DN_OK; }
    if (!strcmp(k, "next.folder")) { s->next_folder = (u32)strtoul(v, &e, 10); return DN_OK; }
    return dn_kv_set(&s->kv, k, v);
  }
  if (!strcmp(type, "account")) {
    DnAccount *a = (DnAccount *)obj;
    char **dst = !strcmp(k, "name") ? &a->name : !strcmp(k, "address") ? &a->address : !strcmp(k, "fullname") ? &a->fullname : NULL;
    if (!strcmp(k, "kind")) { a->kind = !strcmp(v, "imap") ? DN_ACC_IMAP : !strcmp(v, "pop3") ? DN_ACC_POP3 : DN_ACC_LOCAL; return DN_OK; }
    if (dst) { char *d = dn_strdup(v); if (!d) return DN_ENOMEM; dn_free(*dst); *dst = d; return DN_OK; }
    return dn_kv_set(&a->kv, k, v);
  }
  if (!strcmp(type, "folder")) {
    DnFolder *f = (DnFolder *)obj;
    if (!strcmp(k, "account")) f->account = (u32)strtoul(v, &e, 10);
    else if (!strcmp(k, "parent")) f->parent = (u32)strtoul(v, &e, 10);
    else if (!strcmp(k, "kind")) f->kind = dn_folder_kind_id(v);
    else if (!strcmp(k, "flags")) f->fflags = (u32)strtoul(v, &e, 10);
    else if (!strcmp(k, "total")) f->total = (u32)strtoul(v, &e, 10);
    else if (!strcmp(k, "unread")) f->unread = (u32)strtoul(v, &e, 10);
    else if (!strcmp(k, "name")) { char *d = dn_strdup(v); if (!d) return DN_ENOMEM; dn_free(f->name); f->name = d; }
    else return dn_kv_set(&f->kv, k, v);
    return DN_OK;
  }
  if (!strcmp(type, "category")) {
    DnCategory *c = (DnCategory *)obj;
    if (!strcmp(k, "name")) { char *d = dn_strdup(v); if (!d) return DN_ENOMEM; dn_free(c->name); c->name = d; }
    else if (!strcmp(k, "color")) c->rgb = (u32)strtoul(v, &e, 16) & 0xFFFFFF;
    return DN_OK;
  }
  return dn_kv_set(&((DnSection *)obj)->kv, k, v);
}

/* "[type]" or "[type id]" (type: a-z 0-9 . -, at most 31): 1 with a type, 2 with an id too, as
   sscanf(l, "[%31[a-z0-9.-] %lu]") would give. By hand, because a range or a '-' in a %[...] set
   is the C library's choice: vbcc's ran its set on to the closing ']', so on the Amiga no section
   was ever read back. */
static int section_head(const char *l, char t[32], unsigned long *id)
{
  int n = 0;
  unsigned long v = 0;
  if (*l++ != '[') return 0;
  while (n < 31 && ((*l >= 'a' && *l <= 'z') || (*l >= '0' && *l <= '9') || *l == '.' || *l == '-')) t[n++] = *l++;
  t[n] = 0;
  if (!n) return 0;
  while (*l == ' ' || *l == '\t') l++;
  if (*l < '0' || *l > '9') return 1;
  while (*l >= '0' && *l <= '9') {
    if (v > (0xFFFFFFFFul - 9) / 10) return 1;     /* past any id a store hands out */
    v = v * 10 + (unsigned long)(*l++ - '0');
  }
  *id = v;
  return 2;
}

static int read_store(DnStore *s, const char *text)
{
  const char *p = text;
  char type[32] = "";
  void *obj = NULL;
  int r = DN_OK;
  while (*p && r == DN_OK) {
    const char *e = strchr(p, '\n');
    size_t len = e ? (size_t)(e - p) : strlen(p);
    char *line = dn_strndup(p, len), *l;
    if (!line) return DN_ENOMEM;
    if (len && line[len - 1] == '\r') line[len - 1] = 0;
    l = line;
    if (l[0] == '#' || !l[0]) { /* a note or nothing */ }
    else if (l[0] == '[') {
      char t[32];
      unsigned long id = 0;
      int k = section_head(l, t, &id);
      obj = NULL;
      type[0] = 0;
      if (k >= 1) {
        strcpy(type, t);
        if (!strcmp(t, "store")) obj = s;
        else if (k < 2) type[0] = 0;
        else if (!strcmp(t, "account")) {
          DnAccount *a = new_account();
          if (!a || push_ptr((void ***)&s->acc, &s->nacc, a)) { free_account(a); r = DN_ENOMEM; }
          else { a->id = (u32)id; obj = a; }
        } else if (!strcmp(t, "folder")) {
          DnFolder *f = new_folder();
          if (!f || push_ptr((void ***)&s->fold, &s->nfold, f)) { free_folder(s, f); r = DN_ENOMEM; }
          else { f->id = (u32)id; obj = f; }
        } else if (!strcmp(t, "category")) {
          if (id < DN_MAX_CATS) obj = &s->cat[id];
        } else {
          DnSection *sec = dn_section_add(s, t, (u32)id);
          if (!sec) r = DN_ENOMEM;
          obj = sec;
        }
      }
    } else if (obj) {
      char *eq = strchr(l, '=');
      if (eq) {
        char *v;
        *eq = 0;
        if (!(v = unescape_value(eq + 1))) r = DN_ENOMEM;
        else { r = set_field(s, type, obj, l, v); dn_free(v); }
      }
    }
    dn_free(line);
    p = e ? e + 1 : p + len;
  }
  return r;
}

static void free_store(DnStore *s)
{
  int i;
  for (i = 0; i < s->nacc; i++) free_account(s->acc[i]);
  for (i = 0; i < s->nfold; i++) free_folder(s, s->fold[i]);
  for (i = 0; i < DN_MAX_CATS; i++) dn_free(s->cat[i].name);
  for (i = 0; i < s->nsec; i++) { dn_free(s->sec[i].type); dn_kv_free(&s->sec[i].kv); }
  dn_free(s->sec);
  dn_free(s->acc);
  dn_free(s->fold);
  dn_kv_free(&s->kv);
  dn_free(s->dir);
  dn_free(s);
}

int dn_store_open(const char *dir, DnStore **out)
{
  DnStore *s;
  char *path, *text = NULL;
  size_t n;
  int r, i;
  static const struct { const char *n; u32 rgb; } cats[] = {
    { "Blue category", 0x0078D4 }, { "Green category", 0x10893E }, { "Orange category", 0xF7630C },
    { "Purple category", 0x8764B8 }, { "Red category", 0xE81123 }, { "Yellow category", 0xFFB900 }
  };
  *out = NULL;
  if (!(s = (DnStore *)dn_calloc(1, sizeof *s))) return DN_ENOMEM;
  if (!(s->dir = dn_strdup(dir))) { dn_free(s); return DN_ENOMEM; }
  s->next_account = s->next_folder = 1;
  /* store.txt, or what a crash while writing it left */
  {
    static const char *const names[3] = { "store.txt", "store.new", "store.old" };
    r = DN_ENOTFOUND;
    for (i = 0; i < 3 && r == DN_ENOTFOUND; i++) {
      if (!(path = dn_store_path(s, names[i]))) { free_store(s); return DN_ENOMEM; }
      r = read_file(path, &text, &n);
      dn_free(path);
    }
  }
  if (r == DN_OK) {
    r = read_store(s, text);
    dn_free(text);
    if (r) { free_store(s); return r; }
    /* ids handed out next are past every one in use */
    for (i = 0; i < s->nacc; i++) if (s->acc[i]->id >= s->next_account) s->next_account = s->acc[i]->id + 1;
    for (i = 0; i < s->nfold; i++) if (s->fold[i]->id >= s->next_folder) s->next_folder = s->fold[i]->id + 1;
  } else if (r == DN_ENOTFOUND) {
    for (i = 0; i < 6; i++) {
      if (!(s->cat[i].name = dn_strdup(cats[i].n))) { free_store(s); return DN_ENOMEM; }
      s->cat[i].rgb = cats[i].rgb;
    }
    s->dirty = 1;
    if ((r = write_store(s))) { free_store(s); return r; }
  } else { free_store(s); return r; }
  *out = s;
  return DN_OK;
}

void dn_store_close(DnStore *s)
{
  if (!s) return;
  dn_store_save(s);
  free_store(s);
}

int dn_store_folder_count(const DnStore *s) { return s ? s->nfold : 0; }

/* ---- sections */
DnSection *dn_section_get(DnStore *s, const char *type, u32 id)
{
  int i;
  for (i = 0; i < s->nsec; i++) if (s->sec[i].id == id && !strcmp(s->sec[i].type, type)) return &s->sec[i];
  return NULL;
}
DnSection *dn_section_add(DnStore *s, const char *type, u32 id)
{
  DnSection *ns;
  char *t;
  int i;
  if (!id) {
    id = 1;
    for (i = 0; i < s->nsec; i++) if (!strcmp(s->sec[i].type, type) && s->sec[i].id >= id) id = s->sec[i].id + 1;
  } else if ((ns = dn_section_get(s, type, id))) return ns;
  if (!(t = dn_strdup(type))) return NULL;
  if (!(ns = (DnSection *)dn_realloc(s->sec, (size_t)(s->nsec + 1) * sizeof *ns))) { dn_free(t); return NULL; }
  s->sec = ns;
  ns = &s->sec[s->nsec++];
  memset(ns, 0, sizeof *ns);
  ns->type = t;
  ns->id = id;
  s->dirty = 1;
  return ns;
}
int dn_section_remove(DnStore *s, const char *type, u32 id)
{
  int i;
  for (i = 0; i < s->nsec; i++)
    if (s->sec[i].id == id && !strcmp(s->sec[i].type, type)) {
      dn_free(s->sec[i].type);
      dn_kv_free(&s->sec[i].kv);
      memmove(s->sec + i, s->sec + i + 1, (size_t)(s->nsec - i - 1) * sizeof *s->sec);
      s->nsec--;
      s->dirty = 1;
      return DN_OK;
    }
  return DN_ENOTFOUND;
}
void dn_sections_clear(DnStore *s, const char *type)
{
  int i;
  for (i = s->nsec - 1; i >= 0; i--) if (!strcmp(s->sec[i].type, type)) dn_section_remove(s, type, s->sec[i].id);
}

/* ---- accounts */
DnAccount *dn_account_get(const DnStore *s, u32 id)
{
  int i;
  for (i = 0; i < s->nacc; i++) if (s->acc[i]->id == id) return s->acc[i];
  return NULL;
}

DnAccount *dn_account_add(DnStore *s, int kind, const char *name, const char *address)
{
  DnAccount *a = new_account();
  static const int std[] = { FK_INBOX, FK_DRAFTS, FK_SENT, FK_DELETED, FK_JUNK, FK_ARCHIVE, FK_OUTBOX };
  int i;
  if (!a) return NULL;
  dn_free(a->name); dn_free(a->address);
  a->name = dn_strdup(name ? name : "");
  a->address = dn_strdup(address ? address : "");
  if (!a->name || !a->address || push_ptr((void ***)&s->acc, &s->nacc, a)) { free_account(a); return NULL; }
  a->id = s->next_account++;
  a->kind = kind;
  for (i = 0; i < 7; i++)
    if (!dn_folder_add(s, a->id, 0, dn_folder_kind_title(std[i]), std[i])) { dn_account_remove(s, a->id); return NULL; }
  s->dirty = 1;
  return a;
}

int dn_account_remove(DnStore *s, u32 id)
{
  int i;
  for (i = s->nfold - 1; i >= 0; i--)
    if (i < s->nfold && s->fold[i]->account == id && s->fold[i]->parent == 0) dn_folder_delete(s, s->fold[i]);
  for (i = s->nfold - 1; i >= 0; i--) if (s->fold[i]->account == id) dn_folder_delete(s, s->fold[i]);
  for (i = 0; i < s->nacc; i++)
    if (s->acc[i]->id == id) {
      free_account(s->acc[i]);
      memmove(s->acc + i, s->acc + i + 1, (size_t)(s->nacc - i - 1) * sizeof *s->acc);
      s->nacc--;
      s->dirty = 1;
      return DN_OK;
    }
  return DN_ENOTFOUND;
}

/* ---- folders */
DnFolder *dn_folder_get(const DnStore *s, u32 id)
{
  int i;
  for (i = 0; i < s->nfold; i++) if (s->fold[i]->id == id) return s->fold[i];
  return NULL;
}
DnFolder *dn_folder_of_kind(const DnStore *s, u32 account, int kind)
{
  int i;
  for (i = 0; i < s->nfold; i++) if (s->fold[i]->account == account && s->fold[i]->kind == kind) return s->fold[i];
  return NULL;
}
DnFolder *dn_folder_find(const DnStore *s, u32 account, u32 parent, const char *name)
{
  int i;
  for (i = 0; i < s->nfold; i++)
    if (s->fold[i]->account == account && s->fold[i]->parent == parent && !strcmp(s->fold[i]->name, name)) return s->fold[i];
  return NULL;
}
DnFolder *dn_folder_add(DnStore *s, u32 account, u32 parent, const char *name, int kind)
{
  DnFolder *f = new_folder();
  if (!f) return NULL;
  dn_free(f->name);
  if (!(f->name = dn_strdup(name ? name : "")) || push_ptr((void ***)&s->fold, &s->nfold, f)) { free_folder(s, f); return NULL; }
  f->id = s->next_folder++;
  f->account = account;
  f->parent = parent;
  f->kind = kind;
  f->nextid = 1;
  s->dirty = 1;
  return f;
}
int dn_folder_rename(DnStore *s, DnFolder *f, const char *name)
{
  char *d = dn_strdup(name);
  if (!d) return DN_ENOMEM;
  dn_free(f->name);
  f->name = d;
  s->dirty = 1;
  return DN_OK;
}
static int inside(const DnStore *s, u32 id, u32 ancestor)
{
  int guard = 0;
  while (id && guard++ < 1000) {
    DnFolder *f;
    if (id == ancestor) return 1;
    if (!(f = dn_folder_get(s, id))) return 0;
    id = f->parent;
  }
  return 0;
}
int dn_folder_move(DnStore *s, DnFolder *f, u32 parent)
{
  if (parent && (inside(s, parent, f->id) || !dn_folder_get(s, parent))) return DN_EINVAL;
  f->parent = parent;
  s->dirty = 1;
  return DN_OK;
}
int dn_folder_delete(DnStore *s, DnFolder *f)
{
  int i;
  u32 id = f->id;
  char *p;
  /* its subfolders first */
  for (i = s->nfold - 1; i >= 0; i--) if (i < s->nfold && s->fold[i]->parent == id) dn_folder_delete(s, s->fold[i]);
  for (i = 0; i < s->nfold; i++) if (s->fold[i] == f) break;
  if (i == s->nfold) return DN_ENOTFOUND;
  if ((p = fpath(s, f, "mbx"))) { remove(p); dn_free(p); }
  if ((p = fpath(s, f, "idx"))) { remove(p); dn_free(p); }
  free_folder(s, f);
  memmove(s->fold + i, s->fold + i + 1, (size_t)(s->nfold - i - 1) * sizeof *s->fold);
  s->nfold--;
  s->dirty = 1;
  return DN_OK;
}

/* ---- index records */
static size_t build_record(u8 *rec, const DnMsg *m, const char *const str[NSTR])
{
  static const size_t cap[NSTR] = { 200, 320, 255, 400, DN_PREVIEW_MAX, 200 };
  size_t pos = R_STR;
  int k;
  memset(rec, 0, R_STR);
  dn_put16(rec + 2, 1);
  dn_put32(rec + R_ID, m->id);
  dn_put32(rec + R_FLAGS, m->flags);
  dn_put32(rec + R_CATS, m->cats);
  dn_put32(rec + R_DUE, m->due);
  dn_put32(rec + R_SNOOZE, m->snooze);
  dn_put32(rec + R_UID, m->uid);
  dn_put32(rec + R_DATE, m->date);
  dn_put32(rec + R_RECV, m->received);
  dn_put32(rec + R_OFF, m->off);
  dn_put32(rec + R_LEN, m->len);
  dn_put32(rec + R_MSGID, m->msgid.a); dn_put32(rec + R_MSGID + 4, m->msgid.b);
  dn_put32(rec + R_PARENT, m->parent.a); dn_put32(rec + R_PARENT + 4, m->parent.b);
  dn_put32(rec + R_ROOT, m->root.a); dn_put32(rec + R_ROOT + 4, m->root.b);
  for (k = 0; k < NSTR; k++) {
    const char *t = str[k] ? str[k] : "";
    size_t l = dn_utf8_cut(t, strlen(t), cap[k]);
    memcpy(rec + pos, t, l);
    pos += l;
    rec[pos++] = 0;
  }
  while (pos & 3) rec[pos++] = 0;
  dn_put16(rec, (u16)pos);
  return pos;
}
#define REC_MAX (R_STR + 200 + 320 + 255 + 400 + DN_PREVIEW_MAX + 200 + NSTR + 4)

/* a record read back: DN_OK, or DN_EFORMAT if it is damaged; strings point into rec */
static int parse_record(const u8 *rec, size_t avail, DnMsg *m, size_t *len)
{
  size_t rl, pos;
  int k;
  const char **dst[NSTR];
  if (avail < R_STR + NSTR) return DN_EFORMAT;
  rl = dn_get16(rec);
  if (rl < R_STR + NSTR || rl > avail || (rl & 3) || dn_get16(rec + 2) != 1) return DN_EFORMAT;
  memset(m, 0, sizeof *m);
  m->id = dn_get32(rec + R_ID);
  m->flags = dn_get32(rec + R_FLAGS);
  m->cats = dn_get32(rec + R_CATS);
  m->due = dn_get32(rec + R_DUE);
  m->snooze = dn_get32(rec + R_SNOOZE);
  m->uid = dn_get32(rec + R_UID);
  m->date = dn_get32(rec + R_DATE);
  m->received = dn_get32(rec + R_RECV);
  m->off = dn_get32(rec + R_OFF);
  m->len = dn_get32(rec + R_LEN);
  m->msgid.a = dn_get32(rec + R_MSGID); m->msgid.b = dn_get32(rec + R_MSGID + 4);
  m->parent.a = dn_get32(rec + R_PARENT); m->parent.b = dn_get32(rec + R_PARENT + 4);
  m->root.a = dn_get32(rec + R_ROOT); m->root.b = dn_get32(rec + R_ROOT + 4);
  dst[0] = &m->from_name; dst[1] = &m->from_addr; dst[2] = &m->rcpt; dst[3] = &m->subject; dst[4] = &m->preview; dst[5] = &m->srvid;
  pos = R_STR;
  for (k = 0; k < NSTR; k++) {
    const u8 *z = (const u8 *)memchr(rec + pos, 0, rl - pos);
    if (!z) return DN_EFORMAT;
    *dst[k] = (const char *)rec + pos;
    pos = (size_t)(z - rec) + 1;
  }
  *len = rl;
  return DN_OK;
}

static int push_msg(DnFolder *f, const DnMsg *m)
{
  if (f->nmsg == f->cap) {
    int cap = f->cap ? f->cap * 2 : 64;
    DnMsg *n = (DnMsg *)dn_realloc(f->msg, (size_t)cap * sizeof *n);
    if (!n) return DN_ENOMEM;
    f->msg = n;
    f->cap = cap;
  }
  f->msg[f->nmsg++] = *m;
  if (m->id >= f->nextid) f->nextid = m->id + 1;
  return DN_OK;
}

static void count(DnFolder *f)
{
  int i;
  f->total = (u32)f->nmsg;
  f->unread = 0;
  for (i = 0; i < f->nmsg; i++) if (!(f->msg[i].flags & MF_READ)) f->unread++;
}

/* the strings of a summary into the folder's arena, for a DnMsg */
static int msg_strings(DnFolder *f, DnMsg *m, const char *const str[NSTR])
{
  const char **dst[NSTR];
  int k;
  dst[0] = &m->from_name; dst[1] = &m->from_addr; dst[2] = &m->rcpt; dst[3] = &m->subject; dst[4] = &m->preview; dst[5] = &m->srvid;
  for (k = 0; k < NSTR; k++) if (!(*dst[k] = arena_str(&f->arena, str[k] ? str[k] : ""))) return DN_ENOMEM;
  return DN_OK;
}

static int write_index_header(const char *path)
{
  u8 h[IDX_HEAD];
  FILE *fp = fopen(path, "wb");
  memset(h, 0, sizeof h);
  memcpy(h, "DnI1", 4);
  dn_put32(h + 4, DN_STORE_VERSION);
  if (!fp) return DN_EIO;
  if (fwrite(h, 1, sizeof h, fp) != sizeof h) { fclose(fp); return DN_EIO; }
  return fclose(fp) ? DN_EIO : DN_OK;
}

/* the whole index written again from memory (to .idx.new, then put in place) */
static int rewrite_index(DnStore *s, DnFolder *f)
{
  char *path = fpath(s, f, "idx"), *tmp = fpath(s, f, "idx.new");
  FILE *fp = NULL;
  u8 h[IDX_HEAD], *rec = NULL;
  u32 pos = IDX_HEAD;
  int i, r = DN_OK;
  if (!path || !tmp || !(rec = (u8 *)dn_alloc(REC_MAX))) { r = DN_ENOMEM; goto done; }
  if (!(fp = fopen(tmp, "wb"))) { r = DN_EIO; goto done; }
  memset(h, 0, sizeof h);
  memcpy(h, "DnI1", 4);
  dn_put32(h + 4, DN_STORE_VERSION);
  fwrite(h, 1, sizeof h, fp);
  for (i = 0; i < f->nmsg; i++) {
    const char *str[NSTR];
    size_t l;
    DnMsg *m = &f->msg[i];
    str[0] = m->from_name; str[1] = m->from_addr; str[2] = m->rcpt; str[3] = m->subject; str[4] = m->preview; str[5] = m->srvid;
    l = build_record(rec, m, str);
    if (fwrite(rec, 1, l, fp) != l) { r = DN_EIO; break; }
    m->rec = pos;
    pos += (u32)l;
  }
  if (fclose(fp)) r = DN_EIO;
  fp = NULL;
  if (r == DN_OK) r = replace_file(tmp, path);
  if (r == DN_OK) f->idxsize = pos;
done:
  if (fp) fclose(fp);
  dn_free(rec); dn_free(path); dn_free(tmp);
  return r;
}

/* a message (raw) put in the folder's files and its list: tmpl gives the marks it keeps */
static int add_raw(DnStore *s, DnFolder *f, const char *raw, size_t n, const DnMsg *tmpl, u32 *id)
{
  DnSummary sm;
  DnMsg m;
  u8 dh[DAT_HEAD], *rec;
  char *dpath, *ipath;
  const char *str[NSTR];
  size_t rl;
  u32 at, rat;
  int r;
  if (n > 0x7FFFFFF0u - DAT_HEAD) return DN_ELIMIT;
  if ((r = dn_folder_load(s, f))) return r;
  if ((r = dn_summarize(raw, n, &sm))) return r;
  memset(&m, 0, sizeof m);
  m.id = f->nextid;
  m.flags = (tmpl->flags & ~(u32)(MF_GONE | MF_ATTACH | MF_HTML | MF_SIGNED | MF_ENCRYPTED | MF_RECEIPT)) |
            (sm.flags & (MF_ATTACH | MF_HTML | MF_SIGNED | MF_ENCRYPTED | MF_RECEIPT));
  /* importance: the message's own unless the template sets one */
  if (!(tmpl->flags & MF_IMP_MASK)) m.flags |= sm.flags & MF_IMP_MASK;
  m.cats = tmpl->cats;
  m.due = tmpl->due;
  m.snooze = tmpl->snooze;
  m.uid = tmpl->uid;
  m.received = tmpl->received;
  m.date = sm.date ? sm.date : m.received;
  m.len = (u32)n;
  m.msgid = sm.id;
  m.parent = sm.parent;
  m.root = sm.root;
  str[0] = sm.from_name; str[1] = sm.from_addr; str[2] = sm.rcpt; str[3] = sm.subject; str[4] = sm.preview;
  str[5] = tmpl->srvid ? tmpl->srvid : "";
  dpath = fpath(s, f, "mbx");
  ipath = fpath(s, f, "idx");
  rec = (u8 *)dn_alloc(REC_MAX);
  if (!dpath || !ipath || !rec) { r = DN_ENOMEM; goto done; }
  memcpy(dh, "DnM1", 4);
  dn_put32(dh + 4, (u32)n);
  dn_put32(dh + 8, m.id);
  dn_put32(dh + 12, m.flags);
  dn_put32(dh + 16, m.received);
  /* the data first: a crash before the index is written is repaired at the next load */
  if ((r = append_file(dpath, dh, DAT_HEAD, raw, n, &at))) goto done;
  m.off = at + DAT_HEAD;
  f->datasize = at + DAT_HEAD + (u32)n;
  if (f->idxsize < IDX_HEAD) { if ((r = write_index_header(ipath))) goto done; f->idxsize = IDX_HEAD; }
  rl = build_record(rec, &m, str);
  if ((r = append_file(ipath, rec, rl, NULL, 0, &rat))) goto done;
  m.rec = rat;
  f->idxsize = rat + (u32)rl;
  if ((r = msg_strings(f, &m, str)) || (r = push_msg(f, &m))) goto done;
  f->total++;
  if (!(m.flags & MF_READ)) f->unread++;
  s->dirty = 1;
  if (id) *id = m.id;
done:
  dn_summary_free(&sm);
  dn_free(rec); dn_free(dpath); dn_free(ipath);
  return r;
}

int dn_msg_add_ex(DnStore *s, DnFolder *f, const char *raw, size_t n, const DnMsg *tmpl, u32 *id) { return add_raw(s, f, raw, n, tmpl, id); }

int dn_msg_add(DnStore *s, DnFolder *f, const char *raw, size_t n, u32 flags, DnTime received, u32 *id)
{
  DnMsg t;
  memset(&t, 0, sizeof t);
  t.flags = flags;
  t.received = received;
  return add_raw(s, f, raw, n, &t, id);
}

/* data file records from offset at on (messages the index hasn't got): indexed now */
static int recover_tail(DnStore *s, DnFolder *f, u32 at)
{
  char *dpath = fpath(s, f, "mbx");
  FILE *fp;
  int r = DN_OK;
  if (!dpath) return DN_ENOMEM;
  fp = fopen(dpath, "rb");
  dn_free(dpath);
  if (!fp) return DN_OK;
  while (at + DAT_HEAD <= f->datasize && r == DN_OK) {
    u8 dh[DAT_HEAD];
    u32 len;
    char *raw;
    DnMsg t;
    if (fseek(fp, (long)at, SEEK_SET) || fread(dh, 1, DAT_HEAD, fp) != DAT_HEAD || memcmp(dh, "DnM1", 4)) break;
    len = dn_get32(dh + 4);
    if (len > f->datasize - at - DAT_HEAD) break;     /* cut short: the crash came while writing it */
    if (!(raw = (char *)dn_alloc(len + 1))) { r = DN_ENOMEM; break; }
    if (len && fread(raw, 1, len, fp) != len) { dn_free(raw); break; }
    memset(&t, 0, sizeof t);
    t.flags = dn_get32(dh + 12) & ~(u32)MF_GONE;
    t.received = dn_get32(dh + 16);
    {
      /* indexed where it is: a record pointing at these bytes, not a copy */
      DnSummary sm;
      DnMsg m;
      const char *str[NSTR];
      u8 *rec = (u8 *)dn_alloc(REC_MAX);
      char *ipath = fpath(s, f, "idx");
      size_t rl;
      u32 rat;
      if (!rec || !ipath || (r = dn_summarize(raw, len, &sm))) { dn_free(rec); dn_free(ipath); dn_free(raw); if (!r) r = DN_ENOMEM; break; }
      memset(&m, 0, sizeof m);
      m.id = dn_get32(dh + 8);
      if (m.id < f->nextid) m.id = f->nextid;
      m.flags = t.flags | (sm.flags & (MF_ATTACH | MF_HTML | MF_SIGNED | MF_ENCRYPTED | MF_RECEIPT));
      if (!(t.flags & MF_IMP_MASK)) m.flags |= sm.flags & MF_IMP_MASK;
      m.received = t.received;
      m.date = sm.date ? sm.date : t.received;
      m.off = at + DAT_HEAD;
      m.len = len;
      m.msgid = sm.id; m.parent = sm.parent; m.root = sm.root;
      str[0] = sm.from_name; str[1] = sm.from_addr; str[2] = sm.rcpt; str[3] = sm.subject; str[4] = sm.preview; str[5] = "";
      if (f->idxsize < IDX_HEAD) { r = write_index_header(ipath); f->idxsize = IDX_HEAD; }
      rl = build_record(rec, &m, str);
      if (r == DN_OK) r = append_file(ipath, rec, rl, NULL, 0, &rat);
      if (r == DN_OK) { m.rec = rat; f->idxsize = rat + (u32)rl; r = msg_strings(f, &m, str); }
      if (r == DN_OK) r = push_msg(f, &m);
      dn_summary_free(&sm);
      dn_free(rec);
      dn_free(ipath);
    }
    dn_free(raw);
    at += DAT_HEAD + len;
  }
  fclose(fp);
  return r;
}

int dn_folder_load(DnStore *s, DnFolder *f)
{
  char *ipath, *dpath;
  size_t n = 0, pos;
  long ds;
  u32 maxend = 0;
  int r, damaged = 0;
  if (f->loaded) return DN_OK;
  ipath = fpath(s, f, "idx");
  dpath = fpath(s, f, "mbx");
  if (!ipath || !dpath) { dn_free(ipath); dn_free(dpath); return DN_ENOMEM; }
  /* what a crash while compacting may have left */
  if (file_size(dpath) < 0) {
    char *t = fpath(s, f, "mbx.new");
    if (t && file_size(t) >= 0) rename(t, dpath);
    dn_free(t);
  }
  if (file_size(ipath) < 0) {
    char *t = fpath(s, f, "idx.new");
    if (t && file_size(t) >= 0) rename(t, ipath);
    dn_free(t);
  }
  ds = file_size(dpath);
  f->datasize = ds < 0 ? 0 : (u32)ds;
  f->nmsg = 0;
  f->nextid = 1;
  f->garbage = 0;
  r = read_file(ipath, &f->block, &n);
  if (r == DN_ENOTFOUND) { r = DN_OK; n = 0; f->block = NULL; damaged = ds > 0; }
  if (r) goto done;
  f->loaded = 1;
  if (n && (n < IDX_HEAD || memcmp(f->block, "DnI1", 4))) { damaged = 1; n = 0; }
  f->idxsize = (u32)(n >= IDX_HEAD ? n : 0);
  for (pos = IDX_HEAD; n && pos < n; ) {
    DnMsg m;
    size_t rl;
    if (parse_record((const u8 *)f->block + pos, n - pos, &m, &rl)) { damaged = 1; break; }
    m.rec = (u32)pos;
    pos += rl;
    if (m.off >= DAT_HEAD && m.off + m.len >= m.off && m.off + m.len > maxend) maxend = m.off + m.len;
    if (m.flags & MF_GONE) { f->garbage += m.len + DAT_HEAD; if (m.id >= f->nextid) f->nextid = m.id + 1; continue; }
    if (m.off < DAT_HEAD || m.off + m.len < m.off || m.off + m.len > f->datasize) { damaged = 1; continue; }
    if (f->nmsg && m.id <= f->msg[f->nmsg - 1].id) { damaged = 1; continue; }   /* ids must increase */
    if ((r = push_msg(f, &m))) goto done;
  }
  if (damaged && n < IDX_HEAD) {
    /* no index worth reading: made again from the data file */
    f->idxsize = 0;
    maxend = 0;
    {
      char *t = fpath(s, f, "idx");
      if (t) remove(t);
      dn_free(t);
    }
    if ((r = recover_tail(s, f, 0))) goto done;
    damaged = 0;
  } else if (f->datasize > maxend) {
    if ((r = recover_tail(s, f, maxend ? maxend : 0))) goto done;
  }
  if (damaged) r = rewrite_index(s, f);
  count(f);
  s->dirty = 1;
done:
  if (r) dn_folder_unload(s, f);
  dn_free(ipath);
  dn_free(dpath);
  return r;
}

void dn_folder_unload(DnStore *s, DnFolder *f)
{
  dn_free(f->msg);
  dn_free(f->block);
  arena_free(f->arena);
  f->msg = NULL;
  f->block = NULL;
  f->arena = NULL;
  f->nmsg = f->cap = 0;
  f->loaded = 0;
}

int dn_folder_rebuild(DnStore *s, DnFolder *f)
{
  char *ipath = fpath(s, f, "idx");
  int r;
  if (!ipath) return DN_ENOMEM;
  dn_folder_unload(s, f);
  remove(ipath);
  dn_free(ipath);
  f->idxsize = 0;
  r = dn_folder_load(s, f);
  return r;
}

DnMsg *dn_msg_get(DnFolder *f, u32 id)
{
  int lo = 0, hi = f->nmsg;
  while (lo < hi) {
    int mid = (lo + hi) / 2;
    if (f->msg[mid].id == id) return &f->msg[mid];
    if (f->msg[mid].id < id) lo = mid + 1; else hi = mid;
  }
  return NULL;
}

static DnMsg *loaded_msg(DnStore *s, DnFolder *f, u32 id, int *r)
{
  DnMsg *m;
  if ((*r = dn_folder_load(s, f))) return NULL;
  if (!(m = dn_msg_get(f, id))) *r = DN_ENOTFOUND;
  return m;
}

int dn_msg_read(DnStore *s, DnFolder *f, u32 id, DnBuf *raw)
{
  DnMsg *m;
  char *dpath;
  FILE *fp;
  int r;
  if (!(m = loaded_msg(s, f, id, &r))) return r;
  if (!(dpath = fpath(s, f, "mbx"))) return DN_ENOMEM;
  fp = fopen(dpath, "rb");
  dn_free(dpath);
  if (!fp) return DN_EIO;
  if (dn_buf_reserve(raw, m->len)) { fclose(fp); return DN_ENOMEM; }
  if (fseek(fp, (long)m->off, SEEK_SET) || (m->len && fread(raw->p + raw->n, 1, m->len, fp) != m->len)) { fclose(fp); return DN_EIO; }
  fclose(fp);
  raw->n += m->len;
  raw->p[raw->n] = 0;
  return DN_OK;
}

static int write_field(DnStore *s, DnFolder *f, DnMsg *m, int field, u32 v)
{
  char *ipath = fpath(s, f, "idx");
  u8 b[4];
  int r;
  if (!ipath) return DN_ENOMEM;
  dn_put32(b, v);
  r = write_at(ipath, m->rec + (u32)field, b, 4);
  dn_free(ipath);
  return r;
}

int dn_msg_set_flags(DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear)
{
  DnMsg *m;
  u32 nf;
  int r;
  if (!(m = loaded_msg(s, f, id, &r))) return r;
  set &= ~(u32)MF_GONE;
  clear &= ~(u32)MF_GONE;
  nf = (m->flags & ~clear) | set;
  if (nf == m->flags) return DN_OK;
  if ((r = write_field(s, f, m, R_FLAGS, nf))) return r;
  if ((m->flags ^ nf) & MF_READ) { if (nf & MF_READ) f->unread--; else f->unread++; s->dirty = 1; }
  m->flags = nf;
  return DN_OK;
}
int dn_msg_set_importance(DnStore *s, DnFolder *f, u32 id, int imp)
{
  return dn_msg_set_flags(s, f, id, ((u32)imp & 3) << MF_IMP_SHIFT, MF_IMP_MASK & ~(((u32)imp & 3) << MF_IMP_SHIFT));
}
static int set_u32(DnStore *s, DnFolder *f, u32 id, int field, u32 v)
{
  DnMsg *m;
  int r;
  u32 *dst;
  if (!(m = loaded_msg(s, f, id, &r))) return r;
  dst = field == R_CATS ? &m->cats : field == R_DUE ? &m->due : field == R_SNOOZE ? &m->snooze : &m->uid;
  if (*dst == v) return DN_OK;
  if ((r = write_field(s, f, m, field, v))) return r;
  *dst = v;
  return DN_OK;
}
int dn_msg_set_cats(DnStore *s, DnFolder *f, u32 id, u32 cats) { return set_u32(s, f, id, R_CATS, cats); }
int dn_msg_set_due(DnStore *s, DnFolder *f, u32 id, DnTime due) { return set_u32(s, f, id, R_DUE, due); }
int dn_msg_set_snooze(DnStore *s, DnFolder *f, u32 id, DnTime t) { return set_u32(s, f, id, R_SNOOZE, t); }
int dn_msg_set_uid(DnStore *s, DnFolder *f, u32 id, u32 uid) { return set_u32(s, f, id, R_UID, uid); }

int dn_msg_delete(DnStore *s, DnFolder *f, u32 id)
{
  DnMsg *m;
  int r;
  if (!(m = loaded_msg(s, f, id, &r))) return r;
  if ((r = write_field(s, f, m, R_FLAGS, m->flags | MF_GONE))) return r;
  f->garbage += m->len + DAT_HEAD;
  f->total--;
  if (!(m->flags & MF_READ)) f->unread--;
  memmove(m, m + 1, (size_t)(f->msg + f->nmsg - (m + 1)) * sizeof *m);
  f->nmsg--;
  s->dirty = 1;
  return DN_OK;
}

static int copy_msg(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid)
{
  DnMsg *m, t;
  DnBuf raw;
  int r;
  if (!(m = loaded_msg(s, from, id, &r))) return r;
  if ((r = dn_folder_load(s, to))) return r;
  m = dn_msg_get(from, id);
  t = *m;
  t.uid = 0;              /* a server id belongs to the folder it was in */
  t.srvid = "";
  dn_buf_init(&raw);
  if ((r = dn_msg_read(s, from, id, &raw))) { dn_buf_free(&raw); return r; }
  r = add_raw(s, to, raw.p, raw.n, &t, newid);
  dn_buf_free(&raw);
  return r;
}
int dn_msg_copy(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid) { return copy_msg(s, from, id, to, newid); }
int dn_msg_move(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid)
{
  int r;
  if (from == to) { if (newid) *newid = id; return DN_OK; }
  if ((r = copy_msg(s, from, id, to, newid))) return r;
  return dn_msg_delete(s, from, id);
}
int dn_msg_replace(DnStore *s, DnFolder *f, u32 id, const char *raw, size_t n, u32 *newid)
{
  DnMsg *m, t;
  int r;
  if (!(m = loaded_msg(s, f, id, &r))) return r;
  t = *m;
  t.flags &= ~(u32)(MF_PARTIAL | MF_IMP_MASK);
  t.flags |= m->flags & MF_IMP_MASK;
  if ((r = add_raw(s, f, raw, n, &t, newid))) return r;
  return dn_msg_delete(s, f, id);
}

int dn_folder_compact(DnStore *s, DnFolder *f)
{
  char *dpath, *ipath, *dtmp, *itmp;
  FILE *in = NULL, *dout = NULL, *iout = NULL;
  u8 dh[DAT_HEAD], ih[IDX_HEAD], *rec = NULL;
  char *buf = NULL;
  size_t bufcap = 0;
  u32 dpos = 0, ipos = IDX_HEAD;
  u32 *noff = NULL, *nrec = NULL;
  int i, r;
  if ((r = dn_folder_load(s, f))) return r;
  dpath = fpath(s, f, "mbx"); ipath = fpath(s, f, "idx"); dtmp = fpath(s, f, "mbx.new"); itmp = fpath(s, f, "idx.new");
  rec = (u8 *)dn_alloc(REC_MAX);
  noff = (u32 *)dn_alloc((size_t)(f->nmsg + 1) * sizeof *noff);
  nrec = (u32 *)dn_alloc((size_t)(f->nmsg + 1) * sizeof *nrec);
  if (!dpath || !ipath || !dtmp || !itmp || !rec || !noff || !nrec) { r = DN_ENOMEM; goto done; }
  in = fopen(dpath, "rb");
  dout = fopen(dtmp, "wb");
  iout = fopen(itmp, "wb");
  if ((!in && f->nmsg) || !dout || !iout) { r = DN_EIO; goto done; }
  memset(ih, 0, sizeof ih);
  memcpy(ih, "DnI1", 4);
  dn_put32(ih + 4, DN_STORE_VERSION);
  if (fwrite(ih, 1, IDX_HEAD, iout) != IDX_HEAD) { r = DN_EIO; goto done; }
  for (i = 0; i < f->nmsg && r == DN_OK; i++) {
    DnMsg m = f->msg[i];
    const char *str[NSTR];
    size_t rl;
    if (m.len + 1 > bufcap) {
      char *nb = (char *)dn_realloc(buf, m.len + 1);
      if (!nb) { r = DN_ENOMEM; break; }
      buf = nb;
      bufcap = m.len + 1;
    }
    if (fseek(in, (long)m.off, SEEK_SET) || (m.len && fread(buf, 1, m.len, in) != m.len)) { r = DN_EIO; break; }
    memcpy(dh, "DnM1", 4);
    dn_put32(dh + 4, m.len);
    dn_put32(dh + 8, m.id);
    dn_put32(dh + 12, m.flags);       /* the marks as they are now: a rebuilt index keeps them */
    dn_put32(dh + 16, m.received);
    if (fwrite(dh, 1, DAT_HEAD, dout) != DAT_HEAD || (m.len && fwrite(buf, 1, m.len, dout) != m.len)) { r = DN_EIO; break; }
    m.off = dpos + DAT_HEAD;
    noff[i] = m.off;
    dpos += DAT_HEAD + m.len;
    str[0] = m.from_name; str[1] = m.from_addr; str[2] = m.rcpt; str[3] = m.subject; str[4] = m.preview; str[5] = m.srvid;
    rl = build_record(rec, &m, str);
    if (fwrite(rec, 1, rl, iout) != rl) { r = DN_EIO; break; }
    nrec[i] = ipos;
    ipos += (u32)rl;
  }
  if (in) { fclose(in); in = NULL; }
  if (fclose(dout)) r = r ? r : DN_EIO;
  dout = NULL;
  if (fclose(iout)) r = r ? r : DN_EIO;
  iout = NULL;
  if (r) { remove(dtmp); remove(itmp); goto done; }
  /* the index goes first: without one the data file is indexed again, marks and all */
  remove(ipath);
  if ((r = replace_file(dtmp, dpath)) || (r = replace_file(itmp, ipath))) goto done;
  for (i = 0; i < f->nmsg; i++) { f->msg[i].off = noff[i]; f->msg[i].rec = nrec[i]; }
  f->datasize = dpos;
  f->idxsize = ipos;
  f->garbage = 0;
done:
  if (in) fclose(in);
  if (dout) fclose(dout);
  if (iout) fclose(iout);
  dn_free(buf); dn_free(rec); dn_free(noff); dn_free(nrec);
  dn_free(dpath); dn_free(ipath); dn_free(dtmp); dn_free(itmp);
  return r;
}

/* ---- categories */
int dn_cat_find(const DnStore *s, const char *name)
{
  int i;
  for (i = 0; i < DN_MAX_CATS; i++) if (s->cat[i].name && !dn_casecmp(s->cat[i].name, name)) return i;
  return -1;
}
int dn_cat_add(DnStore *s, const char *name, u32 rgb)
{
  int i = dn_cat_find(s, name);
  if (i >= 0) return i;
  for (i = 0; i < DN_MAX_CATS; i++) if (!s->cat[i].name) break;
  if (i == DN_MAX_CATS) return DN_ELIMIT;
  if (!(s->cat[i].name = dn_strdup(name))) return DN_ENOMEM;
  s->cat[i].rgb = rgb & 0xFFFFFF;
  s->dirty = 1;
  return i;
}
int dn_cat_rename(DnStore *s, int i, const char *name)
{
  char *d;
  if (i < 0 || i >= DN_MAX_CATS || !s->cat[i].name) return DN_EINVAL;
  if (!(d = dn_strdup(name))) return DN_ENOMEM;
  dn_free(s->cat[i].name);
  s->cat[i].name = d;
  s->dirty = 1;
  return DN_OK;
}
int dn_cat_remove(DnStore *s, int i)
{
  int k, j, r = DN_OK;
  u32 bit;
  if (i < 0 || i >= DN_MAX_CATS || !s->cat[i].name) return DN_EINVAL;
  bit = 1u << i;
  /* off every message first, so the slot can be used again safely */
  for (k = 0; k < s->nfold && r == DN_OK; k++) {
    DnFolder *f = s->fold[k];
    int was = f->loaded;
    if ((r = dn_folder_load(s, f))) break;
    for (j = 0; j < f->nmsg && r == DN_OK; j++)
      if (f->msg[j].cats & bit) r = dn_msg_set_cats(s, f, f->msg[j].id, f->msg[j].cats & ~bit);
    if (!was) dn_folder_unload(s, f);
  }
  if (r) return r;
  dn_free(s->cat[i].name);
  s->cat[i].name = NULL;
  s->dirty = 1;
  return DN_OK;
}
