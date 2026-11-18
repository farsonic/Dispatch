/*
 * progresswin.c - Send/Receive > Show Progress: Outlook's "Send/Receive Progress" window, a window
 * of its own beside the main one (not modal: mail goes on being read while it runs). A line per
 * step (each account's sending, then its IMAP sync or POP3 download) with what it is doing and how
 * far it has got, or done, failed (and why), waiting or cancelled; a gauge over all the steps;
 * Cancel All (stops what runs: the protocols leave the store as it was at the last message) and
 * Close. It is refreshed from the main loop after each step (progress_refresh).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <libraries/mui.h>
#include <libraries/iffparse.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "draw.h"
#include "proto_ui.h"
#include "cs_dialog.h"
#include "cs_theme.h"
#include "cs_util.h"
#include "cs_lang.h"

#define PW_CANCEL 2100
#define PW_CLOSE 2101
#define NJOB 32
static Object *pwin, *plist, *pgauge, *pcancel, *pclose, *ptext;
static char lines[NJOB][200];
static int nlines;
static ULONG lastsec;

static void make(void)
{
  if (pwin) return;
  pwin = CsWindowObject,
    MUIA_Window_Title, (ULONG)tr("Send/Receive Progress"),
    MUIA_Window_ID, MAKE_ID('D', 'S', 'P', 'R'),
    MUIA_Window_Width, 380,
    WindowContents, VGroup, CS_DLG,
      Child, ptext = TextObject, MUIA_Text_Contents, (ULONG)"", End,
      Child, pgauge = GaugeObject, GaugeFrame, MUIA_Gauge_Horiz, TRUE, MUIA_Gauge_Max, 1000, MUIA_FixHeightTxt, (ULONG)"A", End,
      Child, ListviewObject, MUIA_Listview_Input, FALSE, MUIA_Listview_List, plist = ListObject, ReadListFrame, MUIA_Font, cs_dialog_font() ? (ULONG)cs_dialog_font() : (ULONG)MUIV_Font_List,
        MUIA_List_ConstructHook, MUIV_List_ConstructHook_String, MUIA_List_DestructHook, MUIV_List_DestructHook_String, End,
        MUIA_FixHeightTxt, (ULONG)"\n\n\n\n\n", End,
      Child, HGroup, Child, pcancel = CsButton(tr("_Cancel All")), Child, HSpace(0), Child, pclose = CsButton(tr("C_lose")), End,
    End,
  End;
  if (!pwin) return;
  DoMethod(app, OM_ADDMEMBER, (ULONG)pwin);
  DoMethod(pwin, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, PW_CLOSE);
  DoMethod(pcancel, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, PW_CANCEL);
  DoMethod(pclose, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, PW_CLOSE);
}
static const char *kind_word(int k) { return k == 0 ? tr("Sending") : k == 1 ? tr("Receiving (IMAP)") : k == 3 ? tr("Calendars and contacts") : tr("Receiving (POP3)"); }
void progress_refresh(int force)
{
  UiJobInfo j[NJOB];
  int n, i, changed = 0;
  ULONG sec = 0, mic = 0;
  long whole = 0;
  char head[160];
  if (!pwin || !cs_get(pwin, MUIA_Window_Open)) return;
  CurrentTime(&sec, &mic);
  if (!force && sec == lastsec) return;                       /* at most once a second while it runs */
  lastsec = sec;
  n = ui_sync_jobs(j, NJOB);
  for (i = 0; i < n; i++) {
    char l[200], acc[80], step[120];
    DnAccount *a = dn_account_get(ui.store, j[i].account);
    dp_l1(a ? a->name : "", acc, sizeof acc);
    switch (j[i].state) {
    case 0: snprintf(step, sizeof step, "%s", tr("waiting")); break;
    case 1:
      if (j[i].total) snprintf(step, sizeof step, tr("%s: %lu of %lu"), j[i].kind == 0 ? tr("Outbox") : j[i].what, (unsigned long)j[i].done, (unsigned long)j[i].total);
      else snprintf(step, sizeof step, "%s...", j[i].kind == 0 ? tr("Outbox") : j[i].what[0] ? j[i].what : tr("connecting"));
      whole += j[i].total ? (long)(1000UL * j[i].done / j[i].total) : 0;
      break;
    case 2: snprintf(step, sizeof step, "%s", tr("done")); whole += 1000; break;
    case 3: { char e[110]; dp_l1(tr(j[i].err), e, sizeof e); snprintf(step, sizeof step, tr("failed: %s"), e); whole += 1000; break; }
    default: snprintf(step, sizeof step, "%s", tr("cancelled")); whole += 1000; break;
    }
    snprintf(l, sizeof l, "%s - %s: %s", acc, kind_word(j[i].kind), step);
    if (i >= nlines || strcmp(l, lines[i])) { cs_strlcpy(lines[i], l, sizeof lines[i]); changed = 1; }
  }
  if (n != nlines) changed = 1;
  nlines = n;
  if (changed) {
    set(plist, MUIA_List_Quiet, TRUE);
    DoMethod(plist, MUIM_List_Clear);
    for (i = 0; i < n; i++) DoMethod(plist, MUIM_List_InsertSingle, (ULONG)lines[i], MUIV_List_Insert_Bottom);
    set(plist, MUIA_List_Quiet, FALSE);
  }
  set(pgauge, MUIA_Gauge_Current, n ? whole / n : 0);
  if (ui_sync_running()) snprintf(head, sizeof head, "%s", tr("Send/Receive is running."));
  else if (n) snprintf(head, sizeof head, "%s", tr("Send/Receive is done."));
  else snprintf(head, sizeof head, "%s", tr("Nothing is being sent or received."));
  set(ptext, MUIA_Text_Contents, (ULONG)head);
  set(pcancel, MUIA_Disabled, !ui_sync_running());
}
void progress_open(void)
{
  make();
  if (!pwin) { dp_status("The window could not be opened."); return; }
  set(pwin, MUIA_Window_Open, TRUE);
  progress_refresh(1);
}
int progress_event(ULONG id)
{
  if (id == PW_CANCEL) { ui_sync_cancel(); dp_status("Send/Receive cancelled."); progress_refresh(1); return 1; }
  if (id == PW_CLOSE) { if (pwin) set(pwin, MUIA_Window_Open, FALSE); return 1; }
  return 0;
}
