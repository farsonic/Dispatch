/*
 * convert.c - DispatchConvert, the Shell command (like Easel's EaselConvert): mailboxes in and out
 * of a Dispatch store without the window, and calendars and contacts too. Portable C (the core
 * only, no AmigaOS calls), so it is built and tested natively as well (tools/test.sh).
 *
 *   DispatchConvert LIST <store>                                 the folders, with how many messages
 *   DispatchConvert IMPORT <file.mbox|file.eml> <store> [<folder>]   into that folder (made if it
 *                                                                isn't there; default: Inbox of
 *                                                                On This Computer)
 *   DispatchConvert EXPORT <store> <folder> <file.mbox>          a folder as an mbox file
 *   DispatchConvert EXPORTALL <store> <drawer>                   every folder, a file each
 *   DispatchConvert ICS <store> <file.ics>                       the calendars into one .ics
 *   DispatchConvert VCF <store> <file.vcf>                       the address books into one .vcf
 *
 * Folder names are as the folder pane shows them ("Inbox", "Projects/2026" for one inside
 * another), of the first account that has one by that name. Returns 0, 5 (nothing to do) or 20.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/dn.h"
#include "../core/store.h"
#include "../core/mbox.h"
#include "../core/mailtools.h"
#include "../core/calendar.h"
#include "../core/contacts.h"

#ifdef __VBCC__
size_t __stack = 65536;
static const char ver[] = "$VER: DispatchConvert 0.4 (18.11.2026)";
#endif

static int usage(void)
{
  printf("DispatchConvert LIST <store> | IMPORT <file> <store> [<folder>] | EXPORT <store> <folder> <file.mbox>\n"
         "                | EXPORTALL <store> <drawer> | ICS <store> <file.ics> | VCF <store> <file.vcf>\n");
  return 5;
}
static int ieq(const char *a, const char *b) { return !dn_casecmp(a, b); }

/* a folder's path as the pane shows it */
static void path_of(DnStore *s, const DnFolder *f, char *out, size_t cap)
{
  const DnFolder *chain[16];
  int n = 0, i;
  size_t k = 0;
  while (f && n < 16) { chain[n++] = f; f = f->parent ? dn_folder_get(s, f->parent) : NULL; }
  out[0] = 0;
  for (i = n - 1; i >= 0; i--) {
    const char *nm = chain[i]->name ? chain[i]->name : dn_folder_kind_title(chain[i]->kind);
    k += (size_t)snprintf(out + k, k < cap ? cap - k : 0, "%s%s", i == n - 1 ? "" : "/", nm);
    if (k >= cap) break;
  }
}
static DnFolder *find_folder(DnStore *s, const char *want)
{
  int i;
  char p[600];
  for (i = 0; i < s->nfold; i++) { path_of(s, s->fold[i], p, sizeof p); if (!dn_casecmp(p, want)) return s->fold[i]; }
  return NULL;
}
static DnFolder *make_folder(DnStore *s, const char *want)
{
  DnFolder *f = find_folder(s, want), *parent = NULL;
  DnAccount *a;
  const char *slash;
  char head[600];
  if (f) return f;
  if ((slash = strrchr(want, '/'))) {
    size_t n = (size_t)(slash - want);
    if (n >= sizeof head) return NULL;
    memcpy(head, want, n); head[n] = 0;
    if (!(parent = make_folder(s, head))) return NULL;
    return dn_folder_add(s, parent->account, parent->id, slash + 1, FK_CUSTOM);
  }
  a = s->nacc ? s->acc[0] : NULL;
  if (!a) return NULL;
  return dn_folder_add(s, a->id, 0, want, FK_CUSTOM);
}
static int write_file(const char *path, const DnBuf *b)
{
  FILE *fp = fopen(path, "wb");
  int ok;
  if (!fp) return 0;
  ok = fwrite(b->p ? b->p : "", 1, b->n, fp) == b->n;
  return fclose(fp) == 0 && ok;
}

