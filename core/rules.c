/* rules.c - see rules.h. MailCraft's rules (crates/model/src/rule.rs; see Licenses.txt) in C.
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "rules.h"
#include "charset.h"
#include "imap.h"

static const char *const cond_names[DN_RC_COUNT] = { "from", "to", "subject", "body", "attachment", "importance" };
static const char *const act_names[DN_RA_COUNT] = { "move", "copy", "categorize", "flag", "read", "importance", "delete" };
static const char *const imp_names[3] = { "normal", "low", "high" };

static int imp_id(const char *v)
{
  int i;
  for (i = 0; i < 3; i++) if (!dn_casecmp(v, imp_names[i])) return i;
  return DN_IMP_NORMAL;
}

void dn_rules_free(DnRules *rs)
{
  int i, k;
  for (i = 0; i < rs->n; i++) {
    DnRule *r = &rs->r[i];
    dn_free(r->name);
    for (k = 0; k < r->nc; k++) dn_free(r->c[k].text);
    for (k = 0; k < r->na; k++) dn_free(r->a[k].text);
    dn_free(r->c);
    dn_free(r->a);
  }
  dn_free(rs->r);
  rs->r = NULL;
  rs->n = 0;
}

DnRule *dn_rule_add(DnRules *rs, const char *name)
{
  DnRule *nr = (DnRule *)dn_realloc(rs->r, (size_t)(rs->n + 1) * sizeof *nr), *r;
  u32 id = 1;
  int i;
  if (!nr) return NULL;
  rs->r = nr;
  for (i = 0; i < rs->n; i++) if (rs->r[i].id >= id) id = rs->r[i].id + 1;
  r = &rs->r[rs->n];
  memset(r, 0, sizeof *r);
  if (!(r->name = dn_strdup(name ? name : ""))) return NULL;
  r->id = id;
  r->enabled = 1;
  rs->n++;
  return r;
}

int dn_rule_remove(DnRules *rs, u32 id)
{
  int i, k;
  for (i = 0; i < rs->n; i++)
    if (rs->r[i].id == id) {
      DnRule *r = &rs->r[i];
      dn_free(r->name);
      for (k = 0; k < r->nc; k++) dn_free(r->c[k].text);
      for (k = 0; k < r->na; k++) dn_free(r->a[k].text);
      dn_free(r->c);
      dn_free(r->a);
      memmove(rs->r + i, rs->r + i + 1, (size_t)(rs->n - i - 1) * sizeof *rs->r);
      rs->n--;
      return DN_OK;
    }
  return DN_ENOTFOUND;
}

int dn_rule_cond(DnRule *r, int kind, const char *text, int imp)
{
  DnRuleCond *n = (DnRuleCond *)dn_realloc(r->c, (size_t)(r->nc + 1) * sizeof *n);
  if (!n) return DN_ENOMEM;
  r->c = n;
  n[r->nc].kind = kind;
  n[r->nc].imp = imp;
  if (!(n[r->nc].text = dn_strdup(text ? text : ""))) return DN_ENOMEM;
  r->nc++;
  return DN_OK;
}

int dn_rule_act(DnRule *r, int kind, u32 folder, const char *text, int imp)
{
  DnRuleAct *n = (DnRuleAct *)dn_realloc(r->a, (size_t)(r->na + 1) * sizeof *n);
  if (!n) return DN_ENOMEM;
  r->a = n;
  n[r->na].kind = kind;
  n[r->na].folder = folder;
  n[r->na].imp = imp;
  if (!(n[r->na].text = dn_strdup(text ? text : ""))) return DN_ENOMEM;
  r->na++;
  return DN_OK;
}

int dn_rules_load(DnStore *s, DnRules *out)
{
  int i, k, r = DN_OK;
  out->r = NULL;
  out->n = 0;
  for (i = 0; i < s->nsec && r == DN_OK; i++) {
    DnSection *sec = &s->sec[i];
    DnRule *ru;
    if (strcmp(sec->type, "rule")) continue;
    if (!(ru = dn_rule_add(out, dn_kv_get(&sec->kv, "name")))) { r = DN_ENOMEM; break; }
    ru->id = sec->id;
    ru->enabled = (int)dn_kv_int(&sec->kv, "enabled", 1);
    ru->stop = (int)dn_kv_int(&sec->kv, "stop", 0);
    ru->account = (u32)dn_kv_int(&sec->kv, "account", 0);
    for (k = 0; k < sec->kv.n && r == DN_OK; k++) {
      const char *key = sec->kv.k[k], *v = sec->kv.v[k], *colon = strchr(v, ':');
      char name[16];
      size_t nl = colon ? (size_t)(colon - v) : strlen(v);
      int j;
      if (nl >= sizeof name) continue;
      memcpy(name, v, nl);
      name[nl] = 0;
      if (!strncmp(key, "if.", 3)) {
        for (j = 0; j < DN_RC_COUNT; j++) if (!strcmp(name, cond_names[j])) break;
        if (j == DN_RC_COUNT) { ru->enabled = 0; continue; }    /* a condition this version doesn't know: off, as MailCraft does */
        r = dn_rule_cond(ru, j, colon ? colon + 1 : "", j == DN_RC_IMPORTANCE ? imp_id(colon ? colon + 1 : "") : 0);
      } else if (!strncmp(key, "then.", 5)) {
        for (j = 0; j < DN_RA_COUNT; j++) if (!strcmp(name, act_names[j])) break;
        if (j == DN_RA_COUNT) { ru->enabled = 0; continue; }
        r = dn_rule_act(ru, j, (j == DN_RA_MOVE || j == DN_RA_COPY) && colon ? (u32)strtoul(colon + 1, NULL, 10) : 0,
                        j == DN_RA_CATEGORIZE && colon ? colon + 1 : "", j == DN_RA_IMPORTANCE ? imp_id(colon ? colon + 1 : "") : 0);
      }
    }
  }
  if (r) dn_rules_free(out);
  return r;
}

