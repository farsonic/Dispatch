/*
 * dialogs.c - Dispatch's dialogs, in the family's pattern (cs_dialog.c: MUI's own gadgets, OK and
 * Cancel at the bottom right, Esc cancels, each fits 640x480): Options, Account Settings (and Add
 * Account), Rules and Alerts with the rule editor, Categories, the folder chooser (Move Items, Copy
 * Items, Go to Folder), Folder Properties, View Source, Signatures, Junk E-mail Options, a day
 * chooser (Follow Up's Custom, Add Reminder, Go to Date, Delay Delivery), the password prompt
 * (kept in memory for the session only, never written), a message in a window of its own, About.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "draw.h"
#include "lang.h"
#include "proto_ui.h"
#include "cs_classes.h"
#include "cs_dialog.h"
#include "cs_theme.h"
#include "cs_util.h"
#include "cs_lang.h"
#include "../core/dav.h"
#include "../core/charset.h"
#include "../core/datetime.h"
#include "../core/rules.h"
#include "../core/header.h"
#include "../core/summary.h"
#include "../core/autoconf.h"
#include "../core/junk.h"
#include "../core/autoreply.h"
#include "cs_jobs.h"

extern DnTime dp_now(void);
extern int dp_tzoff(void);
enum { D_NEW = 70, D_EDIT, D_DELETE, D_UP, D_DOWN, D_RUN, D_TOGGLE, D_RENAME, D_TEST, D_LIST, D_REPLY, D_REPLYALL, D_FORWARD };
static const ULONG ends_ok[] = { CS_ID_OK, 0 };

static void to_l1(const char *u, char *out, int cap) { DnBuf b; dn_buf_init(&b); dn_utf8_to_latin1(u ? u : "", u ? strlen(u) : 0, &b); cs_strlcpy(out, dn_buf_str(&b), (size_t)cap); dn_buf_free(&b); }
static char *to_utf8(const char *l1) { DnBuf b; dn_buf_init(&b); dn_latin1_to_utf8(l1 ? l1 : "", l1 ? strlen(l1) : 0, &b); return dn_buf_take(&b); }
static const char *str_of(Object *o) { const char *s = (const char *)cs_get(o, MUIA_String_Contents); return s ? s : ""; }
/* a note under a dialog's gadgets, wrapped so the dialog stays inside 640 pixels */
static Object *note(const char *english)
{
  static char w[8][400];
  static int k;
  char *b = w[k++ & 7];
  cs_wrap(tr(english), b, sizeof w[0], 66);
  return TextObject, MUIA_Text_Contents, (ULONG)b, MUIA_Font, cs_dialog_font() ? (ULONG)cs_dialog_font() : (ULONG)MUIV_Font_Tiny, End;
}
static Object *string_l1(const char *utf8, int max) { char b[400]; to_l1(utf8, b, sizeof b); return cs_string(b, max); }
static Object *list_object(Object **list, const char *height)
{
  return ListviewObject, MUIA_Listview_List, *list = ListObject, InputListFrame,
    MUIA_List_ConstructHook, MUIV_List_ConstructHook_String, MUIA_List_DestructHook, MUIV_List_DestructHook_String, End,
    MUIA_CycleChain, 1, MUIA_FixHeightTxt, (ULONG)height, End;
}
static Object *button_id(const char *label, ULONG id)
{
  Object *b = CsButton(tr(label));
  if (b) DoMethod(b, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, id);
  return b;
}

/* ---------------------------------------------------------------- Options */
void dlg_options(void)
{
  static const char *const views[] = { "Compact", "Single", "Preview", NULL };
  static const char *const panes[] = { "Right", "Bottom", "Off", NULL };
  static const char *const previews[] = { "1 Line", "2 Lines", "3 Lines", NULL };
  static const char *langs[UI_NLANG + 1];
  Object *w, *lang, *dark, *large, *tips, *view, *pane, *prev, *conv, *grp, *dens, *simp, *mark, *flowed, *sync;
  int i, oldlang = lang_current();
  long mins = 0;
  for (i = 0; i < UI_NLANG; i++) langs[i] = ui_languages[i];
  langs[i] = NULL;
  if (ui.store->nacc) mins = dn_kv_int(&ui.store->acc[0]->kv, "sync.minutes", 10);
  w = cs_dialog_window("Dispatch Options", VGroup,
    Child, CsTitle(tr("General")),
    Child, ColGroup(2),
      Child, CsLabel(tr("Language:"), 0), Child, lang = CycleObject, MUIA_Cycle_Entries, (ULONG)langs, MUIA_Cycle_Active, oldlang, MUIA_CycleChain, 1, End,
    End,
    Child, cs_check("Dark theme", prefs.dark, &dark),
    Child, cs_check("Larger interface text (after a restart)", prefs.large, &large),
    Child, cs_check("Show help bubbles", prefs.tips, &tips),
    Child, cs_check("Simplified Ribbon", prefs.simplified, &simp),
    Child, CsTitle(tr("Mail")),
    Child, ColGroup(2),
      Child, CsLabel(tr("Message list:"), 0), Child, view = cs_cycle(views),
      Child, CsLabel(tr("Message Preview:"), 0), Child, prev = cs_cycle(previews),
      Child, CsLabel(tr("Reading Pane:"), 0), Child, pane = cs_cycle(panes),
      Child, CsLabel(tr("Check for mail every (minutes):"), 0), Child, sync = cs_string("", 4),
    End,
    Child, cs_check("Show as Conversations", prefs.convs, &conv),
    Child, cs_check("Show in Groups", prefs.groups, &grp),
    Child, cs_check("Use Tighter Spacing", prefs.density, &dens),
    Child, cs_check("Mark items as read when viewed in the Reading Pane", prefs.markread, &mark),
    Child, cs_check("Send plain text as format=flowed", prefs.flowed, &flowed),
  End, NULL);
  if (!w) return;
  set(view, MUIA_Cycle_Active, prefs.view);
  set(prev, MUIA_Cycle_Active, prefs.preview > 0 ? prefs.preview - 1 : 0);
  set(pane, MUIA_Cycle_Active, prefs.readpane);
  { char b[12]; snprintf(b, sizeof b, "%ld", mins); set(sync, MUIA_String_Contents, (ULONG)b); set(sync, MUIA_String_Accept, (ULONG)"0123456789"); }
  if (cs_run_modal(w, ends_ok, NULL) == CS_ID_OK) {
    int l = (int)cs_get(lang, MUIA_Cycle_Active);
    prefs.dark = (int)cs_get(dark, MUIA_Selected); prefs.large = (int)cs_get(large, MUIA_Selected); prefs.tips = (int)cs_get(tips, MUIA_Selected);
    prefs.simplified = (int)cs_get(simp, MUIA_Selected);
    prefs.view = (int)cs_get(view, MUIA_Cycle_Active); prefs.preview = (int)cs_get(prev, MUIA_Cycle_Active) + 1; prefs.readpane = (int)cs_get(pane, MUIA_Cycle_Active);
    prefs.convs = (int)cs_get(conv, MUIA_Selected); prefs.groups = (int)cs_get(grp, MUIA_Selected); prefs.density = (int)cs_get(dens, MUIA_Selected);
    prefs.markread = (int)cs_get(mark, MUIA_Selected); prefs.flowed = (int)cs_get(flowed, MUIA_Selected);
    cs_tips = prefs.tips;
    cs_theme_set_dark(prefs.dark);
    for (i = 0; i < ui.store->nacc; i++) dn_kv_setint(&ui.store->acc[i]->kv, "sync.minutes", atol(str_of(sync)));
    dn_store_touch(ui.store); dn_store_save(ui.store);
    if (l != oldlang) {
      lang_set(l);
      cs_ask("_OK", "%s", tr("The menus and windows change language the next time Dispatch starts; the ribbon and panes change now."));
    }
    prefs_write();
  }
  MUI_DisposeObject(w);
  cs_redraw_window();
}

