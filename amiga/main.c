/*
 * main.c - Dispatch's front end, for now a stub: it opens the MUI window that the interface will
 * grow in (the rail of Mail, Calendar, People and Tasks on the left, a place for the folder pane,
 * message list and reading pane), with the menus, in the language Locale prefs prefer. It also
 * opens the mail store in PROGDIR:Mail so the core is linked and tried on the Amiga.
 *
 * The real interface (ribbon, folder pane, message list, reading pane, compose window) is phase 3:
 * see CLAUDE.md "Where work stands".
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <libraries/mui.h>
#include <libraries/gadtools.h>
#include <libraries/iffparse.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "lang.h"
#include "../core/dn.h"
#include "../core/store.h"

const char verstag[] = "$VER: Dispatch 0.0 (18.11.2026) mail, calendar, contacts and tasks (MUI)";

/* vbcc's startup switches to a stack this big when the Shell's or the icon's is smaller (AmigaOS
   gives 4 KB by default; the MIME and HTML readers recurse to their depth limits) */
size_t __stack = 65536;

struct IntuitionBase *IntuitionBase;
struct Library *MUIMasterBase;

enum { ID_ABOUT = 1, ID_QUIT, ID_MAIL, ID_CALENDAR, ID_PEOPLE, ID_TASKS };

static struct NewMenu menus[] = {
  { NM_TITLE, (STRPTR)"Project", NULL, 0, 0, NULL },
  { NM_ITEM, (STRPTR)"About...", (STRPTR)"?", 0, 0, (APTR)ID_ABOUT },
  { NM_ITEM, NM_BARLABEL, NULL, 0, 0, NULL },
  { NM_ITEM, (STRPTR)"Quit", (STRPTR)"Q", 0, 0, (APTR)ID_QUIT },
  { NM_TITLE, (STRPTR)"Go", NULL, 0, 0, NULL },
  { NM_ITEM, (STRPTR)"Mail", (STRPTR)"1", 0, 0, (APTR)ID_MAIL },
  { NM_ITEM, (STRPTR)"Calendar", (STRPTR)"2", 0, 0, (APTR)ID_CALENDAR },
  { NM_ITEM, (STRPTR)"People", (STRPTR)"3", 0, 0, (APTR)ID_PEOPLE },
  { NM_ITEM, (STRPTR)"Tasks", (STRPTR)"4", 0, 0, (APTR)ID_TASKS },
  { NM_END, NULL, NULL, 0, 0, NULL }
};

