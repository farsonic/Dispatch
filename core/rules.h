/*
 * rules.h - rules as MailCraft has them: conditions (from, to, subject, body, has an attachment,
 * importance; all must match) and actions (move or copy to a folder, categorize, flag, mark read,
 * set importance, delete), "stop processing more rules", for one account or all, run on new mail
 * or on demand. Kept in store.txt as [rule N] sections:
 *
 *   name=From the boss   enabled=1   stop=0   account=0
 *   if.1=from:boss@example.com   if.2=attachment   if.3=importance:high
 *   then.1=move:12   then.2=categorize:Red category   then.3=read   then.4=importance:low
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_RULES_H
#define DN_RULES_H

#include "store.h"

enum { DN_RC_FROM, DN_RC_TO, DN_RC_SUBJECT, DN_RC_BODY, DN_RC_ATTACH, DN_RC_IMPORTANCE, DN_RC_COUNT };
enum { DN_RA_MOVE, DN_RA_COPY, DN_RA_CATEGORIZE, DN_RA_FLAG, DN_RA_READ, DN_RA_IMPORTANCE, DN_RA_DELETE, DN_RA_COUNT };

typedef struct DnRuleCond { int kind; char *text; int imp; } DnRuleCond;
typedef struct DnRuleAct { int kind; u32 folder; char *text; int imp; } DnRuleAct;
typedef struct DnRule {
  u32 id;
  char *name;
  int enabled, stop;
  u32 account;                /* 0: every account */
  DnRuleCond *c; int nc;
  DnRuleAct *a; int na;
} DnRule;
typedef struct DnRules { DnRule *r; int n; } DnRules;

int  dn_rules_load(DnStore *s, DnRules *out);      /* from the store's [rule] sections */
int  dn_rules_save(DnStore *s, const DnRules *rs); /* back into them (store.txt is written at the next save) */
void dn_rules_free(DnRules *rs);
DnRule *dn_rule_add(DnRules *rs, const char *name);              /* enabled, no conditions yet */
int  dn_rule_remove(DnRules *rs, u32 id);
int  dn_rule_cond(DnRule *r, int kind, const char *text, int imp);
int  dn_rule_act(DnRule *r, int kind, u32 folder, const char *text, int imp);

/* body: the message's text if a condition needs it (NULL: its preview is used) */
int  dn_rule_matches(const DnRule *r, const DnMsg *m, const char *body, u32 account);
int  dn_rules_want_body(const DnRules *rs);

/* what applying rules did to one message */
typedef struct DnRuleResult { u32 folder, id; int matched; int deleted; } DnRuleResult;
/* run the rules on message id of folder f, in order, until one says stop. "Delete" moves it to
   the account's Deleted Items (as Outlook's rules do). res tells where the message is now. (round
   4) Moves, copies, flags and deletions go through the IMAP journal (dn_imap_move ...), so on a
   server's folder they reach the server at the next sync */
int  dn_rules_apply(DnStore *s, const DnRules *rs, DnFolder *f, u32 id, const char *body, DnRuleResult *res);

/* "When from contains "boss" and it has an attachment: move it to a folder, flag it" (English) */
char *dn_rule_describe(const DnRule *r);

#endif