/* ---------------------------------------------------------------- Account Settings */
static const char *const kinds[] = { "IMAP", "POP3", "On This Computer only", NULL };
static const char *const secs[] = { "SSL/TLS", "STARTTLS", NULL };
static const char *tls_name(int i) { return i == 1 ? "starttls" : "tls"; }
static int tls_index(const char *v) { return v && !strcmp(v, "starttls") ? 1 : 0; }
static void test_each(ULONG id);
static DnAccount *testing;
static Object *t_fields[16];
static void test_each(ULONG id)
{
  if (id != D_TEST || !testing) return;
  {
    char rep[300];
    cs_job_begin("Test Account Settings");
    ui_test_account(ui.store, testing, rep, sizeof rep);
    cs_job_end();
    if (rep[0]) cs_ask("_OK", "%s", rep);
  }
}
int dlg_account(DnAccount *a, int adding)
{
  Object *w, *name, *addr, *full, *kind, *ihost, *iport, *isec, *iuser, *ohost, *oport, *osec, *ouser, *verify, *leave, *days, *dhost, *duser;
  const char *pre;
  int k, changed = 0;
  DnAccount tmp;
  if (!a && !adding) return 0;
  memset(&tmp, 0, sizeof tmp);
  if (!a) { tmp.kind = DN_ACC_IMAP; a = &tmp; }
  pre = a->kind == DN_ACC_POP3 ? "pop3" : "imap";
  {
    char key[32];
    w = cs_dialog_window3(adding ? "Add Account" : "Account Settings", VGroup,
      Child, ColGroup(2),
        Child, CsLabel(tr("Your name:"), 0), Child, full = string_l1(a->fullname, 100),
        Child, CsLabel(tr("Email address:"), 0), Child, addr = string_l1(a->address, 200),
        Child, CsLabel(tr("Account name:"), 0), Child, name = string_l1(a->name, 100),
        Child, CsLabel(tr("Account type:"), 0), Child, kind = cs_cycle(kinds),
      End,
      Child, CsTitle(tr("Incoming mail")),
      Child, ColGroup(4),
        Child, CsLabel(tr("Server:"), 0), Child, ihost = string_l1((snprintf(key, sizeof key, "%s.host", pre), dn_kv_get(&a->kv, key)), 200),
        Child, CsLabel(tr("Port:"), 0), Child, iport = string_l1((snprintf(key, sizeof key, "%s.port", pre), dn_kv_get(&a->kv, key)), 6),
        Child, CsLabel(tr("User name:"), 0), Child, iuser = string_l1((snprintf(key, sizeof key, "%s.user", pre), dn_kv_get(&a->kv, key)), 200),
        Child, CsLabel(tr("Encryption:"), 0), Child, isec = cs_cycle(secs),
      End,
      Child, CsTitle(tr("Outgoing mail (SMTP)")),
      Child, ColGroup(4),
        Child, CsLabel(tr("Server:"), 0), Child, ohost = string_l1(dn_kv_get(&a->kv, "smtp.host"), 200),
        Child, CsLabel(tr("Port:"), 0), Child, oport = string_l1(dn_kv_get(&a->kv, "smtp.port"), 6),
        Child, CsLabel(tr("User name:"), 0), Child, ouser = string_l1(dn_kv_get(&a->kv, "smtp.user"), 200),
        Child, CsLabel(tr("Encryption:"), 0), Child, osec = cs_cycle(secs),
      End,
      Child, CsTitle(tr("Calendars and contacts (CalDAV, CardDAV)")),
      Child, ColGroup(4),
        Child, CsLabel(tr("Server:"), 0), Child, dhost = string_l1(dn_kv_get(&a->kv, "dav.url"), 200),
        Child, CsLabel(tr("User name:"), 0), Child, duser = string_l1(dn_kv_get(&a->kv, "dav.user"), 200),
      End,
      Child, ColGroup(2),
        Child, CsLabel(tr("Keep mail offline (days, 0: all):"), 0), Child, days = string_l1("", 5),
      End,
      Child, cs_check("Leave a copy of messages on the server (POP3)", (int)dn_kv_int(&a->kv, "pop3.leave", 1), &leave),
      Child, cs_check("Check the server's certificate", (int)dn_kv_int(&a->kv, "tls.verify", 1), &verify),
      Child, note("For a known provider the address is enough: leave the servers empty. Calendars and contacts: the server's name or https:// address, synced at Send/Receive."),
      Child, note("Dispatch always connects with TLS or STARTTLS, and asks for passwords once a session: they are never written to disk."),
    End, NULL, "_Test Account Settings...");
  }
  if (!w) return 0;
  set(kind, MUIA_Cycle_Active, a->kind == DN_ACC_POP3 ? 1 : a->kind == DN_ACC_LOCAL ? 2 : 0);
  { char key[32]; snprintf(key, sizeof key, "%s.tls", pre); set(isec, MUIA_Cycle_Active, tls_index(dn_kv_get(&a->kv, key))); }
  set(osec, MUIA_Cycle_Active, tls_index(dn_kv_get(&a->kv, "smtp.tls")));
  { char b[12]; snprintf(b, sizeof b, "%ld", dn_kv_int(&a->kv, "sync.days", 0)); set(days, MUIA_String_Contents, (ULONG)b); }
  set(iport, MUIA_String_Accept, (ULONG)"0123456789"); set(oport, MUIA_String_Accept, (ULONG)"0123456789"); set(days, MUIA_String_Accept, (ULONG)"0123456789");
  {
    static const ULONG ends[] = { CS_ID_OK, CS_ID_EXTRA, 0 };
    ULONG r;
    t_fields[0] = NULL;
    for (;;) {
      r = cs_run_modal(w, ends, NULL);
      if (r != CS_ID_OK && r != CS_ID_EXTRA) break;
      k = (int)cs_get(kind, MUIA_Cycle_Active);
      if (!str_of(addr)[0] && k != 2) { cs_ask("_OK", "%s", tr("Type the account's e-mail address.")); continue; }
      if (a == &tmp && k != 2 && !str_of(ihost)[0] && !str_of(ohost)[0]) {
        /* only the address: the provider's servers, if Dispatch knows them (core/autoconf.c) */
        DnAutoconf ac;
        char *ad = to_utf8(str_of(addr)), *nm = to_utf8(str_of(name)[0] ? str_of(name) : str_of(addr)), *fu = to_utf8(str_of(full));
        DnAccount *na = NULL;
        int found = ad && dn_autoconf_builtin(ad, &ac) == DN_OK;
        if (found && !dn_account_setup(ui.store, nm ? nm : "", ad, fu ? fu : "", &ac, k == 1, &na) && na) {
          dn_kv_setint(&na->kv, "sync.days", atol(str_of(days)));
          dn_store_touch(ui.store); dn_store_save(ui.store);
          if (ac.oauth || ac.app_password) cs_ask("_OK", "%s", tr("This provider wants an app password (made in its web settings) in place of your usual password."));
          a = na; changed = 1;
        }
        dn_free(ad); dn_free(nm); dn_free(fu);
        if (changed) { if (r == CS_ID_EXTRA) { testing = a; test_each(D_TEST); testing = NULL; } break; }
        cs_ask("_OK", "%s", tr("Dispatch doesn't know this provider's servers: type the incoming and outgoing servers' names."));
        continue;
      }
      if (k != 2 && (!str_of(ihost)[0] || !str_of(ohost)[0])) { cs_ask("_OK", "%s", tr("Type the incoming and outgoing servers' names.")); continue; }
      if (a == &tmp) {
        char *nm = to_utf8(str_of(name)[0] ? str_of(name) : str_of(addr)), *ad = to_utf8(str_of(addr));
        a = dn_account_add(ui.store, k == 1 ? DN_ACC_POP3 : k == 2 ? DN_ACC_LOCAL : DN_ACC_IMAP, nm ? nm : "", ad ? ad : "");
        dn_free(nm); dn_free(ad);
        if (!a) { cs_ask("_OK", "%s", tr("The account could not be added.")); break; }
      } else {
        char *u;
        u = to_utf8(str_of(name)); if (u) { dn_free(a->name); a->name = u; }
        u = to_utf8(str_of(addr)); if (u) { dn_free(a->address); a->address = u; }
        a->kind = k == 1 ? DN_ACC_POP3 : k == 2 ? DN_ACC_LOCAL : DN_ACC_IMAP;
      }
      { char *u = to_utf8(str_of(full)); if (u) { dn_free(a->fullname); a->fullname = u; } }
      pre = a->kind == DN_ACC_POP3 ? "pop3" : "imap";
      {
        char key[32];
        long ip = atol(str_of(iport)), op = atol(str_of(oport));
        int is = (int)cs_get(isec, MUIA_Cycle_Active), os = (int)cs_get(osec, MUIA_Cycle_Active);
        /* the usual ports for what was chosen, when none was typed */
        if (!ip) ip = a->kind == DN_ACC_POP3 ? (is ? 110 : 995) : (is ? 143 : 993);
        if (!op) op = os ? 587 : 465;
        snprintf(key, sizeof key, "%s.host", pre); dn_kv_set(&a->kv, key, str_of(ihost));
        snprintf(key, sizeof key, "%s.port", pre); dn_kv_setint(&a->kv, key, ip);
        snprintf(key, sizeof key, "%s.user", pre); dn_kv_set(&a->kv, key, str_of(iuser)[0] ? str_of(iuser) : str_of(addr));
        snprintf(key, sizeof key, "%s.tls", pre); dn_kv_set(&a->kv, key, tls_name(is));
        dn_kv_set(&a->kv, "smtp.host", str_of(ohost)); dn_kv_setint(&a->kv, "smtp.port", op);
        dn_kv_set(&a->kv, "smtp.user", str_of(ouser)[0] ? str_of(ouser) : str_of(addr)); dn_kv_set(&a->kv, "smtp.tls", tls_name(os));
        dn_kv_setint(&a->kv, "tls.verify", (long)cs_get(verify, MUIA_Selected));
        dn_kv_setint(&a->kv, "pop3.leave", (long)cs_get(leave, MUIA_Selected));
        dn_kv_setint(&a->kv, "sync.days", atol(str_of(days)));
        {
          /* calendars and contacts: a new server is looked for again (its homes forgotten) */
          const char *old = dn_kv_get(&a->kv, "dav.url"), *nu = str_of(dhost);
          DnUrl u;
          if (nu[0] && dn_url_parse(nu, &u)) cs_ask("_OK", "%s", tr("The calendar server's address must be a name or an https:// address: it was left as it was."));
          else {
            if (strcmp(old ? old : "", nu)) { dn_kv_set(&a->kv, "dav.calhome", NULL); dn_kv_set(&a->kv, "dav.cardhome", NULL); }
            dn_kv_set(&a->kv, "dav.url", nu[0] ? nu : NULL);
            dn_kv_set(&a->kv, "dav.user", str_of(duser)[0] ? str_of(duser) : NULL);
          }
        }
      }
      if (!cs_get(verify, MUIA_Selected) && cs_ask("_Yes|_No", "%s", tr("Not checking the certificate lets anyone between you and the server read your mail and password. Really turn it off?")) != 1)
        dn_kv_setint(&a->kv, "tls.verify", 1);
      dn_store_touch(ui.store);
      dn_store_save(ui.store);
      changed = 1;
      if (r == CS_ID_EXTRA) { testing = a; test_each(D_TEST); testing = NULL; continue; }
      break;
    }
  }
  MUI_DisposeObject(w);
  return changed;
}

