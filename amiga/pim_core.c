/*
 * pim_core.c - amiga/pim.h on the calendar, contacts and tasks core (core/calendar.c, contacts.c,
 * tasks.c, itip.c): the collections and address books opened with the store the first time they are
 * asked for, the calendar shown in the user's zone (a fixed offset: the Amiga's Locale knows no
 * more), saved as they change and at the end. Address completion takes the core's people first
 * (contacts and who was mailed), then whoever the folders opened show.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdlib.h>
#include "pim.h"
#include "cs_lang.h"
#include "../core/calendar.h"
#include "../core/contacts.h"
#include "../core/tasks.h"
#include "../core/itip.h"
#include "../core/header.h"
#include "../core/charset.h"
#include "../core/datetime.h"

extern DnTime dp_now(void);
extern int dp_tzoff(void), dp_week_start(void);

static DnStore *opened;
static DnCalSet cals;
static DnPeople ppl;
static DnZone zone;
static int zone_set;
static DnInstList insts;
static DnHit *hits; static int nhits;
static DnPeopleHit *phits; static int nphits;

void pim_set_zone(int minutes) { dn_zone_fixed(&zone, "Local", minutes); zone_set = 1; if (opened) cals.view = &zone; }
static int ensure(DnStore *s)
{
  if (opened == s) return 1;
  pim_close();
  if (!zone_set) pim_set_zone(dp_tzoff());
  if (dn_cals_open(s, &cals)) return 0;
  if (dn_people_open(s, &ppl)) { dn_cals_close(&cals); return 0; }
  cals.view = &zone;
  opened = s;
  return 1;
}
void pim_close(void)
{
  if (!opened) return;
  dn_insts_free(&insts);
  dn_free(hits); hits = NULL; nhits = 0;
  dn_free(phits); phits = NULL; nphits = 0;
  dn_cals_close(&cals);
  dn_people_close(&ppl);
  opened = NULL;
}
static void save(void) { if (opened) { dn_cals_save(&cals); dn_people_save(&ppl); } }

/* ---- the calendar */
int pim_events(DnStore *s, DnTime from, DnTime to, PimEvent *out, int max)
{
  int i, n = 0;
  if (!ensure(s)) return 0;
  dn_insts_free(&insts);
  if (dn_cal_instances(&cals, NULL, from, to, &insts)) return 0;
  for (i = 0; i < insts.n && n < max; i++) {
    const DnInst *x = &insts.v[i];
    PimEvent *e = &out[n++];
    memset(e, 0, sizeof *e);
    e->id = x->item->id; e->calendar = x->cal->id;
    e->start = x->start; e->end = x->end; e->allday = x->all_day; e->recurring = x->recurring;
    e->title = x->item->summary ? x->item->summary : "";
    e->location = x->item->location ? x->item->location : "";
    e->rgb = x->cal->rgb;
    e->busy = x->item->busy == DN_BUSY_FREE ? 0 : x->item->busy == DN_BUSY_TENTATIVE ? 1 : x->item->busy == DN_BUSY_OOF ? 3 : 2;
  }
  return n;
}
int pim_event_add(DnStore *s, const PimEvent *e, u32 *id)
{
  DnCal *c;
  DnItem *it;
  int r;
  if (!ensure(s)) return DN_ENOMEM;
  if (!(c = e->calendar ? dn_cal_get(&cals, e->calendar) : dn_cal_default(&cals, DN_CAL_EVENTS))) return DN_ENOTFOUND;
  if (!(it = dn_item_new(DN_ITEM_EVENT))) return DN_ENOMEM;
  dn_item_set(&it->summary, e->title ? e->title : "");
  if (e->location) dn_item_set(&it->location, e->location);
  if (e->allday) { it->start = dn_ct_date(dn_local_day(e->start, dp_tzoff())); it->end = dn_ct_date(dn_local_day(e->end ? e->end - 1 : e->start, dp_tzoff()) + 1); }
  else { it->start = dn_ct_utc(e->start); it->end = dn_ct_utc(e->end > e->start ? e->end : e->start + 1800); }
  if ((r = dn_cal_put(&cals, c, it, dp_now(), id))) { dn_item_free(it); return r; }
  save();
  return DN_OK;
}
int pim_event_delete(DnStore *s, u32 id)
{
  int i;
  if (!ensure(s)) return DN_ENOMEM;
  for (i = 0; i < cals.ncal; i++) if (cals.cal[i]->kind == DN_CAL_EVENTS && dn_cal_item(cals.cal[i], id)) { int r = dn_cal_delete(&cals, cals.cal[i], id); save(); return r; }
  return DN_ENOTFOUND;
}
int pim_calendars(DnStore *s, const char **names, u32 *ids, int max)
{
  int i, n = 0;
  if (!ensure(s)) return 0;
  for (i = 0; i < cals.ncal; i++) {
    if (cals.cal[i]->kind != DN_CAL_EVENTS) continue;
    if (names && n < max) names[n] = cals.cal[i]->name;
    if (ids && n < max) ids[n] = cals.cal[i]->id;
    n++;
  }
  return n;
}