int dn_rules_save(DnStore *s, const DnRules *rs)
{
  int i, k;
  char key[24], val[40];
  dn_sections_clear(s, "rule");
  for (i = 0; i < rs->n; i++) {
    const DnRule *r = &rs->r[i];
    DnSection *sec = dn_section_add(s, "rule", r->id);
    DnBuf b;
    if (!sec) return DN_ENOMEM;
    dn_kv_set(&sec->kv, "name", r->name);
    dn_kv_setint(&sec->kv, "enabled", r->enabled);
    dn_kv_setint(&sec->kv, "stop", r->stop);
    dn_kv_setint(&sec->kv, "account", (long)r->account);
    for (k = 0; k < r->nc; k++) {
      dn_buf_init(&b);
      sprintf(key, "if.%d", k + 1);
      dn_buf_adds(&b, cond_names[r->c[k].kind]);
      if (r->c[k].kind == DN_RC_IMPORTANCE) dn_buf_printf(&b, ":%s", imp_names[r->c[k].imp >= 0 && r->c[k].imp < 3 ? r->c[k].imp : 0]);
      else if (r->c[k].kind != DN_RC_ATTACH) { dn_buf_addc(&b, ':'); dn_buf_adds(&b, r->c[k].text); }
      if (b.oom || dn_kv_set(&sec->kv, key, dn_buf_str(&b))) { dn_buf_free(&b); return DN_ENOMEM; }
      dn_buf_free(&b);
    }
    for (k = 0; k < r->na; k++) {
      const DnRuleAct *a = &r->a[k];
      dn_buf_init(&b);
      sprintf(key, "then.%d", k + 1);
      dn_buf_adds(&b, act_names[a->kind]);
      if (a->kind == DN_RA_MOVE || a->kind == DN_RA_COPY) { sprintf(val, ":%u", a->folder); dn_buf_adds(&b, val); }
      else if (a->kind == DN_RA_CATEGORIZE) { dn_buf_addc(&b, ':'); dn_buf_adds(&b, a->text); }
      else if (a->kind == DN_RA_IMPORTANCE) dn_buf_printf(&b, ":%s", imp_names[a->imp >= 0 && a->imp < 3 ? a->imp : 0]);
      if (b.oom || dn_kv_set(&sec->kv, key, dn_buf_str(&b))) { dn_buf_free(&b); return DN_ENOMEM; }
      dn_buf_free(&b);
    }
  }
  dn_store_touch(s);
  return DN_OK;
}

/* text contains part, case ignored (ASCII) and accents too (dn_fold) */
static int contains(const char *text, const char *part)
{
  DnBuf a, b;
  int hit;
  if (!part[0]) return 1;
  dn_buf_init(&a);
  dn_buf_init(&b);
  dn_fold(text, strlen(text), &a);
  dn_fold(part, strlen(part), &b);
  hit = strstr(dn_buf_str(&a), dn_buf_str(&b)) != NULL;
  dn_buf_free(&a);
  dn_buf_free(&b);
  return hit;
}

int dn_rule_matches(const DnRule *r, const DnMsg *m, const char *body, u32 account)
{
  int k;
  if (!r->enabled || !r->nc) return 0;
  if (r->account && r->account != account) return 0;
  for (k = 0; k < r->nc; k++) {
    const DnRuleCond *c = &r->c[k];
    int hit = 0;
    switch (c->kind) {
    case DN_RC_FROM: hit = contains(m->from_addr, c->text) || contains(m->from_name, c->text); break;
    case DN_RC_TO: hit = contains(m->rcpt, c->text); break;
    case DN_RC_SUBJECT: hit = contains(m->subject, c->text); break;
    case DN_RC_BODY: hit = contains(body ? body : m->preview, c->text); break;
    case DN_RC_ATTACH: hit = (m->flags & MF_ATTACH) != 0; break;
    case DN_RC_IMPORTANCE: hit = DN_MSG_IMP(m) == c->imp; break;
    }
    if (!hit) return 0;
  }
  return 1;
}

