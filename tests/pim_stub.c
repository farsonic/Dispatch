/*
 * pim_stub.c - amiga/pim.h for the native tests of the interface (the Amiga build uses
 * amiga/pim_core.c on the calendar, contacts and tasks core): no calendars, contacts or tasks, and
 * address completion from the senders and recipients of the folders loaded, the most frequent first.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdlib.h>
#include "../amiga/pim.h"
#include "../core/header.h"
#include "../core/charset.h"

int pim_events(DnStore *s, DnTime from, DnTime to, PimEvent *out, int max) { return 0; }
int pim_event_add(DnStore *s, const PimEvent *e, u32 *id) { return DN_ENOTFOUND; }
int pim_event_delete(DnStore *s, u32 id) { return DN_ENOTFOUND; }
int pim_calendars(DnStore *s, const char **names, u32 *ids, int max) { return 0; }
int pim_contacts(DnStore *s, const char *filter, PimContact *out, int max) { return 0; }
int pim_contact_add(DnStore *s, const char *name, const char *email, u32 *id) { return DN_ENOTFOUND; }
int pim_contact_delete(DnStore *s, u32 id) { return DN_ENOTFOUND; }
int pim_tasks(DnStore *s, int filter, PimTask *out, int max) { return 0; }
int pim_task_add(DnStore *s, const char *title, DnTime due, u32 *id) { return DN_ENOTFOUND; }
int pim_task_done(DnStore *s, u32 id, int done) { return DN_ENOTFOUND; }
int pim_task_delete(DnStore *s, u32 id) { return DN_ENOTFOUND; }

/* the people seen: address (lower case), name, how often */
#define NPEOPLE 2048
typedef struct { char *addr, *name; int count; } Person;
static Person people[NPEOPLE];
static int npeople;
static u32 learned[64]; static int nlearned;

static void see(const char *name, const char *addr)
{
  int i;
  if (!addr || !strchr(addr, '@') || strlen(addr) > 100) return;
  for (i = 0; i < npeople; i++) if (dn_addr_same(people[i].addr, addr)) { people[i].count++; if (!people[i].name[0] && name && name[0]) { char *n = dn_strdup(name); if (n) { dn_free(people[i].name); people[i].name = n; } } return; }
  if (npeople == NPEOPLE) return;
  people[npeople].addr = dn_strdup(addr);
  people[npeople].name = dn_strdup(name ? name : "");
  if (!people[npeople].addr || !people[npeople].name) { dn_free(people[npeople].addr); dn_free(people[npeople].name); return; }
  people[npeople].count = 1;
  npeople++;
}
void pim_learn_folder(DnStore *s, const DnFolder *f)
{
  int i, k;
  if (!f || !f->loaded) return;
  for (i = 0; i < nlearned; i++) if (learned[i] == f->id) return;
  if (nlearned < 64) learned[nlearned++] = f->id;
  for (i = 0; i < f->nmsg && i < 5000; i++) {
    const DnMsg *m = &f->msg[f->nmsg - 1 - i];        /* the newest first */
    if (m->flags & MF_GONE) continue;
    if (f->kind != FK_SENT && f->kind != FK_DRAFTS && f->kind != FK_OUTBOX) see(m->from_name, m->from_addr);
    else if (m->rcpt) {
      DnAddrList l;
      memset(&l, 0, sizeof l);
      if (!dn_addr_parse(m->rcpt, strlen(m->rcpt), &l)) for (k = 0; k < l.n; k++) see(l.a[k].name, l.a[k].addr);
      dn_addrlist_free(&l);
    }
  }
}
static int starts_word(const char *s, const char *p)
{
  DnBuf a, b;
  int ok = 0;
  const char *q;
  dn_buf_init(&a); dn_buf_init(&b);
  dn_fold(s, strlen(s), &a); dn_fold(p, strlen(p), &b);
  if (b.n) for (q = dn_buf_str(&a); q && *q; q++) if ((q == dn_buf_str(&a) || q[-1] == ' ' || q[-1] == '.' || q[-1] == '<') && !strncmp(q, dn_buf_str(&b), b.n)) { ok = 1; break; }
  dn_buf_free(&a); dn_buf_free(&b);
  return ok;
}
static int cmp_count(const void *a, const void *b) { return people[*(const int *)b].count - people[*(const int *)a].count; }
int pim_complete(DnStore *s, const char *prefix, char (*out)[128], int max)
{
  static int idx[NPEOPLE];
  int n = 0, i, k;
  if (!prefix || !*prefix) return 0;
  for (i = 0; i < npeople; i++) if (starts_word(people[i].name, prefix) || starts_word(people[i].addr, prefix)) idx[n++] = i;
  qsort(idx, (size_t)n, sizeof idx[0], cmp_count);
  for (k = 0; k < n && k < max; k++) {
    DnAddr a;
    DnBuf b;
    a.name = people[idx[k]].name; a.addr = people[idx[k]].addr;
    dn_buf_init(&b);
    dn_addr_display(&a, &b);
    dn_strlcpy(out[k], dn_buf_str(&b), 128);
    dn_buf_free(&b);
  }
  return k;
}
void pim_set_zone(int minutes) { }
void pim_close(void) { }
int pim_dav_sets(DnStore *s, DnCalSet **cals, struct DnPeople **ppl) { return 0; }
int pim_dav_synced(DnStore *s, int book, u32 id) { return 0; }
int pim_resolve(DnStore *s, const char *text, DnAddrList *out) { return DN_ENOTFOUND; }
void pim_note_sent(DnStore *s, const DnCompose *c) { }
int pim_task_from_message(DnStore *s, DnFolder *f, u32 msg) { return DN_ENOTFOUND; }
int pim_reminders(DnStore *s, DnTime from, DnTime to, PimReminder *out, int max) { return 0; }
void pim_reminders_dismiss(DnStore *s, DnTime upto) { }
int pim_invite(DnStore *s, const char *raw, size_t n, PimInvite *out) { return DN_ENOTFOUND; }
int pim_invite_respond(DnStore *s, u32 account, const char *raw, size_t n, int answer, char *err, int cap) { return DN_ENOTFOUND; }
int pim_notes(DnStore *s, PimNote *out, int max) { return 0; }
int pim_note_save(DnStore *s, u32 id, const char *text, u32 *out) { return DN_ENOTFOUND; }
int pim_note_delete(DnStore *s, u32 id) { return DN_ENOTFOUND; }
