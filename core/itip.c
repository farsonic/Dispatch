/* itip.c - see itip.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "itip.h"
#include "mime.h"
#include "smtp.h"

static const char *const method_names[] = { "", "PUBLISH", "REQUEST", "REPLY", "ADD", "CANCEL", "REFRESH", "COUNTER", "DECLINECOUNTER" };
int dn_itip_method(const char *name)
{
  int i;
  if (!name) return DN_ITIP_NONE;
  for (i = 1; i <= DN_ITIP_DECLINECOUNTER; i++) if (!dn_casecmp(name, method_names[i])) return i;
  return DN_ITIP_NONE;
}
const char *dn_itip_method_name(int m) { return m > 0 && m <= DN_ITIP_DECLINECOUNTER ? method_names[m] : ""; }

static int ends_ics(const char *name)
{
  size_t n = name ? strlen(name) : 0;
  return n >= 4 && !dn_casecmp(name + n - 4, ".ics");
}
int dn_itip_find(const char *raw, size_t n, DnBuf *ics)
{
  DnMime m;
  int i, r, pick = -1;
  if ((r = dn_mime_parse(raw, n, &m))) return r;
  for (i = 0; i < m.np && pick < 0; i++) if (!strcmp(m.p[i].type, "text/calendar")) pick = i;
  for (i = 0; i < m.np && pick < 0; i++)
    if (!strcmp(m.p[i].type, "application/ics") || (ends_ics(m.p[i].name) && !dn_part_is_multipart(&m, i))) pick = i;
  if (pick < 0) r = DN_ENOTFOUND;
  else if (!strcmp(m.p[pick].type, "text/calendar")) r = dn_part_text(&m, pick, ics);
  else r = dn_part_bytes(&m, pick, ics);
  dn_mime_free(&m);
  return r;
}
void dn_invite_free(DnInvite *inv)
{
  dn_ical_free(&inv->cal);
  memset(inv, 0, sizeof *inv);
}
static int my_index(const DnItem *ev, const char *const *me, int nme)
{
  int i, k;
  for (i = 0; i < ev->natt; i++)
    for (k = 0; k < nme; k++) if (me[k] && !dn_casecmp(ev->att[i].addr, me[k])) return i;
  return -1;
}
int dn_invite_read(const char *raw, size_t n, const char *const *me, int nme, DnInvite *out)
{
  DnBuf ics;
  int r, i;
  memset(out, 0, sizeof *out);
  out->me = -1;
  dn_buf_init(&ics);
  if ((r = dn_itip_find(raw, n, &ics))) { dn_buf_free(&ics); return r; }
  if (ics.oom) { dn_buf_free(&ics); return DN_ENOMEM; }
  r = dn_ical_read(dn_buf_str(&ics), ics.n, &out->cal);
  dn_buf_free(&ics);
  if (r) return r;
  out->method = dn_itip_method(out->cal.method);
  for (i = 0; i < out->cal.n && !out->ev; i++)
    if ((out->cal.item[i]->kind == DN_ITEM_EVENT || out->cal.item[i]->kind == DN_ITEM_TODO) && out->cal.item[i]->rid.kind == DN_CT_NONE) out->ev = out->cal.item[i];
  for (i = 0; i < out->cal.n && !out->ev; i++)
    if (out->cal.item[i]->kind == DN_ITEM_EVENT || out->cal.item[i]->kind == DN_ITEM_TODO) out->ev = out->cal.item[i];
  if (!out->ev) { dn_invite_free(out); return DN_ENOTFOUND; }
  out->me = my_index(out->ev, me, nme);
  return DN_OK;
}

int dn_itip_reply(const DnItem *ev, const char *me_addr, const char *me_name, int partstat, const char *comment,
                  const DnCalTime *new_start, const DnCalTime *new_end, DnTime now, DnBuf *ics)
{
  DnItem *r = dn_item_new(ev->kind);
  int e = DN_ENOMEM;
  if (!r) return DN_ENOMEM;
  r->seq = ev->seq;
  r->rid = ev->rid;
  r->start = new_start ? *new_start : ev->start;
  r->end = new_end ? *new_end : ev->end;
  r->stamp = now;
  if (dn_item_set(&r->uid, ev->uid) || dn_item_set(&r->summary, ev->summary) || dn_item_set(&r->org_addr, ev->org_addr) ||
      dn_item_set(&r->org_name, ev->org_name) || dn_item_add_attendee(r, me_addr, me_name, DN_ROLE_REQ, partstat, 0))
    goto done;
  if (new_start && ev->location && dn_item_set(&r->location, ev->location)) goto done;
  if (comment && *comment) {
    DnBuf x;
    dn_buf_init(&x);
    dn_ic_put_text(&x, "COMMENT", comment);
    if (x.oom || !(r->extra = dn_buf_take(&x))) { dn_buf_free(&x); goto done; }
  }
  e = dn_ical_write(&r, 1, new_start ? "COUNTER" : "REPLY", NULL, ics);
done:
  dn_item_free(r);
  return e;
}
int dn_itip_reply_mail(DnCompose *c, const DnItem *ev, int partstat, const char *comment,
                       const DnCalTime *new_start, const DnCalTime *new_end, const char *prefix, DnTime now, int tzoff)
{
  DnBuf ics, subj;
  int r;
  if (!ev->org_addr || !*ev->org_addr || !c->from.addr) return DN_EINVAL;
  dn_buf_init(&ics);
  if ((r = dn_itip_reply(ev, c->from.addr, c->from.name, partstat, comment, new_start, new_end, now, &ics))) { dn_buf_free(&ics); return r; }
  dn_buf_init(&subj);
  dn_buf_adds(&subj, prefix ? prefix : "");
  dn_buf_adds(&subj, ev->summary ? ev->summary : "");
  if (subj.oom || dn_addrlist_add(&c->to, ev->org_name ? ev->org_name : "", ev->org_addr) ||
      dn_compose_set(&c->subject, dn_buf_str(&subj)) || dn_compose_set(&c->text, comment ? comment : "") ||
      dn_compose_set(&c->calendar_method, new_start ? "COUNTER" : "REPLY")) r = DN_ENOMEM;
  dn_buf_free(&subj);
  if (!r) {
    dn_free(c->calendar);
    if (!(c->calendar = dn_buf_take(&ics))) r = DN_ENOMEM;
  }
  dn_buf_free(&ics);
  c->date = now;
  c->tzoff = tzoff;
  return r;
}
int dn_itip_request_mail(DnCompose *c, DnItem *ev, int method, const char *prefix, const char *text, DnTime now, int tzoff)
{
  DnBuf ics, subj;
  int r = DN_OK, i;
  if (method != DN_ITIP_REQUEST && method != DN_ITIP_CANCEL) return DN_EINVAL;
  if (!ev->natt || !c->from.addr) return DN_EINVAL;
  if (!ev->org_addr) {
    if (dn_item_set(&ev->org_addr, c->from.addr) || dn_item_set(&ev->org_name, c->from.name ? c->from.name : "")) return DN_ENOMEM;
  }
  if (method == DN_ITIP_CANCEL) { ev->status = DN_ST_CANCELLED; ev->seq++; }
  ev->stamp = now;
  for (i = 0; i < ev->natt && !r; i++) {
    if (!dn_casecmp(ev->att[i].addr, ev->org_addr)) continue;
    if (method == DN_ITIP_REQUEST && ev->att[i].partstat == DN_PS_NEEDS_ACTION && ev->att[i].role != DN_ROLE_NON) ev->att[i].rsvp = 1;
    r = dn_addrlist_add(&c->to, ev->att[i].name, ev->att[i].addr);
  }
  if (r) return r;
  dn_buf_init(&ics);
  dn_buf_init(&subj);
  dn_buf_adds(&subj, prefix ? prefix : "");
  dn_buf_adds(&subj, ev->summary ? ev->summary : "");
  if ((r = dn_ical_write(&ev, 1, method_names[method], NULL, &ics)) || subj.oom || dn_compose_set(&c->subject, dn_buf_str(&subj)) ||
      dn_compose_set(&c->text, text ? text : ev->description ? ev->description : "") || dn_compose_set(&c->calendar_method, method_names[method]))
    r = r ? r : DN_ENOMEM;
  if (!r) {
    dn_free(c->calendar);
    if (!(c->calendar = dn_buf_take(&ics))) r = DN_ENOMEM;
  }
  dn_buf_free(&ics);
  dn_buf_free(&subj);
  c->date = now;
  c->tzoff = tzoff;
  return r;
}

/* the copy of a meeting in any calendar of events */
static DnItem *find_any(DnCalSet *set, const char *uid, const DnCalTime *rid, DnCal **in)
{
  int i;
  for (i = 0; i < set->ncal; i++) {
    DnItem *x;
    if (set->cal[i]->kind != DN_CAL_EVENTS && set->cal[i]->kind != DN_CAL_TASKS) continue;
    if ((x = dn_cal_find(set->cal[i], uid, rid))) { *in = set->cal[i]; return x; }
  }
  return NULL;
}
static int replace_item(DnCal *c, DnItem *old, DnItem *it)
{
  int j;
  for (j = 0; j < c->n; j++)
    if (c->item[j] == old) {
      it->id = old->id;
      dn_item_free(old);
      c->item[j] = it;
      c->dirty = 1;
      return DN_OK;
    }
  return DN_ENOTFOUND;
}
int dn_itip_apply(DnCalSet *set, DnCal *cal, DnInvite *inv, const char *const *me, int nme, int partstat, DnTime now, int *what)
{
  DnItem *ev = inv->ev, *old;
  DnCal *in = cal;
  int i, r = DN_OK;
  *what = DN_ITIP_NONE;
  if (!ev || !ev->uid) return DN_OK;
  old = find_any(set, ev->uid, &ev->rid, &in);
  switch (inv->method) {
  case DN_ITIP_REQUEST: case DN_ITIP_PUBLISH: case DN_ITIP_ADD: case DN_ITIP_NONE:
    if (old && ev->seq < old->seq) return DN_OK;
    if (partstat == DN_PS_DECLINED) {
      if (old) { r = dn_cal_delete(set, in, old->id); *what = DN_ITIP_CANCEL; }
      return r;
    }
    for (i = 0; i < inv->cal.n && !r; i++) {
      DnItem *x = inv->cal.item[i], *copy, *was;
      DnCal *xin = old ? in : cal;
      int k;
      if (x != ev && (!x->uid || strcmp(x->uid, ev->uid))) continue;
      if (!(copy = dn_item_dup(x))) return DN_ENOMEM;
      if ((k = my_index(copy, me, nme)) >= 0) {
        DnAttendee *a = &copy->att[k];
        if (partstat != DN_PS_NEEDS_ACTION) { a->partstat = partstat; a->rsvp = 0; }
        if (a->partstat == DN_PS_NEEDS_ACTION || a->partstat == DN_PS_TENTATIVE) copy->busy = DN_BUSY_TENTATIVE;
        else if (a->partstat == DN_PS_ACCEPTED && copy->busy == DN_BUSY_TENTATIVE) copy->busy = DN_BUSY_BUSY;   /* Outlook sends invitations "tentative" */
      }
      copy->modified = now;
      if ((was = dn_cal_find(xin, copy->uid, &copy->rid))) r = replace_item(xin, was, copy);
      else r = dn_cal_put(set, xin, copy, now, NULL);
    }
    *what = old ? DN_ITIP_REQUEST : DN_ITIP_ADD;
    return r;
  case DN_ITIP_REPLY:
    if (!old) {
      /* a reply about one occurrence when only the series is here */
      DnCalTime none;
      memset(&none, 0, sizeof none);
      if (!(old = find_any(set, ev->uid, &none, &in))) return DN_OK;
    }
    for (i = 0; i < ev->natt; i++) {
      DnAttendee *a = dn_item_attendee(old, ev->att[i].addr);
      if (a) { a->partstat = ev->att[i].partstat; a->rsvp = 0; *what = DN_ITIP_REPLY; }
    }
    if (*what) in->dirty = 1;
    return DN_OK;
  case DN_ITIP_CANCEL:
    if (!old && ev->rid.kind != DN_CT_NONE) {
      DnCalTime none;
      DnItem *master;
      memset(&none, 0, sizeof none);
      if ((master = find_any(set, ev->uid, &none, &in))) {
        r = dn_cal_delete_occurrence(set, in, master, ev->rid, now);
        *what = DN_ITIP_CANCEL;
      }
      return r;
    }
    if (!old || ev->seq < old->seq) return DN_OK;
    old->status = DN_ST_CANCELLED;
    old->busy = DN_BUSY_FREE;
    old->seq = ev->seq;
    dn_cal_changed(set, in, old, now);
    *what = DN_ITIP_CANCEL;
    return DN_OK;
  case DN_ITIP_COUNTER:
    *what = old ? DN_ITIP_COUNTER : DN_ITIP_NONE;
    return DN_OK;
  default:
    return DN_OK;
  }
}

int dn_itip_send(DnStore *st, u32 account, DnCompose *c, u32 *id)
{
  if (!c->calendar || !c->to.n) return DN_EINVAL;
  return dn_outbox_add(st, account, c, id);
}
