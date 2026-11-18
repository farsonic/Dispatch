/*
 * backstage.c - the File page (Outlook's Backstage), shown in place of the ribbon, the panes and the
 * status bar: Cornerstone's command column in the accent colour (Back, Info, Options, Rules and
 * Alerts, Signatures, Import, Export, Save Message As, Save Attachments, Add Account, Account
 * Settings, Account, About, Quit), and to its right the page of the one chosen: Info (the accounts
 * and their servers, the mailbox drawer and its size, with Add Account, Account Settings, Remove
 * Account, Rules and Alerts), Open & Export (import .mbox/.eml, a drawer of mailboxes, export a
 * folder, save a message or its attachments, open another mailbox) and Account (Dispatch's version,
 * languages and licence). Esc or Back returns to the mail.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <libraries/mui.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "draw.h"
#include "lang.h"
#include "cs_classes.h"
#include "cs_dialog.h"
#include "cs_util.h"
#include "cs_lang.h"
#include "../core/charset.h"

static Object *column, *pages, *infotext, *storetext, *abouttext;
static ULONG lastpick;

static Object *btn(const char *label, ULONG id)
{
  Object *b = CsButton(tr(label));
  if (b) DoMethod(b, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, id);
  return b;
}
static Object *text(Object **o)
{
  return *o = TextObject, MUIA_Text_Contents, (ULONG)"", MUIA_Text_SetVMax, FALSE, End;
}
Object *backstage_make(void)
{
  column = (Object *)NewObject(cs_backstage_class()->mcc_Class, NULL, MUIA_CsBackstage_Ids, (ULONG)dc_filepage, TAG_DONE);
  if (!column) return NULL;
  pages = PageGroup,
    /* Info */
    Child, VGroup, InnerSpacing(12, 8),
      Child, CsTitle(tr("Account Information")),
      Child, text(&infotext),
      Child, HGroup, Child, btn("_Add Account...", ID_ACC_ADD), Child, btn("Account _Settings...", ID_ACC_EDIT), Child, btn("_Remove Account", ID_ACC_REMOVE), Child, HSpace(0), End,
      Child, CsTitle(tr("Mailbox")),
      Child, text(&storetext),
      Child, HGroup, Child, btn("Rules and _Alerts...", ID_RULES), Child, btn("Si_gnatures...", ID_SIGNATURES), Child, btn("_Options...", ID_OPTIONS), Child, HSpace(0), End,
      Child, VSpace(0),
    End,
    /* Open & Export */
    Child, VGroup, InnerSpacing(12, 8),
      Child, CsTitle(tr("Open & Export")),
      Child, ColGroup(2),
        Child, btn("_Import...", ID_IMPORT), Child, CsLabel(tr("An .mbox or .eml file into the folder shown."), MUIO_Label_LeftAligned),
        Child, btn("Import a _Folder of Mailboxes...", ID_IMPORT_TREE), Child, CsLabel(tr("Every mailbox of a drawer, each as a folder."), MUIO_Label_LeftAligned),
        Child, btn("_Export Folder...", ID_EXPORT_FOLDER), Child, CsLabel(tr("The folder shown as an .mbox file."), MUIO_Label_LeftAligned),
        Child, btn("Save _Message As...", ID_SAVE_MSG), Child, CsLabel(tr("The selected message as an .eml file."), MUIO_Label_LeftAligned),
        Child, btn("Save A_ttachments...", ID_SAVE_ATTACH), Child, CsLabel(tr("The message's attachments to a drawer."), MUIO_Label_LeftAligned),
        Child, btn("Open Mail_box...", ID_STORE_OPEN), Child, CsLabel(tr("Another mail drawer (its store.txt)."), MUIO_Label_LeftAligned),
      End,
      Child, VSpace(0),
    End,
    /* Account */
    Child, VGroup, InnerSpacing(12, 8),
      Child, CsTitle(tr("Account")),
      Child, text(&abouttext),
      Child, HGroup, Child, btn("_About Dispatch...", ID_ABOUT), Child, HSpace(0), End,
      Child, VSpace(0),
    End,
  End;
  if (!pages) return NULL;
  /* the command picked is written down first, then the main loop told (the column keeps no attribute to read) */
  DoMethod(column, MUIM_Notify, MUIA_CsBackstage_Pick, MUIV_EveryTime, MUIV_Notify_Self, 3, MUIM_WriteLong, MUIV_TriggerValue, (ULONG)&lastpick);
  DoMethod(column, MUIM_Notify, MUIA_CsBackstage_Pick, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, ID_BACKSTAGE);
  return HGroup, MUIA_Group_Spacing, 0, Child, column, Child, pages, End;
}
void backstage_refresh(void)
{
  char b[1200], l[200];
  int i;
  u32 msgs = 0, unread = 0;
  b[0] = 0;
  if (!infotext) return;
  for (i = 0; i < ui.store->nacc && strlen(b) < sizeof b - 200; i++) {
    DnAccount *a = ui.store->acc[i];
    char nm[100], ad[100], host[100];
    const char *h = dn_kv_get(&a->kv, a->kind == DN_ACC_POP3 ? "pop3.host" : "imap.host");
    dp_l1(a->name, nm, sizeof nm); dp_l1(a->address, ad, sizeof ad); dp_l1(h, host, sizeof host);
    if (a->kind == DN_ACC_LOCAL) snprintf(l, sizeof l, "\33b%s\33n: %s\n", nm[0] && strcmp(nm, "On This Computer") ? nm : tr("On This Computer"), tr("mail kept on this computer only"));
    else snprintf(l, sizeof l, "\33b%s\33n: %s, %s %s\n", nm, ad, a->kind == DN_ACC_POP3 ? "POP3" : "IMAP", host);
    cs_strlcpy(b + strlen(b), l, sizeof b - strlen(b));
  }
  set(infotext, MUIA_Text_Contents, (ULONG)b);
  snprintf(b, sizeof b, tr("Dispatch %s: mail, calendar, contacts and tasks for AmigaOS 3.x, laid out the way MailCraft is.\nInterface languages: English, Deutsch, Fran\347ais, Espa\361ol, Italiano (File > Options).\nGPL-2.0-only; Licenses.txt lists the work by others it uses."), DISPATCH_VERSION);
  set(abouttext, MUIA_Text_Contents, (ULONG)b);
  for (i = 0; i < ui.store->nfold; i++) { msgs += ui.store->fold[i]->total; unread += ui.store->fold[i]->unread; }
  snprintf(b, sizeof b, tr("Drawer: %s\nFolders: %d, messages: %lu, unread: %lu"), ui.store->dir, ui.store->nfold, (unsigned long)msgs, (unsigned long)unread);
  set(storetext, MUIA_Text_Contents, (ULONG)b);
}
void backstage_show(ULONG id)
{
  backstage_refresh();
  set(mainpages, MUIA_Group_ActivePage, 1);
  backstage_pick(id);
}
void backstage_pick(ULONG id)
{
  switch (id) {
  case 0: set(mainpages, MUIA_Group_ActivePage, 0); return;
  case ID_INFO: set(pages, MUIA_Group_ActivePage, 0); break;
  case ID_IMPORT: case ID_EXPORT_FOLDER: case ID_SAVE_MSG: case ID_SAVE_ATTACH: set(pages, MUIA_Group_ActivePage, 1); break;
  case ID_ACCOUNT_PAGE: set(pages, MUIA_Group_ActivePage, 2); break;
  case ID_QUIT: DoMethod(app, MUIM_Application_ReturnID, ID_QUIT); return;
  default: dp_command(id, -1); backstage_refresh(); return;
  }
  set(column, MUIA_CsBackstage_Active, id);
}
LONG backstage_value(void) { return (LONG)lastpick; }
