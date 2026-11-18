/*
 * dave2e.c - CalDAV and CardDAV end to end (core/dav.c on host/net_posix.c) against the Python
 * server of tests/servers/davserver.py, run by tests/servers/run_dav.py, which starts it with
 * calendars and contacts of its own, runs this, makes changes on the server when this prints
 * "PAUSE", and afterwards checks what the server was sent.
 *
 *   dispatch_dave2e <storedir> <cafile> <password> <port>
 *
 * 1. finds the server from "localhost:<port>" (/.well-known/caldav, the principal, the homes) and
 *    takes in every calendar, task list and address book, and the shared one (dav.shared);
 * 2. changes things here (a new event, one edited, one deleted, a new contact, a new to-do) while
 *    the server changes things there (PAUSE): one of them the event edited here, a conflict;
 * 3. syncs again (what was sent, what came down, the conflict: the server's copy wins);
 * 4. syncs once more with nothing changed (no item moves; the ctags say so);
 * 5. with a wrong password: refused, nothing changed.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200112L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../core/dn.h"
#include "../core/store.h"
#include "../core/dav.h"
#include "../host/net_posix.h"

static int run, failed;
#define CHECK(c) do { run++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fflush(stdout); } } while (0)

static DnTime now_clock(void) { return (DnTime)time(NULL); }
static const char *ca;

static int sync_once(DnStore *s, u32 acc, DnCalSet *cals, DnPeople *ppl, const char *pass, DnDavCounts *n)
{
  DnDav *d = NULL;
  DnAuth au;
  DnDavOpts o;
  int r, i;
  memset(&au, 0, sizeof au);
  au.pass = pass;
  memset(&o, 0, sizeof o);
  o.verify = 1;
  o.ca_file = ca;
  o.now = now_clock;
  if ((r = dn_dav_new(s, acc, cals, ppl, dn_posix_net(), &au, &o, &d))) return r;
  /* stepped without waiting, as the MUI loop does, then blocking */
  for (i = 0; i < 200 && (r = dn_dav_step(d, 0)) == DN_EAGAIN; i++) ;
  while (r == DN_EAGAIN) r = dn_dav_step(d, 10000);
  dn_dav_counts(d, n);
  printf("dav: %s: %d collections, %d down, %d up, %d removed, %d conflicts, %d errors, %d requests%s%s\n", r ? dn_strerror(r) : "ok",
         n->collections, n->down, n->up, n->removed, n->conflicts, n->errors, n->requests, dn_dav_error(d)[0] ? ": " : "", dn_dav_error(d));
  dn_dav_free(d);
  return r;
}

static DnCal *cal_named(DnCalSet *set, const char *name)
{
  int i;
  for (i = 0; i < set->ncal; i++) if (set->cal[i]->name && !strcmp(set->cal[i]->name, name)) return set->cal[i];
  return NULL;
}
static DnItem *by_summary(DnCal *c, const char *summary)
{
  int i;
  if (!c) return NULL;
  for (i = 0; i < c->n; i++) if (c->item[i]->summary && !strcmp(c->item[i]->summary, summary)) return c->item[i];
  return NULL;
}
static DnBook *book_named(DnPeople *p, const char *name)
{
  int i;
  for (i = 0; i < p->nbook; i++) if (p->book[i]->name && !strcmp(p->book[i]->name, name)) return p->book[i];
  return NULL;
}
static DnContact *by_fn(DnBook *b, const char *fn)
{
  int i;
  if (!b) return NULL;
  for (i = 0; i < b->n; i++) if (b->c[i]->fn && !strcmp(b->c[i]->fn, fn)) return b->c[i];
  return NULL;
}
static void pause_for_harness(const char *what)
{
  char line[64];
  printf("PAUSE %s\n", what);
  fflush(stdout);
  if (!fgets(line, sizeof line, stdin)) exit(3);
}