/* ---- reminders */
int pim_reminders(DnStore *s, DnTime from, DnTime to, PimReminder *out, int max)
{
  DnReminderList l;
  int i, n = 0;
  if (!ensure(s) || dn_cal_reminders(&cals, from, to, &l)) return 0;
  for (i = 0; i < l.n && n < max; i++) { out[n].title = l.v[i].item->summary ? l.v[i].item->summary : ""; out[n].when = l.v[i].when; out[n].start = l.v[i].start; n++; }
  dn_reminders_free(&l);   /* (the titles point into the items, which stay) */
  return n;
}
void pim_reminders_dismiss(DnStore *s, DnTime upto)
{
  DnReminderList l;
  int i;
  if (!ensure(s) || dn_cal_reminders(&cals, 0, upto, &l)) return;
  for (i = 0; i < l.n; i++) dn_cal_dismiss(&cals, l.v[i].cal, l.v[i].item, upto);
  dn_reminders_free(&l);
  save();
}

/* ---- contacts */
static const char *first_of(const DnLabeled *v, int n) { return n > 0 && v[0].value ? v[0].value : ""; }
int pim_contacts(DnStore *s, const char *filter, PimContact *out, int max)
{
  int i, n = 0;
  if (!ensure(s)) return 0;
  dn_free(phits); phits = NULL; nphits = 0;
  if (dn_people_search(&ppl, filter ? filter : "", &phits, &nphits)) return 0;
  for (i = 0; i < nphits && n < max; i++) {
    const DnContact *c = phits[i].c;
    PimContact *p = &out[n++];
    p->id = c->id; p->name = c->fn ? c->fn : ""; p->email = first_of(c->email, c->nemail);
    p->phone = first_of(c->tel, c->ntel); p->company = c->org ? c->org : ""; p->favorite = c->favorite;
  }
  return n;
}
int pim_contact_add(DnStore *s, const char *name, const char *email, u32 *id)
{
  DnBook *b;
  DnContact *c = NULL;
  int r;
  if (!ensure(s)) return DN_ENOMEM;
  if (!(b = dn_book_default(&ppl)) && !(b = dn_book_add(&ppl, "Contacts"))) return DN_ENOMEM;
  if ((r = dn_people_add_sender(&ppl, b, name, email, dp_now(), &c))) return r;
  if (id && c) *id = c->id;
  save();
  return DN_OK;
}
int pim_contact_delete(DnStore *s, u32 id)
{
  int i;
  if (!ensure(s)) return DN_ENOMEM;
  for (i = 0; i < ppl.nbook; i++) if (dn_contact_get(ppl.book[i], id)) { int r = dn_contact_delete(&ppl, ppl.book[i], id); save(); return r; }
  return DN_ENOTFOUND;
}