/* ---------------------------------------------------------------- Rules */
static const char *const imps[] = { "Normal", "Low", "High", NULL };
static int pick_index_of(u32 *ids, int n, u32 id) { int i; for (i = 0; i < n; i++) if (ids[i] == id) return i; return 0; }
/* the folder names for a cycle gadget (a list kept while the dialog is open) */
static u32 fids[200];
static char fnames[200][80];
static const char *fptrs[201];
static int nfolders(void)
{
  int n = fp_all_folders(ui.store, fids, 199), i;
  for (i = 0; i < n; i++) { fp_folder_path(ui.store, dn_folder_get(ui.store, fids[i]), fnames[i], sizeof fnames[i]); fptrs[i] = fnames[i]; }
  fptrs[n] = NULL;
  return n;
}
static u32 cids[DN_MAX_CATS];
static char cnames[DN_MAX_CATS][48];
static const char *cptrs[DN_MAX_CATS + 2];
static int ncats(void)
{
  int i, n = 0;
  for (i = 0; i < DN_MAX_CATS; i++) if (ui.store->cat[i].name) { to_l1(ui.store->cat[i].name, cnames[n], sizeof cnames[n]); cptrs[n] = cnames[n]; cids[n++] = (u32)i; }
  if (!n) { cs_strlcpy(cnames[0], tr("(none)"), sizeof cnames[0]); cptrs[0] = cnames[0]; cids[0] = 0; n = 1; }
  cptrs[n] = NULL;
  return n;
}
static const char *cond_text(const DnRule *r, int kind)
{
  int i;
  for (i = 0; i < r->nc; i++) if (r->c[i].kind == kind) return r->c[i].text ? r->c[i].text : "";
  return NULL;
}
static int cond_imp(const DnRule *r) { int i; for (i = 0; i < r->nc; i++) if (r->c[i].kind == DN_RC_IMPORTANCE) return r->c[i].imp; return -1; }
static const DnRuleAct *act_of(const DnRule *r, int kind) { int i; for (i = 0; i < r->na; i++) if (r->a[i].kind == kind) return &r->a[i]; return NULL; }
/* one rule edited: 1 if OK */
static int edit_rule(DnRule *r)
{
  Object *w, *name, *from, *to, *subj, *body, *att, *imp_on, *imp, *mv_on, *mv, *cp_on, *cp, *cat_on, *cat, *flag, *read, *ia_on, *ia, *del, *stop, *on;
  const DnRuleAct *a;
  int nf = nfolders(), nc = ncats(), ok, i;
  char t[4][200];
  to_l1(cond_text(r, DN_RC_FROM), t[0], sizeof t[0]); to_l1(cond_text(r, DN_RC_TO), t[1], sizeof t[1]);
  to_l1(cond_text(r, DN_RC_SUBJECT), t[2], sizeof t[2]); to_l1(cond_text(r, DN_RC_BODY), t[3], sizeof t[3]);
  w = cs_dialog_window("Edit Rule", VGroup,
    Child, ColGroup(2), Child, CsLabel(tr("Name:"), 0), Child, name = string_l1(r->name, 100), End,
    Child, CsTitle(tr("When a message arrives that has all of these")),
    Child, ColGroup(2),
      Child, CsLabel(tr("From contains:"), 0), Child, from = cs_string(t[0], 200),
      Child, CsLabel(tr("To or Cc contains:"), 0), Child, to = cs_string(t[1], 200),
      Child, CsLabel(tr("Subject contains:"), 0), Child, subj = cs_string(t[2], 200),
      Child, CsLabel(tr("Body contains:"), 0), Child, body = cs_string(t[3], 200),
    End,
    Child, HGroup, Child, cs_check("Has an attachment", cond_text(r, DN_RC_ATTACH) != NULL, &att),
      Child, cs_check("Importance is", cond_imp(r) >= 0, &imp_on), Child, imp = cs_cycle(imps), End,
    Child, CsTitle(tr("Do the following")),
    Child, ColGroup(2),
      Child, cs_check("Move it to", act_of(r, DN_RA_MOVE) != NULL, &mv_on), Child, mv = CycleObject, MUIA_Cycle_Entries, (ULONG)fptrs, MUIA_CycleChain, 1, End,
      Child, cs_check("Copy it to", act_of(r, DN_RA_COPY) != NULL, &cp_on), Child, cp = CycleObject, MUIA_Cycle_Entries, (ULONG)fptrs, MUIA_CycleChain, 1, End,
      Child, cs_check("Categorize it", act_of(r, DN_RA_CATEGORIZE) != NULL, &cat_on), Child, cat = CycleObject, MUIA_Cycle_Entries, (ULONG)cptrs, MUIA_CycleChain, 1, End,
      Child, cs_check("Set importance to", act_of(r, DN_RA_IMPORTANCE) != NULL, &ia_on), Child, ia = cs_cycle(imps),
    End,
    Child, HGroup, Child, cs_check("Flag it", act_of(r, DN_RA_FLAG) != NULL, &flag), Child, cs_check("Mark it as read", act_of(r, DN_RA_READ) != NULL, &read),
      Child, cs_check("Delete it", act_of(r, DN_RA_DELETE) != NULL, &del), End,
    Child, HGroup, Child, cs_check("Stop processing more rules", r->stop, &stop), Child, cs_check("Turn this rule on", r->enabled, &on), End,
  End, NULL);
  if (!w) return 0;
  if (cond_imp(r) >= 0) set(imp, MUIA_Cycle_Active, cond_imp(r));
  if ((a = act_of(r, DN_RA_MOVE))) set(mv, MUIA_Cycle_Active, pick_index_of(fids, nf, a->folder));
  if ((a = act_of(r, DN_RA_COPY))) set(cp, MUIA_Cycle_Active, pick_index_of(fids, nf, a->folder));
  if ((a = act_of(r, DN_RA_IMPORTANCE))) set(ia, MUIA_Cycle_Active, a->imp);
  if ((a = act_of(r, DN_RA_CATEGORIZE)) && a->text) { int c = dn_cat_find(ui.store, a->text); for (i = 0; i < nc; i++) if ((int)cids[i] == c) set(cat, MUIA_Cycle_Active, i); }
  ok = cs_run_modal(w, ends_ok, NULL) == CS_ID_OK;
  if (ok) {
    char *u;
    /* the rule made again from the gadgets */
    for (i = 0; i < r->nc; i++) dn_free(r->c[i].text);
    for (i = 0; i < r->na; i++) dn_free(r->a[i].text);
    r->nc = r->na = 0;
    if ((u = to_utf8(str_of(name)))) { dn_free(r->name); r->name = u; }
    if (str_of(from)[0]) { u = to_utf8(str_of(from)); dn_rule_cond(r, DN_RC_FROM, u, 0); dn_free(u); }
    if (str_of(to)[0]) { u = to_utf8(str_of(to)); dn_rule_cond(r, DN_RC_TO, u, 0); dn_free(u); }
    if (str_of(subj)[0]) { u = to_utf8(str_of(subj)); dn_rule_cond(r, DN_RC_SUBJECT, u, 0); dn_free(u); }
    if (str_of(body)[0]) { u = to_utf8(str_of(body)); dn_rule_cond(r, DN_RC_BODY, u, 0); dn_free(u); }
    if (cs_get(att, MUIA_Selected)) dn_rule_cond(r, DN_RC_ATTACH, "", 0);
    if (cs_get(imp_on, MUIA_Selected)) dn_rule_cond(r, DN_RC_IMPORTANCE, "", (int)cs_get(imp, MUIA_Cycle_Active));
    if (cs_get(mv_on, MUIA_Selected) && nf) dn_rule_act(r, DN_RA_MOVE, fids[cs_get(mv, MUIA_Cycle_Active)], NULL, 0);
    if (cs_get(cp_on, MUIA_Selected) && nf) dn_rule_act(r, DN_RA_COPY, fids[cs_get(cp, MUIA_Cycle_Active)], NULL, 0);
    if (cs_get(cat_on, MUIA_Selected) && ui.store->cat[cids[cs_get(cat, MUIA_Cycle_Active)]].name)
      dn_rule_act(r, DN_RA_CATEGORIZE, 0, ui.store->cat[cids[cs_get(cat, MUIA_Cycle_Active)]].name, 0);
    if (cs_get(ia_on, MUIA_Selected)) dn_rule_act(r, DN_RA_IMPORTANCE, 0, NULL, (int)cs_get(ia, MUIA_Cycle_Active));
    if (cs_get(flag, MUIA_Selected)) dn_rule_act(r, DN_RA_FLAG, 0, NULL, 0);
    if (cs_get(read, MUIA_Selected)) dn_rule_act(r, DN_RA_READ, 0, NULL, 0);
    if (cs_get(del, MUIA_Selected)) dn_rule_act(r, DN_RA_DELETE, 0, NULL, 0);
    r->stop = (int)cs_get(stop, MUIA_Selected);
    r->enabled = (int)cs_get(on, MUIA_Selected);
    if (!r->nc) cs_ask("_OK", "%s", tr("A rule without conditions applies to every message."));
  }
  MUI_DisposeObject(w);
  return ok;
}
static DnRules *rules_cur;
static Object *rules_list;
static void rules_fill(void)
{
  int i;
  DoMethod(rules_list, MUIM_List_Clear);
  for (i = 0; i < rules_cur->n; i++) {
    char *d = dn_rule_describe(&rules_cur->r[i]), l1[300], name[80], row[400];
    to_l1(d, l1, sizeof l1); to_l1(rules_cur->r[i].name, name, sizeof name);
    snprintf(row, sizeof row, "%s %s: %s", rules_cur->r[i].enabled ? "[x]" : "[ ]", name, l1);
    DoMethod(rules_list, MUIM_List_InsertSingle, (ULONG)row, MUIV_List_Insert_Bottom);
    dn_free(d);
  }
}
static void rules_each(ULONG id)
{
  LONG a = (LONG)cs_get(rules_list, MUIA_List_Active);
  DnRule *r;
  if (id == D_NEW) {
    if ((r = dn_rule_add(rules_cur, tr("New rule"))) && !edit_rule(r)) dn_rule_remove(rules_cur, r->id);
    rules_fill();
    return;
  }
  if (a < 0 || a >= rules_cur->n) return;
  r = &rules_cur->r[a];
  switch (id) {
  case D_EDIT: case D_LIST: edit_rule(r); break;
  case D_DELETE: dn_rule_remove(rules_cur, r->id); break;
  case D_TOGGLE: r->enabled = !r->enabled; break;
  case D_UP: case D_DOWN: {
    LONG b = id == D_UP ? a - 1 : a + 1;
    DnRule t;
    if (b < 0 || b >= rules_cur->n) return;
    t = rules_cur->r[a]; rules_cur->r[a] = rules_cur->r[b]; rules_cur->r[b] = t;
    a = b;
    break;
  }
  default: return;
  }
  rules_fill();
  set(rules_list, MUIA_List_Active, a < rules_cur->n ? a : rules_cur->n - 1);
}
static void rules_window(DnRules *rs)
{
  Object *w, *lv;
  int run = 0;
  rules_cur = rs;
  w = cs_dialog_window("Rules and Alerts", VGroup,
    Child, CsLabel(tr("Rules run on new mail in order, top first:"), MUIO_Label_LeftAligned),
    Child, HGroup,
      Child, lv = list_object(&rules_list, "\n\n\n\n\n\n\n\n"),
      Child, VGroup, MUIA_Weight, 0,
        Child, button_id("_New Rule...", D_NEW), Child, button_id("_Change Rule...", D_EDIT), Child, button_id("_Delete", D_DELETE),
        Child, button_id("On/_Off", D_TOGGLE), Child, button_id("Move _Up", D_UP), Child, button_id("Move Do_wn", D_DOWN),
        Child, button_id("_Run Rules Now", D_RUN), Child, VSpace(0),
      End,
    End,
  End, NULL);
  if (!w) return;
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, D_LIST);
  rules_fill();
  {
    static const ULONG ends[] = { CS_ID_OK, D_RUN, 0 };
    ULONG r = cs_run_modal(w, ends, rules_each);
    if (r == CS_ID_OK || r == D_RUN) { dn_rules_save(ui.store, rs); dn_store_save(ui.store); run = r == D_RUN; }
  }
  MUI_DisposeObject(w);
  if (run) mc_run_rules();
}
void dlg_rules(void)
{
  DnRules rs;
  if (dn_rules_load(ui.store, &rs)) return;
  rules_window(&rs);
  dn_rules_free(&rs);
}
void dlg_rule_from_message(const DnMsg *m, int always_move)
{
  DnRules rs;
  DnRule *r;
  char nm[120];
  if (dn_rules_load(ui.store, &rs)) return;
  snprintf(nm, sizeof nm, "%s", m->from_name && m->from_name[0] ? m->from_name : m->from_addr);
  if ((r = dn_rule_add(&rs, nm))) {
    dn_rule_cond(r, DN_RC_FROM, m->from_addr, 0);
    if (!always_move && m->subject && m->subject[0]) dn_rule_cond(r, DN_RC_SUBJECT, dn_subject_base(m->subject), 0);
    if (always_move) {
      u32 to = dlg_pick_folder("Always Move Messages From", 0);
      if (!to) { dn_rules_free(&rs); return; }
      dn_rule_act(r, DN_RA_MOVE, to, NULL, 0);
      dn_rules_save(ui.store, &rs); dn_store_save(ui.store);
      dp_status("From now on their mail goes to that folder (Run Rules Now does it for the mail there now).");
    } else if (edit_rule(r)) { dn_rules_save(ui.store, &rs); dn_store_save(ui.store); dp_status("The rule is made."); }
  }
  dn_rules_free(&rs);
}