int dn_rules_want_body(const DnRules *rs)
{
  int i, k;
  for (i = 0; i < rs->n; i++) for (k = 0; k < rs->r[i].nc; k++) if (rs->r[i].c[k].kind == DN_RC_BODY) return 1;
  return 0;
}

int dn_rules_apply(DnStore *s, const DnRules *rs, DnFolder *f, u32 id, const char *body, DnRuleResult *res)
{
  int i, k, r = DN_OK;
  DnFolder *cur = f;
  res->folder = f->id;
  res->id = id;
  res->matched = 0;
  res->deleted = 0;
  if ((r = dn_folder_load(s, f))) return r;
  for (i = 0; i < rs->n && r == DN_OK; i++) {
    const DnRule *ru = &rs->r[i];
    DnMsg *m = dn_msg_get(cur, res->id);
    if (!m) return DN_ENOTFOUND;
    if (!dn_rule_matches(ru, m, body, cur->account)) continue;
    res->matched++;
    for (k = 0; k < ru->na && r == DN_OK; k++) {
      const DnRuleAct *a = &ru->a[k];
      DnFolder *to;
      m = dn_msg_get(cur, res->id);
      if (!m) break;
      switch (a->kind) {
      case DN_RA_MOVE:
        if ((to = dn_folder_get(s, a->folder)) && to != cur) {
          u32 nid;
          if ((r = dn_imap_move(s, cur, res->id, to, &nid)) == DN_OK) { cur = to; res->folder = to->id; res->id = nid; }
        }
        break;
      case DN_RA_COPY:
        if ((to = dn_folder_get(s, a->folder)) && to != cur) r = dn_imap_copy(s, cur, res->id, to, NULL);
        break;
      case DN_RA_CATEGORIZE: {
        int c = dn_cat_find(s, a->text);
        if (c < 0) c = dn_cat_add(s, a->text, 0x808080);
        if (c >= 0) r = dn_msg_set_cats(s, cur, res->id, m->cats | (1u << c));
        break;
      }
      case DN_RA_FLAG: r = dn_imap_set_flags(s, cur, res->id, MF_FLAGGED, MF_COMPLETE); break;
      case DN_RA_READ: r = dn_imap_set_flags(s, cur, res->id, MF_READ, 0); break;
      case DN_RA_IMPORTANCE: r = dn_msg_set_importance(s, cur, res->id, a->imp); break;
      case DN_RA_DELETE:
        to = dn_folder_of_kind(s, cur->account, FK_DELETED);
        if (to && to != cur) {
          u32 nid;
          if ((r = dn_imap_move(s, cur, res->id, to, &nid)) == DN_OK) { cur = to; res->folder = to->id; res->id = nid; res->deleted = 1; }
        } else if (!to) { r = dn_imap_folder_synced(s, cur) ? dn_imap_delete(s, cur, res->id) : dn_msg_delete(s, cur, res->id); res->deleted = 1; return r; }
        break;
      }
    }
    if (ru->stop) break;
  }
  return r;
}

char *dn_rule_describe(const DnRule *r)
{
  DnBuf b;
  int k;
  dn_buf_init(&b);
  dn_buf_adds(&b, "When ");
  for (k = 0; k < r->nc; k++) {
    const DnRuleCond *c = &r->c[k];
    if (k) dn_buf_adds(&b, " and ");
    switch (c->kind) {
    case DN_RC_FROM: dn_buf_printf(&b, "from contains \"%s\"", c->text); break;
    case DN_RC_TO: dn_buf_printf(&b, "sent to \"%s\"", c->text); break;
    case DN_RC_SUBJECT: dn_buf_printf(&b, "subject contains \"%s\"", c->text); break;
    case DN_RC_BODY: dn_buf_printf(&b, "body contains \"%s\"", c->text); break;
    case DN_RC_ATTACH: dn_buf_adds(&b, "it has an attachment"); break;
    case DN_RC_IMPORTANCE: dn_buf_printf(&b, "importance is %s", imp_names[c->imp >= 0 && c->imp < 3 ? c->imp : 0]); break;
    }
  }
  dn_buf_adds(&b, ": ");
  for (k = 0; k < r->na; k++) {
    const DnRuleAct *a = &r->a[k];
    if (k) dn_buf_adds(&b, ", ");
    switch (a->kind) {
    case DN_RA_MOVE: dn_buf_adds(&b, "move it to a folder"); break;
    case DN_RA_COPY: dn_buf_adds(&b, "copy it to a folder"); break;
    case DN_RA_CATEGORIZE: dn_buf_printf(&b, "categorize it as \"%s\"", a->text); break;
    case DN_RA_FLAG: dn_buf_adds(&b, "flag it"); break;
    case DN_RA_READ: dn_buf_adds(&b, "mark it as read"); break;
    case DN_RA_IMPORTANCE: dn_buf_printf(&b, "set importance to %s", imp_names[a->imp >= 0 && a->imp < 3 ? a->imp : 0]); break;
    case DN_RA_DELETE: dn_buf_adds(&b, "delete it"); break;
    }
  }
  if (r->stop) dn_buf_adds(&b, "; stop processing more rules");
  return dn_buf_take(&b);
}