int main(int argc, char **argv)
{
  DnStore *s = NULL;
  int r, rc = 0;
  if (argc < 3) return usage();
  if (ieq(argv[1], "IMPORT")) {
    DnFolder *f;
    int count = 0;
    char head[16];
    FILE *fp;
    size_t hn;
    if (argc < 4) return usage();
    if ((r = dn_store_open(argv[3], &s))) { printf("%s: %s (the store's drawer must be there)\n", argv[3], dn_strerror(r)); return 20; }
    /* a new store gets On This Computer, as Dispatch gives it at its first start */
    if (!s->nacc && !dn_account_add(s, DN_ACC_LOCAL, "On This Computer", "")) { dn_store_close(s); return 20; }
    f = argc > 4 ? make_folder(s, argv[4]) : dn_folder_of_kind(s, s->nacc ? s->acc[0]->id : 0, FK_INBOX);
    if (!f) { printf("No such folder, and it couldn't be made.\n"); dn_store_close(s); return 20; }
    if (!(fp = fopen(argv[2], "rb"))) { printf("%s can't be read.\n", argv[2]); dn_store_close(s); return 20; }
    hn = fread(head, 1, sizeof head, fp);
    fclose(fp);
    if (dn_mbox_sniff(head, hn)) r = dn_mbox_import(s, f, argv[2], &count);
    else { u32 id; r = dn_eml_import(s, f, argv[2], &id); count = r ? 0 : 1; }
    if (r) { printf("%s: %s\n", argv[2], dn_strerror(r)); rc = 20; }
    else { char p[600]; path_of(s, f, p, sizeof p); printf("%d messages into %s.\n", count, p); }
  } else {
    if ((r = dn_store_open(argv[2], &s))) { printf("%s: %s\n", argv[2], dn_strerror(r)); return 20; }
    if (ieq(argv[1], "LIST")) {
      int i;
      for (i = 0; i < s->nfold; i++) {
        char p[600];
        DnFolder *f = s->fold[i];
        DnAccount *a = dn_account_get(s, f->account);
        path_of(s, f, p, sizeof p);
        if (!dn_folder_load(s, f)) printf("%-40s %6d  (%s)\n", p, (int)f->total, a && a->name ? a->name : "");
      }
    } else if (ieq(argv[1], "EXPORT") && argc >= 5) {
      DnFolder *f = find_folder(s, argv[3]);
      int count = 0;
      if (!f) { printf("No folder %s (DispatchConvert LIST shows them).\n", argv[3]); rc = 20; }
      else if ((r = dn_mbox_export(s, f, argv[4], &count))) { printf("%s: %s\n", argv[4], dn_strerror(r)); rc = 20; }
      else printf("%d messages written to %s.\n", count, argv[4]);
    } else if (ieq(argv[1], "EXPORTALL") && argc >= 4) {
      int folders = 0, msgs = 0;
      if ((r = dn_mbox_export_all(s, argv[3], &folders, &msgs))) { printf("%s: %s\n", argv[3], dn_strerror(r)); rc = 20; }
      else printf("%d folders, %d messages written to %s.\n", folders, msgs, argv[3]);
    } else if ((ieq(argv[1], "ICS") || ieq(argv[1], "VCF")) && argc >= 4) {
      DnBuf b;
      int i, n = 0;
      dn_buf_init(&b);
      if (ieq(argv[1], "ICS")) {
        DnCalSet set;
        if (!dn_cals_open(s, &set)) {
          /* one VCALENDAR: each collection's items (their own VCALENDAR wrappers dropped) */
          DnItem **all = NULL;
          int k = 0, cap = 0;
          for (i = 0; i < set.ncal; i++) {
            int j;
            for (j = 0; j < set.cal[i]->n; j++) {
              if (k == cap) { DnItem **nv = (DnItem **)dn_realloc(all, (size_t)(cap ? cap * 2 : 64) * sizeof *nv); if (!nv) break; all = nv; cap = cap ? cap * 2 : 64; }
              all[k++] = set.cal[i]->item[j];
            }
          }
          if (!dn_ical_write(all, k, NULL, "Dispatch", &b)) n = k;
          dn_free(all);
          dn_cals_close(&set);
        }
      } else {
        DnPeople p;
        if (!dn_people_open(s, &p)) {
          for (i = 0; i < p.nbook; i++) { n += p.book[i]->n; dn_book_export(p.book[i], 3, &b); }
          dn_people_close(&p);
        }
      }
      if (b.oom || !write_file(argv[3], &b)) { printf("%s couldn't be written.\n", argv[3]); rc = 20; }
      else printf("%d items written to %s.\n", n, argv[3]);
      dn_buf_free(&b);
    } else rc = usage();
  }
  dn_store_close(s);
  return rc;
}