/* ---------------------------------------------------------------- categories */
static Object *cat_list;
static void cats_fill(void)
{
  int i;
  ncats();
  DoMethod(cat_list, MUIM_List_Clear);
  for (i = 0; i < DN_MAX_CATS; i++) if (ui.store->cat[i].name) {
    char l[80];
    to_l1(ui.store->cat[i].name, l, sizeof l);
    DoMethod(cat_list, MUIM_List_InsertSingle, (ULONG)l, MUIV_List_Insert_Bottom);
  }
}
static int cat_at(LONG row) { int i, n = 0; for (i = 0; i < DN_MAX_CATS; i++) if (ui.store->cat[i].name) { if (n == row) return i; n++; } return -1; }
static void cats_each(ULONG id)
{
  int c = cat_at((LONG)cs_get(cat_list, MUIA_List_Active));
  char name[48] = "";
  if (id == D_NEW) {
    static const ULONG colours[] = { 0xE81123, 0xFF8C00, 0xFFB900, 0x107C10, 0x0078D7, 0x8764B8 };
    if (cs_ask_string("New Category", "Name:", name, sizeof name) && name[0]) {
      char *u = to_utf8(name);
      int k = 0, i;
      for (i = 0; i < DN_MAX_CATS; i++) if (ui.store->cat[i].name) k++;
      if (u && dn_cat_find(ui.store, u) < 0) dn_cat_add(ui.store, u, colours[k % 6]);
      dn_free(u);
    }
  } else if (c < 0) return;
  else if (id == D_RENAME) {
    to_l1(ui.store->cat[c].name, name, sizeof name);
    if (cs_ask_string("Rename Category", "Name:", name, sizeof name) && name[0]) { char *u = to_utf8(name); if (u) dn_cat_rename(ui.store, c, u); dn_free(u); }
  } else if (id == D_DELETE) {
    to_l1(ui.store->cat[c].name, name, sizeof name);
    if (cs_ask("_Delete|_Cancel", "Delete the category %s? It is taken off every message.", name) == 1) {
      dn_cat_remove(ui.store, c);
    }
  } else return;
  dn_store_touch(ui.store);
  cats_fill();
}
void dlg_categories(void)
{
  Object *w;
  w = cs_dialog_window("Color Categories", HGroup,
    Child, list_object(&cat_list, "\n\n\n\n\n\n\n"),
    Child, VGroup, MUIA_Weight, 0, Child, button_id("_New...", D_NEW), Child, button_id("_Rename...", D_RENAME), Child, button_id("_Delete", D_DELETE), Child, VSpace(0), End,
  End, NULL);
  if (!w) return;
  cats_fill();
  cs_run_modal(w, ends_ok, cats_each);
  MUI_DisposeObject(w);
  dn_store_save(ui.store);
}