int main(void)
{
  Object *app, *win, *status, *bmail, *bcal, *bpeople, *btasks, *strip;
  ULONG sigs = 0;
  int i, err, running = 1, rc = 20;
  char line[200];
  DnStore *store = NULL;

  if (!(IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39))) return 20;
  if (!(MUIMasterBase = OpenLibrary((STRPTR)MUIMASTER_NAME, 19))) {
    printf("Dispatch needs MUI (muimaster.library 19 or later).\n");
    CloseLibrary((struct Library *)IntuitionBase);
    return 20;
  }
  lang_set(lang_system());
  for (i = 0; menus[i].nm_Type != NM_END; i++)
    if (menus[i].nm_Label && menus[i].nm_Label != NM_BARLABEL) menus[i].nm_Label = (STRPTR)tr((const char *)menus[i].nm_Label);
  strip = MUI_MakeObject(MUIO_MenustripNM, (ULONG)menus, 0);

  /* the mail store, in a drawer beside the program (made at the first start, with a local account) */
  {
    BPTR lock = Lock((STRPTR)"PROGDIR:Mail", ACCESS_READ);
    if (!lock) lock = CreateDir((STRPTR)"PROGDIR:Mail");
    if (lock) UnLock(lock);
  }
  err = dn_store_open("PROGDIR:Mail", &store);
  if (!err && store->nacc == 0 && !dn_account_add(store, DN_ACC_LOCAL, tr("On This Computer"), "")) err = DN_ENOMEM;
  if (!err) err = dn_store_save(store);
  if (err) snprintf(line, sizeof line, "%s: %s", tr("The mail store could not be opened"), dn_strerror(err));
  else {
    int k;
    u32 unread = 0;
    for (k = 0; k < store->nfold; k++) unread += store->fold[k]->unread;
    snprintf(line, sizeof line, tr("The mail store is open: %d folders, %lu unread."), dn_store_folder_count(store), (unsigned long)unread);
  }

  app = ApplicationObject,
    MUIA_Application_Title, (ULONG)"Dispatch",
    MUIA_Application_Version, (ULONG)verstag,
    MUIA_Application_Description, (ULONG)tr("Mail, calendar, contacts and tasks"),
    MUIA_Application_Base, (ULONG)"DISPATCH",
    MUIA_Application_Menustrip, (ULONG)strip,
    SubWindow, (ULONG)(win = WindowObject,
      MUIA_Window_Title, (ULONG)"Dispatch",
      MUIA_Window_ID, MAKE_ID('D', 'S', 'P', 'M'),
      MUIA_Window_Width, MUIV_Window_Width_Visible(80),
      MUIA_Window_Height, MUIV_Window_Height_Visible(70),
      WindowContents, (ULONG)(HGroup,
        Child, (ULONG)(VGroup, MUIA_Weight, 0,
          Child, (ULONG)(bmail = MUI_MakeObject(MUIO_Button, (ULONG)tr("Mail"))),
          Child, (ULONG)(bcal = MUI_MakeObject(MUIO_Button, (ULONG)tr("Calendar"))),
          Child, (ULONG)(bpeople = MUI_MakeObject(MUIO_Button, (ULONG)tr("People"))),
          Child, (ULONG)(btasks = MUI_MakeObject(MUIO_Button, (ULONG)tr("Tasks"))),
          Child, (ULONG)VSpace(0),
        End),
        Child, (ULONG)(VGroup, TextFrame, MUIA_Background, MUII_TextBack,
          Child, (ULONG)VSpace(0),
          Child, (ULONG)(status = TextObject, MUIA_Text_PreParse, (ULONG)"\33c", MUIA_Text_Contents, (ULONG)line, End),
          Child, (ULONG)TextObject, MUIA_Text_PreParse, (ULONG)"\33c",
            MUIA_Text_Contents, (ULONG)tr("The folder pane, message list and reading pane come next."), End,
          Child, (ULONG)VSpace(0),
        End),
      End),
    End),
  End;
  if (!app) {
    printf("%s\n", tr("Dispatch could not open its window."));
    goto done;
  }
  DoMethod(bmail, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, ID_MAIL);
  DoMethod(bcal, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, ID_CALENDAR);
  DoMethod(bpeople, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, ID_PEOPLE);
  DoMethod(btasks, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, ID_TASKS);
  DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
  set(win, MUIA_Window_Open, TRUE);

  while (running) {
    ULONG id = DoMethod(app, MUIM_Application_NewInput, (ULONG)&sigs);
    switch (id) {
    case MUIV_Application_ReturnID_Quit:
    case ID_QUIT: running = 0; break;
    case ID_ABOUT:
      MUI_Request(app, win, 0, (STRPTR)"Dispatch", (STRPTR)tr("_OK"),
                  (STRPTR)tr("\33cDispatch 0.0\n\nMail, calendar, contacts and tasks for the Amiga.\nGPL-2.0-only. Laid out the way MailCraft is."));
      break;
    case ID_MAIL: set(status, MUIA_Text_Contents, (ULONG)tr("Mail")); break;
    case ID_CALENDAR: set(status, MUIA_Text_Contents, (ULONG)tr("Calendar")); break;
    case ID_PEOPLE: set(status, MUIA_Text_Contents, (ULONG)tr("People")); break;
    case ID_TASKS: set(status, MUIA_Text_Contents, (ULONG)tr("Tasks")); break;
    }
    if (running && sigs) {
      sigs = Wait(sigs | SIGBREAKF_CTRL_C);
      if (sigs & SIGBREAKF_CTRL_C) running = 0;
    }
  }
  rc = 0;
  MUI_DisposeObject(app);
done:
  if (store) dn_store_close(store);
  CloseLibrary(MUIMasterBase);
  CloseLibrary((struct Library *)IntuitionBase);
  return rc;
}