/* ---- tasks */
int pim_tasks(DnStore *s, int filter, PimTask *out, int max)
{
  static const int map[] = { DN_TF_ACTIVE, DN_TF_ALL, DN_TF_COMPLETED, DN_TF_TODAY, DN_TF_OVERDUE };
  int i, n = 0;
  if (!ensure(s)) return 0;
  dn_free(hits); hits = NULL; nhits = 0;
  if (dn_tasks_list(&cals, NULL, map[filter >= 0 && filter < 5 ? filter : 0], dp_now(), &hits, &nhits)) return 0;
  for (i = 0; i < nhits && n < max; i++) {
    const DnItem *t = hits[i].item;
    PimTask *p = &out[n++];
    memset(p, 0, sizeof *p);
    p->id = t->id; p->title = t->summary ? t->summary : ""; p->due = dn_task_due(t, &zone); p->done = dn_task_done(t);
    p->importance = t->priority >= 1 && t->priority <= 4 ? DN_IMP_HIGH : t->priority >= 6 ? DN_IMP_LOW : DN_IMP_NORMAL;
  }
  return n;
}
static DnItem *task_of(u32 id, DnCal **in)
{
  int i;
  for (i = 0; i < cals.ncal; i++) if (cals.cal[i]->kind == DN_CAL_TASKS) { DnItem *t = dn_cal_item(cals.cal[i], id); if (t) { *in = cals.cal[i]; return t; } }
  return NULL;
}
int pim_task_add(DnStore *s, const char *title, DnTime due, u32 *id)
{
  DnItem *t;
  if (!ensure(s)) return DN_ENOMEM;
  if (!(t = dn_task_new(&cals, NULL, title, dp_now()))) return DN_ENOMEM;
  if (id) *id = t->id;
  save();
  return DN_OK;
}
int pim_task_done(DnStore *s, u32 id, int done)
{
  DnCal *c;
  DnItem *t;
  int r;
  if (!ensure(s) || !(t = task_of(id, &c))) return DN_ENOTFOUND;
  r = done ? dn_task_complete(&cals, c, t, dp_now(), NULL) : dn_task_uncomplete(&cals, c, t, dp_now());
  dn_task_sync_message(s, t);
  save();
  return r;
}
int pim_task_delete(DnStore *s, u32 id)
{
  DnCal *c;
  int r;
  if (!ensure(s) || !task_of(id, &c)) return DN_ENOTFOUND;
  r = dn_cal_delete(&cals, c, id);
  save();
  return r;
}
int pim_task_from_message(DnStore *s, DnFolder *f, u32 msg)
{
  DnItem *t = NULL;
  int r;
  if (!ensure(s)) return DN_ENOMEM;
  if ((r = dn_task_from_message(&cals, NULL, s, f, msg, dp_now(), &t))) return r;
  save();
  return DN_OK;
}

/* ---- invitations */
static int my_addrs(DnStore *s, const char **me, int max)
{
  int i, n = 0;
  for (i = 0; i < s->nacc && n < max; i++) if (s->acc[i]->address && s->acc[i]->address[0]) me[n++] = s->acc[i]->address;
  return n;
}
int pim_invite(DnStore *s, const char *raw, size_t n, PimInvite *out)
{
  DnInvite inv;
  const char *me[16];
  int nme = my_addrs(s, me, 16);
  memset(out, 0, sizeof *out);
  if (!ensure(s) || dn_invite_read(raw, n, me, nme, &inv)) return DN_ENOTFOUND;
  if (!inv.ev) { dn_invite_free(&inv); return DN_ENOTFOUND; }
  out->method = inv.method; out->me = inv.me;
  dn_strlcpy(out->title, inv.ev->summary ? inv.ev->summary : "", sizeof out->title);
  dn_strlcpy(out->organizer, inv.ev->org_name && inv.ev->org_name[0] ? inv.ev->org_name : inv.ev->org_addr ? inv.ev->org_addr : "", sizeof out->organizer);
  out->start = dn_ct_time(&inv.ev->start, &zone);
  out->end = dn_ct_time(&inv.ev->end, &zone);
  dn_invite_free(&inv);
  return DN_OK;
}
int pim_invite_respond(DnStore *s, u32 account, const char *raw, size_t n, int answer, char *err, int cap)
{
  static const int ps[] = { DN_PS_ACCEPTED, DN_PS_TENTATIVE, DN_PS_DECLINED };
  static const char *const prefix[] = { "Accepted", "Tentative", "Declined" };
  DnInvite inv;
  DnCompose c;
  const char *me[16];
  DnAccount *a = dn_account_get(s, account);
  int nme = my_addrs(s, me, 16), r, what = 0;
  u32 id;
  err[0] = 0;
  if (answer < 0 || answer > 2 || !ensure(s) || dn_invite_read(raw, n, me, nme, &inv) || !inv.ev) { dn_strlcpy(err, "This message holds no meeting to answer.", (size_t)cap); return DN_ENOTFOUND; }
  dn_compose_init(&c);
  if (a) { dn_compose_set(&c.from.name, a->fullname ? a->fullname : ""); dn_compose_set(&c.from.addr, a->address ? a->address : ""); }
  r = dn_itip_reply_mail(&c, inv.ev, ps[answer], NULL, NULL, NULL, tr(prefix[answer]), dp_now(), dp_tzoff());
  if (!r && a && a->kind != DN_ACC_LOCAL) r = dn_itip_send(s, account, &c, &id);
  if (!r) r = dn_itip_apply(&cals, dn_cal_default(&cals, DN_CAL_EVENTS), &inv, me, nme, ps[answer], dp_now(), &what);
  if (r) dn_strlcpy(err, dn_strerror(r), (size_t)cap);
  dn_compose_free(&c);
  dn_invite_free(&inv);
  save();
  return r;
}