/* ---------------------------------------------------------------- choosing a folder */
u32 dlg_pick_folder(const char *title, u32 current)
{
  Object *w, *list, *lv;
  int n = nfolders(), i;
  u32 r = 0;
  w = cs_dialog_window(title, VGroup, Child, CsLabel(tr("Choose a folder:"), MUIO_Label_LeftAligned), Child, lv = list_object(&list, "\n\n\n\n\n\n\n\n\n\n"), End, NULL);
  if (!w) return 0;
  for (i = 0; i < n; i++) {
    DnFolder *f = dn_folder_get(ui.store, fids[i]);
    DnAccount *a = f ? dn_account_get(ui.store, f->account) : NULL;
    char row[200], an[60];
    to_l1(a ? (a->address && a->address[0] ? a->address : a->name) : "", an, sizeof an);
    snprintf(row, sizeof row, "%s  (%s)", fnames[i], a && a->kind == DN_ACC_LOCAL && !(a->address && a->address[0]) ? tr("On This Computer") : an);
    DoMethod(list, MUIM_List_InsertSingle, (ULONG)row, MUIV_List_Insert_Bottom);
    if (fids[i] == current) set(list, MUIA_List_Active, i);
  }
  DoMethod(lv, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CS_ID_OK);
  set(w, MUIA_Window_ActiveObject, (ULONG)lv);
  if (cs_run_modal(w, ends_ok, NULL) == CS_ID_OK) {
    LONG a = (LONG)cs_get(list, MUIA_List_Active);
    if (a >= 0 && a < n) r = fids[a];
  }
  MUI_DisposeObject(w);
  return r;
}

/* ---------------------------------------------------------------- folder properties, source */
void dlg_folder_props(DnFolder *f)
{
  Object *w;
  char t[100], b[600], s1[16], s2[16], s3[16], path[200];
  fp_folder_title(f, t, sizeof t);
  dn_folder_load(ui.store, f);
  ml_format_size(f->datasize, s1); ml_format_size(f->idxsize, s2); ml_format_size(f->garbage, s3);
  fp_folder_path(ui.store, f, path, sizeof path);
  snprintf(b, sizeof b, tr("Folder: %s\nIn: %s\nMessages: %lu, unread: %lu\nOn disk: %s (index %s)\nRoom compacting would give back: %s"),
           t, path, (unsigned long)f->total, (unsigned long)f->unread, s1, s2, s3);
  w = cs_dialog_window3("Folder Properties", TextObject, TextFrame, MUIA_Background, MUII_TextBack, MUIA_Text_Contents, (ULONG)b, End, NULL, "_Compact Now");
  if (!w) return;
  {
    static const ULONG ends[] = { CS_ID_OK, CS_ID_EXTRA, 0 };
    if (cs_run_modal(w, ends, NULL) == CS_ID_EXTRA) { MUI_DisposeObject(w); mc_compact(); return; }
  }
  MUI_DisposeObject(w);
}
/* (round 4) a text shown in a window: MUI's Floattext, or where there is none (Zune lacks it) a list of
   its lines; t is Latin-1, lines separated by \n */