int main(int argc, char **argv)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnCalSet cals;
  DnPeople ppl;
  DnDavCounts n;
  DnCal *work, *todo, *hol, *team;
  DnBook *book;
  char url[300], cmd[700];
  const char *dir, *pass;
  DnTime now = now_clock();
  if (argc < 5) { printf("usage: dispatch_dave2e dir cafile password port\n"); return 2; }
  dir = argv[1]; ca = argv[2]; pass = argv[3];
  setvbuf(stdout, NULL, _IOLBF, 0);
  snprintf(cmd, sizeof cmd, "mkdir -p '%s'", dir);
  if (system(cmd)) return 2;
  CHECK(dn_store_open(dir, &s) == DN_OK);
  if (!s) return 1;
  a = dn_account_add(s, DN_ACC_IMAP, "Work", "ada@example.com");
  if (!a) return 1;
  snprintf(url, sizeof url, "localhost:%s", argv[4]);
  dn_kv_set(&a->kv, "dav.url", url);
  dn_kv_set(&a->kv, "dav.user", "ada");
  dn_kv_set(&a->kv, "dav.shared", "/cal/bob/team/");
  CHECK(dn_cals_open(s, &cals) == DN_OK);
  CHECK(dn_people_open(s, &ppl) == DN_OK);

  /* ---- 1. found and taken in */
  CHECK(sync_once(s, a->id, &cals, &ppl, pass, &n) == DN_OK);
  CHECK(n.collections == 5 && n.errors == 0 && n.down == 9);
  work = cal_named(&cals, "Work"); todo = cal_named(&cals, "Chores"); hol = cal_named(&cals, "Holidays"); team = cal_named(&cals, "Team");
  book = book_named(&ppl, "Friends");
  CHECK(work && work->kind == DN_CAL_EVENTS && !work->readonly && work->n == 5);   /* 4 events, one with an exception */
  CHECK(todo && todo->kind == DN_CAL_TASKS && todo->n == 1);
  CHECK(hol && hol->readonly && hol->n == 1 && hol->rgb == 0xCC3300);
  CHECK(team && team->readonly && team->n == 1);
  CHECK(book && book->n == 2 && by_fn(book, "Bob Builder") && by_fn(book, "Carol Example"));
  CHECK(by_summary(work, "Standup") && by_summary(work, "Lunch") && by_summary(work, "Review"));
  CHECK(dn_kv_get(&a->kv, "dav.calhome") && strstr(dn_kv_get(&a->kv, "dav.calhome"), "/cal/ada/"));
  CHECK(dn_dav_section_of(s, 0, work ? work->id : 0) != NULL);
  if (!work || !todo || !book || !hol) return 1;

  /* ---- 2. changes here, and (PAUSE) there */
  {
    DnItem *it = dn_item_new(DN_ITEM_EVENT), *lunch = by_summary(work, "Lunch"), *rev = by_summary(work, "Review"), *t;
    DnContact *c = dn_contact_new();
    dn_item_set(&it->summary, "Planning");
    it->start.kind = it->end.kind = DN_CT_UTC;
    it->start.w = dn_wall_make(2026, 12, 1, 9, 0, 0);
    it->end.w = dn_wall_make(2026, 12, 1, 10, 0, 0);
    CHECK(dn_cal_put(&cals, work, it, now, NULL) == DN_OK);
    dn_item_set(&lunch->location, "The canteen");
    dn_cal_changed(&cals, work, lunch, now);
    dn_cal_delete(&cals, work, rev->id);
    dn_item_set(&by_summary(work, "Standup")->description, "Changed here too");   /* the server changes it as well: a conflict */
    dn_cal_changed(&cals, work, by_summary(work, "Standup"), now);
    dn_item_set(&by_summary(hol, "New Year")->summary, "Changed in a read-only calendar");   /* never sent */
    t = dn_item_new(DN_ITEM_TODO);
    dn_item_set(&t->summary, "Water the plants");
    CHECK(dn_cal_put(&cals, todo, t, now, NULL) == DN_OK);
    dn_contact_set(&c->fn, "Dora Explorer");
    dn_contact_set(&c->given, "Dora");
    dn_contact_set(&c->family, "Explorer");
    dn_labeled_add(&c->email, &c->nemail, "dora@example.net", "work");
    CHECK(dn_contact_put(&ppl, book, c, now, NULL) == DN_OK);
    dn_contact_set(&by_fn(book, "Carol Example")->note, "Met at the fair");
    dn_contact_changed(&ppl, book, by_fn(book, "Carol Example"), now);
    dn_cals_save(&cals);
    dn_people_save(&ppl);
  }
  pause_for_harness("server changes");

  /* ---- 3. both ways */
  CHECK(sync_once(s, a->id, &cals, &ppl, pass, &n) == DN_OK);
  CHECK(n.errors == 0);
  CHECK(n.conflicts == 1);
  CHECK(n.up == 5);            /* Planning, Lunch, the to-do, Dora, Carol: Standup was refused (412) */
  CHECK(by_summary(work, "Planning") && by_summary(work, "Lunch") && !by_summary(work, "Review"));
  CHECK(by_summary(work, "Retro"));                                   /* made on the server */
  CHECK(!by_summary(work, "Old meeting"));                            /* deleted on the server */
  {
    DnItem *st = by_summary(work, "Standup");
    CHECK(st && st->description && !strcmp(st->description, "Changed on the server"));   /* the server's copy won */
  }
  CHECK(by_fn(book, "Dora Explorer") && by_fn(book, "Eve Example"));  /* Eve came from the server */
  CHECK(by_summary(hol, "Changed in a read-only calendar"));          /* kept here, never sent */
  printf("PAUSE check\n");

  /* ---- 4. nothing changed */
  {
    char line[64];
    if (!fgets(line, sizeof line, stdin)) return 3;
  }
  CHECK(sync_once(s, a->id, &cals, &ppl, pass, &n) == DN_OK);
  CHECK(n.up == 0 && n.errors == 0 && n.conflicts == 0);
  CHECK(n.down <= 3);          /* only those whose PUT answer carried no ETag could come again (none here) */
  {
    DnDavCounts m;
    CHECK(sync_once(s, a->id, &cals, &ppl, pass, &m) == DN_OK);
    CHECK(m.up == 0 && m.down == 0 && m.removed == 0);
    CHECK(m.requests <= 10);   /* the homes' listings (with their 401s), the shared calendar */
  }

  /* ---- 5. a wrong password */
  CHECK(sync_once(s, a->id, &cals, &ppl, "not the password", &n) == DN_EPROTO);
  CHECK(work->n >= 5);

  dn_cals_close(&cals);
  dn_people_close(&ppl);
  dn_store_close(s);
  printf("dave2e: %d checks, %d failed\n", run, failed);
  return failed ? 1 : 0;
}