/* ---- people: completion, Check Names, who was written to */
void pim_note_sent(DnStore *s, const DnCompose *c) { if (ensure(s)) { dn_people_note_compose(&ppl, c, dp_now()); dn_people_save(&ppl); } }
int pim_resolve(DnStore *s, const char *text, DnAddrList *out) { return ensure(s) ? dn_people_resolve(&ppl, text, dp_now(), out) : DN_ENOMEM; }

/* the people of the folders opened (as tests/pim_stub.c), after the core's */
#define NPEOPLE 1024
typedef struct { char *addr, *name; int count; } Person;
static Person people[NPEOPLE];
static int npeople;
static u32 learned[64]; static int nlearned;
static void see(const char *name, const char *addr)
{
  int i;
  if (!addr || !strchr(addr, '@') || strlen(addr) > 100) return;
  for (i = 0; i < npeople; i++) if (dn_addr_same(people[i].addr, addr)) { people[i].count++; return; }
  if (npeople == NPEOPLE) return;
  if (!(people[npeople].addr = dn_strdup(addr))) return;
  if (!(people[npeople].name = dn_strdup(name ? name : ""))) { dn_free(people[npeople].addr); return; }
  people[npeople++].count = 1;
}
void pim_learn_folder(DnStore *s, const DnFolder *f)
{
  int i;
  if (!f || !f->loaded) return;
  for (i = 0; i < nlearned; i++) if (learned[i] == f->id) return;
  if (nlearned < 64) learned[nlearned++] = f->id;
  if (f->kind == FK_SENT && ensure(s)) { dn_people_scan_sent(&ppl, s, (DnFolder *)f); return; }
  for (i = 0; i < f->nmsg && i < 3000; i++) {
    const DnMsg *m = &f->msg[f->nmsg - 1 - i];
    if (!(m->flags & MF_GONE) && f->kind != FK_DRAFTS && f->kind != FK_OUTBOX) see(m->from_name, m->from_addr);
  }
}
static int starts_word(const char *s, const char *p)
{
  DnBuf a, b;
  const char *q;
  int ok = 0;
  dn_buf_init(&a); dn_buf_init(&b);
  dn_fold(s, strlen(s), &a); dn_fold(p, strlen(p), &b);
  if (b.n) for (q = dn_buf_str(&a); *q; q++) if ((q == dn_buf_str(&a) || q[-1] == ' ' || q[-1] == '.' || q[-1] == '<') && !strncmp(q, dn_buf_str(&b), b.n)) { ok = 1; break; }
  dn_buf_free(&a); dn_buf_free(&b);
  return ok;
}
static void add_line(char (*out)[128], int *k, int max, const char *name, const char *addr)
{
  DnAddr a;
  DnBuf b;
  int i;
  char line[128];
  if (*k >= max || !addr || !addr[0]) return;
  a.name = (char *)(name ? name : ""); a.addr = (char *)addr;
  dn_buf_init(&b);
  dn_addr_display(&a, &b);
  dn_strlcpy(line, dn_buf_str(&b), sizeof line);
  dn_buf_free(&b);
  for (i = 0; i < *k; i++) if (!strcmp(out[i], line)) return;
  dn_strlcpy(out[(*k)++], line, 128);
}
int pim_complete(DnStore *s, const char *prefix, char (*out)[128], int max)
{
  DnSuggestList l;
  int k = 0, i, best;
  if (!prefix || !*prefix) return 0;
  if (ensure(s) && !dn_people_complete(&ppl, prefix, max, dp_now(), &l)) {
    for (i = 0; i < l.n; i++) add_line(out, &k, max, l.v[i].name, l.v[i].addr);
    dn_suggest_free(&l);
  }
  /* then the senders of the folders opened, the most frequent first */
  while (k < max) {
    best = -1;
    for (i = 0; i < npeople; i++) if (people[i].count > 0 && (starts_word(people[i].name, prefix) || starts_word(people[i].addr, prefix)) && (best < 0 || people[i].count > people[best].count)) best = i;
    if (best < 0) break;
    add_line(out, &k, max, people[best].name, people[best].addr);
    people[best].count = -people[best].count;            /* (taken: put back below) */
  }
  for (i = 0; i < npeople; i++) if (people[i].count < 0) people[i].count = -people[i].count;
  return k;
}