static void text_window(const char *title, char *t, int fixed)
{
  Object *w, *ft, *lst = NULL;
  ft = FloattextObject, ReadListFrame, MUIA_Floattext_Text, (ULONG)(t ? t : ""), MUIA_Font, fixed ? MUIV_Font_Fixed : MUIV_Font_List, End;
  if (!ft) lst = ListObject, ReadListFrame, MUIA_List_ConstructHook, MUIV_List_ConstructHook_String, MUIA_List_DestructHook, MUIV_List_DestructHook_String,
                 MUIA_Font, fixed ? MUIV_Font_Fixed : MUIV_Font_List, End;
  if (!ft && !lst) return;
  w = cs_dialog_window(title, ListviewObject, MUIA_Listview_Input, FALSE, MUIA_Listview_List, (ULONG)(ft ? ft : lst),
        MUIA_FixHeightTxt, (ULONG)"\n\n\n\n\n\n\n\n\n\n\n\n\n\n", MUIA_FixWidthTxt, (ULONG)"MMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMMM", End, "_Close");
  if (!w) return;
  if (lst && t && !fixed) {
    /* a paragraph's lines joined (as Floattext shows them), so the list's own breaks fall evenly:
       a line break stays before a blank line and before "- " */
    size_t i, k = 0;
    for (i = 0; t[i]; i++) {
      if (t[i] == '\n' && k && t[k - 1] != '\n' && t[i + 1] && t[i + 1] != '\n') {
        size_t j = i + 1;
        while (t[j] == ' ') j++;
        if (t[j] && t[j] != '\n' && !(t[j] == '-' && t[j + 1] == ' ')) { t[k++] = ' '; i = j - 1; continue; }
      }
      t[k++] = t[i];
    }
    t[k] = 0;
  }
  if (lst && t) {
    char *p = t, *e;
    set(lst, MUIA_List_Quiet, TRUE);
    for (;;) {
      e = strchr(p, '\n');
      if (e) *e = 0;
      if (fixed) DoMethod(lst, MUIM_List_InsertSingle, (ULONG)p, MUIV_List_Insert_Bottom);
      else {
        /* the list doesn't wrap (Floattext would): the lines broken between words, about as many
           letters as the window shows in Zune's list font */
        const char *q = p;
        char piece[48];
        int cont = 0;
        do {
          size_t n = strlen(q), k = n, i, at = 0;
          size_t room = cont ? 34 : 36;
          if (n > room) { for (k = room; k > 12 && q[k] != ' '; k--) ; if (q[k] != ' ') k = room; }
          if (cont) { piece[at++] = ' '; piece[at++] = ' '; }
          for (i = 0; i < k; i++) piece[at++] = q[i];
          piece[at] = 0;
          DoMethod(lst, MUIM_List_InsertSingle, (ULONG)piece, MUIV_List_Insert_Bottom);
          q += k;
          while (*q == ' ') q++;
          cont = 1;
        } while (*q);
      }
      if (!e) break;
      *e = '\n';
      p = e + 1;
    }
    set(lst, MUIA_List_Quiet, FALSE);
  }
  cs_run_modal(w, ends_ok, NULL);
  MUI_DisposeObject(w);
}
void dlg_source(const char *raw, size_t n)
{
  char *t;
  DnBuf b;
  dn_buf_init(&b);
  /* the message as it came, cut at 256 KB, CR taken out, 8-bit text as Latin-1 where it is UTF-8 */
  if (n > 256 * 1024) n = 256 * 1024;
  if (dn_utf8_valid(raw, n)) dn_utf8_to_latin1(raw, n, &b);
  else dn_buf_add(&b, raw, n);
  {
    size_t i, k = 0;
    for (i = 0; i < b.n; i++) if (b.p[i] != '\r') b.p[k++] = b.p[i] == 27 ? '?' : b.p[i];
    b.n = k; if (b.p) b.p[k] = 0;
  }
  t = dn_buf_take(&b);
  text_window("View Source", t, 1);
  dn_free(t);
}
/* (round 4) What's New: the README's newest round (from its last "**Round" paragraph to "**Next:**") */
void dlg_whats_new(void)
{
  BPTR fh = Open((STRPTR)"PROGDIR:README.md", MODE_OLDFILE);
  char *buf, *from, *to, *p;
  LONG n;
  DnBuf b;
  if (!fh) { cs_ask("_OK", "%s", tr("PROGDIR:README.md isn't there.")); return; }
  if (!(buf = (char *)dn_alloc(200 * 1024))) { Close(fh); return; }
  n = Read(fh, buf, 200 * 1024 - 1);
  Close(fh);
  if (n < 0) n = 0;
  buf[n] = 0;
  from = NULL;
  for (p = buf; (p = strstr(p, "\n**Round ")); p++) from = p + 1;
  if (!from) from = buf;
  to = strstr(from, "\n**Next:**");
  if (to) *to = 0;
  dn_buf_init(&b);
  dn_utf8_to_latin1(from, strlen(from), &b);
  {
    /* Markdown's marks taken out: ** and ` */
    size_t i, k = 0;
    for (i = 0; i < b.n; i++) {
      if (b.p[i] == '`' || (b.p[i] == '*' && i + 1 < b.n && b.p[i + 1] == '*')) { if (b.p[i] == '*') i++; continue; }
      b.p[k++] = b.p[i];
    }
    b.n = k; if (b.p) b.p[k] = 0;
  }
  text_window("What's New", b.p, 0);
  dn_buf_free(&b);
  dn_free(buf);
}

/* ---------------------------------------------------------------- signatures: [signature N] sections (name, text) */
static Object *sig_list, *sig_text, *sig_new_cy, *sig_reply_cy;
static EText sig_edit;
static u32 sig_ids[32];
static int nsig, sig_cur = -1;
static char sig_names[33][60];
static const char *sig_ptrs[34];
static void sig_store_text(void)
{
  DnSection *s;
  char *t;
  long n;
  if (sig_cur < 0 || !(s = dn_section_get(ui.store, "signature", sig_ids[sig_cur]))) return;
  t = text_get(&sig_edit, &n);
  { char *u = to_utf8(t ? t : ""); dn_kv_set(&s->kv, "text", u ? u : ""); dn_free(u); }
  free(t);
  dn_store_touch(ui.store);
}
static void sig_fill(void)
{
  int i;
  nsig = 0;
  if (sig_list) DoMethod(sig_list, MUIM_List_Clear);
  cs_strlcpy(sig_names[0], tr("(none)"), sizeof sig_names[0]); sig_ptrs[0] = sig_names[0];
  for (i = 0; i < ui.store->nsec && nsig < 32; i++)
    if (!strcmp(ui.store->sec[i].type, "signature")) {
      char l[60];
      to_l1(dn_kv_get(&ui.store->sec[i].kv, "name"), l, sizeof l);
      sig_ids[nsig] = ui.store->sec[i].id;
      cs_strlcpy(sig_names[nsig + 1], l, sizeof sig_names[0]); sig_ptrs[nsig + 1] = sig_names[nsig + 1];
      if (sig_list) DoMethod(sig_list, MUIM_List_InsertSingle, (ULONG)l, MUIV_List_Insert_Bottom);
      nsig++;
    }
  sig_ptrs[nsig + 1] = NULL;
}
static void sig_show(int i)
{
  DnSection *s;
  sig_store_text();
  sig_cur = i;
  if (i < 0 || !(s = dn_section_get(ui.store, "signature", sig_ids[i]))) { text_set(&sig_edit, "", 0); }
  else { char b[2000]; to_l1(dn_kv_get(&s->kv, "text"), b, sizeof b); text_set(&sig_edit, b, (long)strlen(b)); }
  DoMethod(sig_text, MUIM_View_Refresh);
}
static void sig_each(ULONG id)
{
  if (id == D_LIST) { LONG a = (LONG)cs_get(sig_list, MUIA_List_Active); if (a >= 0 && a != sig_cur) sig_show((int)a); return; }
  if (id == D_NEW) {
    char name[60] = "";
    DnSection *s;
    if (!cs_ask_string("New Signature", "Name:", name, sizeof name) || !name[0]) return;
    sig_store_text();
    if ((s = dn_section_add(ui.store, "signature", 0))) { char *u = to_utf8(name); dn_kv_set(&s->kv, "name", u ? u : ""); dn_kv_set(&s->kv, "text", ""); dn_free(u); }
    sig_cur = -1;
    sig_fill();
    set(sig_list, MUIA_List_Active, nsig - 1);
    sig_show(nsig - 1);
  } else if (id == D_DELETE && sig_cur >= 0) {
    dn_section_remove(ui.store, "signature", sig_ids[sig_cur]);
    sig_cur = -1;
    sig_fill();
    sig_show(-1);
  }
}
void dlg_signatures(void)
{
  Object *w, *vs, *lv;
  DnAccount *a = dp_account();
  if (!text_init(&sig_edit)) return;
  vs = cs_scrollbar(0);
  sig_text = (Object *)NewObject(edit_class()->mcc_Class, NULL, MUIA_View_Text, (ULONG)&sig_edit, MUIA_View_VScroll, (ULONG)vs, MUIA_View_Wrap, TRUE, MUIA_CycleChain, 1, TAG_DONE);
  sig_list = NULL;
  sig_fill();                                        /* (the names first: the cycle gadgets take their entries when made) */
  w = cs_dialog_window("Signatures and Stationery", VGroup,
    Child, HGroup,
      Child, VGroup, Child, CsLabel(tr("Select signature to edit:"), MUIO_Label_LeftAligned), Child, lv = list_object(&sig_list, "\n\n\n\n\n"),
        Child, HGroup, Child, button_id("_New...", D_NEW), Child, button_id("_Delete", D_DELETE), End, End,
      Child, VGroup, Child, CsLabel(tr("Edit signature:"), MUIO_Label_LeftAligned), Child, HGroup, MUIA_Group_Spacing, 0, Child, sig_text, Child, vs, End, End,
    End,
    Child, ColGroup(2),
      Child, CsLabel(tr("New messages:"), 0), Child, sig_new_cy = CycleObject, MUIA_Cycle_Entries, (ULONG)sig_ptrs, MUIA_CycleChain, 1, End,
      Child, CsLabel(tr("Replies/forwards:"), 0), Child, sig_reply_cy = CycleObject, MUIA_Cycle_Entries, (ULONG)sig_ptrs, MUIA_CycleChain, 1, End,
    End,
  End, NULL);
  if (!w) { text_free(&sig_edit); return; }
  DoMethod(lv, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, D_LIST);
  DoMethod(vs, MUIM_Notify, MUIA_Prop_First, MUIV_EveryTime, (ULONG)sig_text, 3, MUIM_Set, MUIA_View_Top, MUIV_TriggerValue);
  sig_cur = -1;
  sig_fill();
  if (a) {
    int i;
    const char *nw = dn_kv_get(&a->kv, "signature.new"), *rp = dn_kv_get(&a->kv, "signature.reply");
    for (i = 0; i < nsig; i++) {
      if (nw && (u32)atol(nw) == sig_ids[i]) set(sig_new_cy, MUIA_Cycle_Active, i + 1);
      if (rp && (u32)atol(rp) == sig_ids[i]) set(sig_reply_cy, MUIA_Cycle_Active, i + 1);
    }
  }
  if (cs_run_modal(w, ends_ok, sig_each) == CS_ID_OK) {
    LONG n1 = (LONG)cs_get(sig_new_cy, MUIA_Cycle_Active), n2 = (LONG)cs_get(sig_reply_cy, MUIA_Cycle_Active);
    sig_store_text();
    if (a) {
      if (n1 > 0 && n1 <= nsig) dn_kv_setint(&a->kv, "signature.new", (long)sig_ids[n1 - 1]); else dn_kv_set(&a->kv, "signature.new", NULL);
      if (n2 > 0 && n2 <= nsig) dn_kv_setint(&a->kv, "signature.reply", (long)sig_ids[n2 - 1]); else dn_kv_set(&a->kv, "signature.reply", NULL);
    }
    dn_store_touch(ui.store);
    dn_store_save(ui.store);
  }
  MUI_DisposeObject(w);
  text_free(&sig_edit);
}

