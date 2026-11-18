/* model.c - see model.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "model.h"

const char *dn_kv_get(const DnKV *kv, const char *key)
{
  int i;
  for (i = 0; i < kv->n; i++) if (!strcmp(kv->k[i], key)) return kv->v[i];
  return NULL;
}
long dn_kv_int(const DnKV *kv, const char *key, long def)
{
  const char *v = dn_kv_get(kv, key);
  char *e;
  long x;
  if (!v || !*v) return def;
  x = strtol(v, &e, 10);
  return *e ? def : x;
}
int dn_kv_set(DnKV *kv, const char *key, const char *value)
{
  int i;
  char *nv, *nk, **a, **b;
  for (i = 0; i < kv->n; i++) if (!strcmp(kv->k[i], key)) break;
  if (!value) {
    if (i < kv->n) {
      dn_free(kv->k[i]); dn_free(kv->v[i]);
      memmove(kv->k + i, kv->k + i + 1, (size_t)(kv->n - i - 1) * sizeof *kv->k);
      memmove(kv->v + i, kv->v + i + 1, (size_t)(kv->n - i - 1) * sizeof *kv->v);
      kv->n--;
    }
    return DN_OK;
  }
  if (!(nv = dn_strdup(value))) return DN_ENOMEM;
  if (i < kv->n) { dn_free(kv->v[i]); kv->v[i] = nv; return DN_OK; }
  if (!(nk = dn_strdup(key))) { dn_free(nv); return DN_ENOMEM; }
  a = (char **)dn_realloc(kv->k, (size_t)(kv->n + 1) * sizeof *a);
  if (a) kv->k = a;
  b = a ? (char **)dn_realloc(kv->v, (size_t)(kv->n + 1) * sizeof *b) : NULL;
  if (!a || !b) { dn_free(nk); dn_free(nv); return DN_ENOMEM; }
  kv->v = b;
  kv->k[kv->n] = nk;
  kv->v[kv->n] = nv;
  kv->n++;
  return DN_OK;
}
int dn_kv_setint(DnKV *kv, const char *key, long value)
{
  char t[24];
  sprintf(t, "%ld", value);
  return dn_kv_set(kv, key, t);
}
void dn_kv_free(DnKV *kv)
{
  int i;
  for (i = 0; i < kv->n; i++) { dn_free(kv->k[i]); dn_free(kv->v[i]); }
  dn_free(kv->k);
  dn_free(kv->v);
  kv->k = kv->v = NULL;
  kv->n = 0;
}

static const char *const kinds[FK_COUNT] = { "custom", "inbox", "drafts", "sent", "deleted", "junk", "archive", "outbox", "search" };
static const char *const titles[FK_COUNT] = { "Folder", "Inbox", "Drafts", "Sent Items", "Deleted Items", "Junk Email", "Archive", "Outbox", "Search Folder" };
const char *dn_folder_kind_name(int k) { return k >= 0 && k < FK_COUNT ? kinds[k] : kinds[0]; }
const char *dn_folder_kind_title(int k) { return k >= 0 && k < FK_COUNT ? titles[k] : titles[0]; }
int dn_folder_kind_id(const char *name)
{
  int i;
  for (i = 0; i < FK_COUNT; i++) if (name && !strcmp(name, kinds[i])) return i;
  return FK_CUSTOM;
}