/* ---------------------------------------------------------------- junk options */
/* the entries of one list, comma-separated, put on it again (each tidied by dn_junk_add): how many refused */
static int junk_fill(int list, const char *l1)
{
  char *u = to_utf8(l1), *p, *e;
  int bad = 0;
  dn_kv_set(&ui.store->kv, list == DN_JUNK_SAFE ? "junk.safe" : "junk.blocked", NULL);
  for (p = u; p && *p; p = e ? e + 1 : NULL) {
    if ((e = strpbrk(p, ",;\n"))) *e = 0;
    while (*p == ' ') p++;
    if (*p && dn_junk_add(ui.store, list, p)) bad++;
    if (!e) break;
  }
  dn_free(u);
  return bad;
}
void dlg_junk_options(void)
{
  Object *w, *blocked, *safe, *sortnow;
  char b1[1000], b2[1000];
  size_t i;
  to_l1(dn_kv_get(&ui.store->kv, "junk.blocked"), b1, sizeof b1);
  to_l1(dn_kv_get(&ui.store->kv, "junk.safe"), b2, sizeof b2);
  for (i = 0; b1[i]; i++) if (b1[i] == '\n') b1[i] = ',';
  for (i = 0; b2[i]; i++) if (b2[i] == '\n') b2[i] = ',';
  w = cs_dialog_window("Junk E-mail Options", VGroup,
    Child, note("Addresses (ada@example.org) or domains (@example.org), separated by commas. Mail from blocked senders goes to Junk Email as it arrives; safe senders' mail never does."),
    Child, ColGroup(2),
      Child, CsLabel(tr("Blocked Senders:"), 0), Child, blocked = cs_string(b1, 990),
      Child, CsLabel(tr("Safe Senders:"), 0), Child, safe = cs_string(b2, 990),
    End,
    Child, cs_check("Move mail from blocked senders in the Inbox to Junk Email now", 0, &sortnow),
  End, NULL);
  if (!w) return;
  if (cs_run_modal(w, ends_ok, NULL) == CS_ID_OK) {
    int bad, now = (int)cs_get(sortnow, MUIA_Selected);
    cs_strlcpy(b1, str_of(blocked), sizeof b1); cs_strlcpy(b2, str_of(safe), sizeof b2);
    bad = junk_fill(DN_JUNK_SAFE, b2);
    bad += junk_fill(DN_JUNK_BLOCKED, b1);
    dn_store_touch(ui.store);
    if (now) {
      /* every account's Inbox sorted again */
      int k, moved = 0, m;
      for (k = 0; k < ui.store->nacc; k++) {
        DnFolder *in = dn_folder_of_kind(ui.store, ui.store->acc[k]->id, FK_INBOX);
        if (in && !dn_junk_sort(ui.store, in, 0, &m)) moved += m;
      }
      dp_status("%d messages moved to Junk Email.", moved);
      dp_refresh_list(1); dp_refresh_folders();
    }
    dn_store_save(ui.store);
    if (bad) cs_ask("_OK", "%s", tr("Some entries were left out: type an address, such as someone@example.org, or a domain, such as @example.org (your own addresses can't be blocked)."));
  }
  MUI_DisposeObject(w);
}

/* ---------------------------------------------------------------- automatic replies */
void dlg_auto_replies(void)
{
  Object *w, *on, *timed, *from, *until, *text, *server = NULL;
  char tb[1600], fb[40], ub[40];
  int imap = 0, k;
  DnTime a = 0, b = 0, now = dp_now();
  const char *v;
  DnTm tm;
  to_l1(dn_kv_get(&ui.store->kv, "autoreply.text"), tb, sizeof tb);
  if ((v = dn_kv_get(&ui.store->kv, "autoreply.start"))) dn_date_iso_parse(v, &a);
  if ((v = dn_kv_get(&ui.store->kv, "autoreply.end"))) dn_date_iso_parse(v, &b);
  dn_time_split(a ? a : now, dp_tzoff(), &tm); snprintf(fb, sizeof fb, "%04d-%02d-%02d %02d:%02d", tm.year, tm.month, tm.day, tm.hour, tm.min);
  dn_time_split(b ? b : now + 7 * 86400, dp_tzoff(), &tm); snprintf(ub, sizeof ub, "%04d-%02d-%02d %02d:%02d", tm.year, tm.month, tm.day, tm.hour, tm.min);
  { size_t i; for (i = 0; tb[i]; i++) if (tb[i] == '\n') tb[i] = '|'; }
  for (k = 0; k < ui.store->nacc; k++) if (ui.store->acc[k]->kind == DN_ACC_IMAP && dn_kv_get(&ui.store->acc[k]->kv, "imap.host")) imap = 1;
  w = cs_dialog_window("Automatic Replies", VGroup,
    Child, note("Dispatch answers each sender once while these are on, from this computer: only while Dispatch runs and fetches mail. Lists, robots and automatic mail are not answered."),
    Child, cs_check("Send automatic replies", dn_kv_int(&ui.store->kv, "autoreply.on", 0) == 1, &on),
    Child, cs_check("Only send during this time range", a || b, &timed),
    Child, ColGroup(2),
      Child, CsLabel(tr("Start time:"), 0), Child, from = cs_string(fb, 30),
      Child, CsLabel(tr("End time:"), 0), Child, until = cs_string(ub, 30),
      Child, CsLabel(tr("Reply:"), 0), Child, text = cs_string(tb, 1500),
    End,
    Child, note("Lines of the reply are separated by |. Times are YYYY-MM-DD HH:MM, in this computer's time."),
    Child, imap ? cs_check("Also on the mail server (Sieve), so they go while Dispatch isn't running", dn_kv_int(&ui.store->kv, "autoreply.server", 0) == 1, &server) : HSpace(0),
  End, NULL);
  if (!w) return;
  if (cs_run_modal(w, ends_ok, NULL) == CS_ID_OK) {
    int ison = (int)cs_get(on, MUIA_Selected), istimed = (int)cs_get(timed, MUIA_Selected);
    char *u;
    size_t i;
    DnTime s0 = 0, s1 = 0;
    cs_strlcpy(tb, str_of(text), sizeof tb);
    for (i = 0; tb[i]; i++) if (tb[i] == '|') tb[i] = '\n';
    if (istimed) {
      int y, mo, d, h = 0, mi = 0;
      if (sscanf(str_of(from), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) >= 3) s0 = dn_time_make(y, mo, d, h, mi, 0, dp_tzoff());
      h = mi = 0;
      if (sscanf(str_of(until), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) >= 3) s1 = dn_time_make(y, mo, d, h, mi, 0, dp_tzoff());
      if (!s0 || !s1 || s1 <= s0) { cs_ask("_OK", "%s", tr("The end time must come after the start time.")); MUI_DisposeObject(w); return; }
    }
    if (ison && !tb[0]) { cs_ask("_OK", "%s", tr("Type the reply to send.")); MUI_DisposeObject(w); return; }
    u = to_utf8(tb);
    dn_autoreply_set(ui.store, ison, u ? u : "", s0, s1);
    dn_free(u);
    {
      /* (round 4) on the server too: put up, or taken down when turned off there or here */
      int wants = server && cs_get(server, MUIA_Selected), had = dn_kv_int(&ui.store->kv, "autoreply.server", 0) == 1;
      dn_kv_setint(&ui.store->kv, "autoreply.server", wants);
      dn_store_touch(ui.store);
      if (wants || had) {
        char rep[600];
        cs_job_begin("Automatic Replies");
        ui_sieve_apply(ui.store, wants && ison, rep, sizeof rep);
        cs_job_end();
        if (rep[0]) cs_ask("_OK", "%s", rep);
      }
    }
    dn_store_save(ui.store);
    dp_status(ison ? "Automatic replies are on (while Dispatch runs)." : "Automatic replies are off.");
  }
  MUI_DisposeObject(w);
}

/* ---------------------------------------------------------------- a day, a password, About */
int dlg_date(const char *title, DnTime *t)
{
  char b[40];
  DnTm tm;
  int ok = 0;
  dn_time_split(*t, dp_tzoff(), &tm);
  snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", tm.year, tm.month, tm.day, tm.hour, tm.min);
  while (cs_ask_string(title, "Day and time (YYYY-MM-DD HH:MM):", b, sizeof b)) {
    char *sp = strchr(b, ' ');
    long day = dn_day_parse(b, sp ? (size_t)(sp - b) : strlen(b));
    int h = 17, m = 0;
    if (day > -100000) {
      int y, mo, d;
      if (sp) sscanf(sp + 1, "%d:%d", &h, &m);
      if (h < 0 || h > 23) h = 17;
      if (m < 0 || m > 59) m = 0;
      dn_civil_from_days(day, &y, &mo, &d);
      *t = dn_time_make(y, mo, d, h, m, 0, dp_tzoff());
      ok = 1;
      break;
    }
    cs_ask("_OK", "%s", tr("That isn't a day Dispatch can read: write it as 2026-11-20 or 20.11.2026."));
  }
  return ok;
}
int dlg_password(const DnAccount *a, const char *what, char *out, int cap)
{
  Object *w, *str;
  char msg[200], nm[100];
  int ok;
  to_l1(a ? a->address : "", nm, sizeof nm);
  snprintf(msg, sizeof msg, tr("The password for %s (%s):"), nm, tr(what));
  w = cs_dialog_window("Sign In", VGroup, Child, CsLabel(msg, MUIO_Label_LeftAligned),
        Child, str = StringObject, StringFrame, MUIA_String_Secret, TRUE, MUIA_String_MaxLen, cap, MUIA_CycleChain, 1, End,
        Child, note("Dispatch keeps it in memory until it ends; it is never written to disk."), End, NULL);
  if (!w) return 0;
  DoMethod(str, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, CS_ID_OK);
  set(w, MUIA_Window_ActiveObject, (ULONG)str);
  ok = cs_run_modal(w, ends_ok, NULL) == CS_ID_OK;
  if (ok) cs_strlcpy(out, str_of(str), (size_t)cap);
  set(str, MUIA_String_Contents, (ULONG)"");
  MUI_DisposeObject(w);
  return ok;
}
void dlg_about(void)
{
  char b[600];
  snprintf(b, sizeof b, tr("\33cDispatch %s (%s)\n\nMail, calendar, contacts and tasks for the Amiga.\nLaid out the way MailCraft is.\n\nGPL-2.0-only. Cornerstone, the Craft programs' kit.\nFonts: QuillSans and QuillMono (SIL OFL)."), DISPATCH_VERSION, DISPATCH_DATE);
  MUI_Request(app, win, 0, (STRPTR)"Dispatch", (STRPTR)tr("_OK"), (STRPTR)"%s", (ULONG)b);
  cs_redraw_window();
}

/* ---------------------------------------------------------------- a message in a window of its own */
void dlg_message_window(DnFolder *f, u32 id)
{
  Object *w, *rp, *vs;
  static ReadMsg rm;
  DnBuf raw;
  DnMime m;
  DnDoc *doc = NULL;
  DnMsg *msg = f ? dn_msg_get(f, id) : NULL;
  ULONG r;
  int i, n, att[16];
  if (!msg) return;
  dn_buf_init(&raw);
  if (dn_msg_read(ui.store, f, id, &raw) || dn_mime_parse(raw.p, raw.n, &m)) { dn_buf_free(&raw); return; }
  memset(&rm, 0, sizeof rm);
  {
    DnBuf t;
    dn_buf_init(&t);
    if (m.html >= 0 && !dn_part_text(&m, m.html, &t)) dn_html_parse(t.p ? t.p : "", t.n, &doc);
    else if (m.text >= 0 && !dn_part_text(&m, m.text, &t)) dn_text_doc(t.p ? t.p : "", t.n, &doc);
    dn_buf_free(&t);
  }
  dp_l1(msg->subject, rm.subject, sizeof rm.subject);
  { char nm[100], ad[100]; dp_l1(msg->from_name, nm, sizeof nm); dp_l1(msg->from_addr, ad, sizeof ad); snprintf(rm.from, sizeof rm.from, nm[0] ? "%s <%s>" : "%s%s", nm, ad); }
  dp_l1(msg->rcpt, rm.to, sizeof rm.to);
  ml_format_full_date(msg->date ? msg->date : msg->received, dp_tzoff(), rm.date);
  rm.importance = DN_MSG_IMP(msg);
  n = dn_mime_attachments(&m, att, NULL, 16);
  for (i = 0; i < n; i++) { char *fn = dn_part_filename(&m, att[i]); dp_l1(fn ? fn : "attachment", rm.att[i].name, sizeof rm.att[0].name); rm.att[i].size[0] = 0; dn_free(fn); }
  rm.natt = n;
  rm.doc = doc; rm.remote = doc ? doc->remote : 0;
  vs = cs_scrollbar(0);
  rp = (Object *)NewObject(read_class()->mcc_Class, NULL, MUIA_Read_Scroll, (ULONG)vs, TAG_DONE);
  w = CsWindowObject, MUIA_Window_Title, (ULONG)rm.subject, MUIA_Window_RefWindow, (ULONG)win,
    MUIA_Window_Width, MUIV_Window_Width_Visible(80), MUIA_Window_Height, MUIV_Window_Height_Visible(80),
    WindowContents, VGroup, MUIA_Group_Spacing, 2,
      Child, HGroup, Child, button_id("_Reply", D_REPLY), Child, button_id("Reply _All", D_REPLYALL), Child, button_id("_Forward", D_FORWARD),
        Child, HSpace(0), Child, button_id("_Close", CS_ID_CANCEL), End,
      Child, HGroup, MUIA_Group_Spacing, 0, Child, rp, Child, vs, End,
    End,
  End;
  if (w && rp) {
    static const ULONG ends[] = { D_REPLY, D_REPLYALL, D_FORWARD, 0 };
    DoMethod(w, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CS_ID_CANCEL);
    DoMethod(w, MUIM_Notify, MUIA_Window_InputEvent, (ULONG)"esc", (ULONG)app, 2, MUIM_Application_ReturnID, CS_ID_CANCEL);
    DoMethod(vs, MUIM_Notify, MUIA_Prop_First, MUIV_EveryTime, (ULONG)rp, 3, MUIM_Set, MUIA_Read_Top, MUIV_TriggerValue);
    set(rp, MUIA_Read_Msg, (ULONG)&rm);
    r = cs_run_modal(w, ends, NULL);
    set(rp, MUIA_Read_Msg, 0);
    MUI_DisposeObject(w);
    if (!(msg->flags & MF_READ)) mc_flags(ui.store, f, id, MF_READ, 0);
    if (r == D_REPLY || r == D_REPLYALL || r == D_FORWARD) compose_open(r == D_REPLY ? CM_REPLY : r == D_REPLYALL ? CM_REPLYALL : CM_FORWARD, f, id, NULL);
  } else if (w) MUI_DisposeObject(w);
  if (doc) dn_doc_free(doc);
  dn_mime_free(&m);
  dn_buf_free(&raw);
  dp_refresh_list(0);
}
