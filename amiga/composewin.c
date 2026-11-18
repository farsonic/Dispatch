/*
 * composewin.c - the composer: a window of its own for each message being written (up to eight at
 * once), with the composer's ribbon (Message, Insert, Options, Format Text, Review), From (the
 * accounts), To, Cc, Bcc with addresses completed as one types (pim.h's pim_complete: the pim
 * branch's contacts, until then the people of the folders opened), Subject, the attachments, and
 * the text (Cornerstone's text view, plain text, sent format=flowed). Replies, Reply All, forwards
 * (inline or as an attachment) and drafts come from core/compose.c; a signature goes in from the
 * account's settings. Send builds the message (dn_compose_build), hands it to the protocols
 * (proto_ui.h; until they are merged it waits in the Outbox) and keeps the copy in Sent Items;
 * Save Draft keeps it in Drafts (replacing the draft it was). Closing with changes asks whether to
 * keep a draft; quitting keeps every open one in Drafts.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <dos/dos.h>
#include <libraries/mui.h>
#include <libraries/iffparse.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <clib/alib_protos.h>
#include "dispatch.h"
#include "draw.h"
#include "pim.h"
#include "pimwin.h"
#include "proto_ui.h"
#include "cs_classes.h"
#include "cs_dialog.h"
#include "cs_jobs.h"
#include "cs_util.h"
#include "cs_lang.h"
#include "../core/charset.h"
#include "../core/datetime.h"
#include "../core/header.h"
#include "../core/mime.h"
#include "../core/imap.h"
#include "../core/smtp.h"
#include "../core/html.h"
#include "rich.h"

extern DnTime dp_now(void);
extern int dp_tzoff(void);

#define NCW 8
#define CW_ACTIVATE 1950
#define CW_CLOSE 1960
#define CW_TYPED 1970           /* + slot * 4 + field (0 To, 1 Cc, 2 Bcc) */
#define CW_PICK 2010            /* + slot */
#define CW_PAINT 2030           /* + slot: a selection made with the mouse (Format Painter) */
#define NPIC 16
typedef struct Composer {
  Object *win, *ribbon, *fromlab, *from, *to, *cc, *bcclab, *bcc, *subj, *attlv, *attlist, *body, *vs;
  EText text;
  DnCompose c;
  int mode, showbcc, showfrom, receipt, followup, importance, dirty, field;
  /* (round 3) rich text: HTML or plain, the Format Painter's style, the pictures put in, the list a
     menu opened as a pop-up (0 completion, 1 font, 2 size, 3 colour, 4 highlight), the attachments
     there were before the pictures went in for building */
  int html, painter, popkind, natt_user;
  unsigned int paint_attr;
  RichPic pic[NPIC]; int npic;
  char *picdata[NPIC]; size_t picn[NPIC]; char picname[NPIC][100], piccid[NPIC][64];
  u32 acc[16]; int nacc;
  u32 src_folder, src_id, draft_id;
  char completing[8][128]; int ncomp;
  char title[120];
  /* (round 4) an HTML reply or forward: the original's HTML (inside its <body>), the line Outlook's
     rule starts on and the quoted text as it was put in (while it is unchanged, the original's own
     HTML goes out below what was written), and the original (for its pictures, cid:) */
  char *qhtml, *qtext; long qline; char *qraw; size_t qrawn;
  DnTime changed_at;          /* (round 4) when a change not yet in Drafts was first seen (timed saving) */
} Composer;
static Composer *cw[NCW];
static int active = -1;
static const char *from_names[17];
static char from_buf[16][120];

int compose_count(void) { int i, n = 0; for (i = 0; i < NCW; i++) if (cw[i]) n++; return n; }
static Composer *cur(void) { return active >= 0 && active < NCW ? cw[active] : NULL; }

/* ---------------------------------------------------------------- text both ways */
static void to_l1(const char *u, char *out, int cap) { DnBuf b; dn_buf_init(&b); dn_utf8_to_latin1(u ? u : "", u ? strlen(u) : 0, &b); cs_strlcpy(out, dn_buf_str(&b), (size_t)cap); dn_buf_free(&b); }
static char *to_utf8(const char *l1) { DnBuf b; dn_buf_init(&b); dn_latin1_to_utf8(l1 ? l1 : "", l1 ? strlen(l1) : 0, &b); return dn_buf_take(&b); }
static void list_text(const DnAddrList *l, char *out, int cap)
{
  DnBuf b;
  int i;
  dn_buf_init(&b);
  for (i = 0; i < l->n; i++) { if (i) dn_buf_adds(&b, ", "); dn_addr_display(&l->a[i], &b); }
  to_l1(dn_buf_str(&b), out, cap);
  dn_buf_free(&b);
}
static int parse_list(Object *str, DnAddrList *l)
{
  char *u = to_utf8((const char *)cs_get(str, MUIA_String_Contents));
  int r;
  dn_addrlist_free(l);
  memset(l, 0, sizeof *l);
  r = u ? dn_addr_parse(u, strlen(u), l) : DN_ENOMEM;
  dn_free(u);
  return r;
}

/* ---------------------------------------------------------------- the window */
static void att_fill(Composer *k)
{
  int i;
  DoMethod(k->attlist, MUIM_List_Clear);
  for (i = 0; i < k->c.natt; i++) {
    char l[140], nm[100], sz[16];
    to_l1(k->c.att[i].name, nm, sizeof nm);
    ml_format_size((u32)k->c.att[i].n, sz);
    snprintf(l, sizeof l, "%s (%s)", nm, sz);
    DoMethod(k->attlist, MUIM_List_InsertSingle, (ULONG)l, MUIV_List_Insert_Bottom);
  }
  set(k->attlv, MUIA_ShowMe, k->c.natt > 0);
}
static void show_fields(Composer *k)
{
  set(k->bcclab, MUIA_ShowMe, k->showbcc); set(k->bcc, MUIA_ShowMe, k->showbcc);
  set(k->fromlab, MUIA_ShowMe, k->showfrom); set(k->from, MUIA_ShowMe, k->showfrom);
}
static Object *addr_string(void) { return StringObject, StringFrame, MUIA_String_MaxLen, 2000, MUIA_CycleChain, 1, End; }
static int make_window(Composer *k, int slot)
{
  int i;
  for (i = 0, k->nacc = 0; i < ui.store->nacc && i < 16; i++) {
    DnAccount *a = ui.store->acc[i];
    char nm[100];
    to_l1(a->address && a->address[0] ? a->address : a->name, nm, sizeof nm);
    cs_strlcpy(from_buf[i], a->kind == DN_ACC_LOCAL && !(a->address && a->address[0]) ? tr("On This Computer") : nm, sizeof from_buf[i]);
    from_names[i] = from_buf[i];
    k->acc[k->nacc++] = a->id;
  }
  from_names[i] = NULL;
  k->ribbon = (Object *)NewObject(cs_ribbon_class()->mcc_Class, NULL, MUIA_CsRibbon_Def, (ULONG)&dispatch_ribbons[RB_COMPOSE], TAG_DONE);
  k->vs = cs_scrollbar(0);
  k->body = (Object *)NewObject(edit_class()->mcc_Class, NULL, MUIA_View_Text, (ULONG)&k->text, MUIA_View_VScroll, (ULONG)k->vs, MUIA_View_Wrap, TRUE,
                                MUIA_View_Pics, (ULONG)k->pic, MUIA_View_NPics, (ULONG)&k->npic, MUIA_CycleChain, 1, TAG_DONE);
  if (!k->ribbon || !k->body) return 0;
  snprintf(k->title, sizeof k->title, "%s", tr("Untitled - Message"));
  k->win = CsWindowObject,
    MUIA_Window_Title, (ULONG)k->title,
    MUIA_Window_ID, MAKE_ID('D', 'S', 'C', '0' + slot),
    MUIA_Window_Width, MUIV_Window_Width_Visible(85),
    MUIA_Window_Height, MUIV_Window_Height_Visible(85),
    WindowContents, VGroup, MUIA_Group_Spacing, 0, InnerSpacing(0, 0),
      Child, k->ribbon,
      Child, ColGroup(2), InnerSpacing(4, 2), MUIA_Group_Spacing, 2,
        Child, k->fromlab = CsLabel(tr("From"), MUIO_Label_LeftAligned),
        Child, k->from = CycleObject, MUIA_Cycle_Entries, (ULONG)from_names, MUIA_CycleChain, 1, End,
        Child, CsLabel(tr("To"), MUIO_Label_LeftAligned), Child, k->to = addr_string(),
        Child, CsLabel(tr("Cc"), MUIO_Label_LeftAligned), Child, k->cc = addr_string(),
        Child, k->bcclab = CsLabel(tr("Bcc"), MUIO_Label_LeftAligned), Child, k->bcc = addr_string(),
        Child, CsLabel(tr("Subject"), MUIO_Label_LeftAligned),
        Child, k->subj = StringObject, StringFrame, MUIA_String_MaxLen, 998, MUIA_CycleChain, 1, End,
      End,
      Child, k->attlv = ListviewObject, MUIA_Listview_List, k->attlist = ListObject, InputListFrame,
        MUIA_List_ConstructHook, MUIV_List_ConstructHook_String, MUIA_List_DestructHook, MUIV_List_DestructHook_String, End,
        MUIA_FixHeightTxt, (ULONG)"\n", MUIA_ShortHelp, (ULONG)tr("The attachments: Remove Attachment takes the selected one off."), End,
      Child, HGroup, MUIA_Group_Spacing, 0, Child, k->body, Child, k->vs, End,
    End,
  End;
  if (!k->win) return 0;
  DoMethod(app, OM_ADDMEMBER, (ULONG)k->win);
  DoMethod(k->ribbon, MUIM_Notify, MUIA_CsRibbon_Command, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, MUIV_TriggerValue);
  DoMethod(k->win, MUIM_Notify, MUIA_Window_Activate, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CW_ACTIVATE + slot);
  DoMethod(k->win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CW_CLOSE + slot);
  DoMethod(k->to, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, CW_TYPED + slot * 4);
  DoMethod(k->cc, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, CW_TYPED + slot * 4 + 1);
  DoMethod(k->bcc, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, CW_TYPED + slot * 4 + 2);
  DoMethod(k->body, MUIM_Notify, MUIA_View_Pick, MUIV_EveryTime, (ULONG)app, 2, MUIM_Application_ReturnID, CW_PICK + slot);
  DoMethod(k->body, MUIM_Notify, MUIA_View_Changed, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CW_TYPED + slot * 4 + 3);
  DoMethod(k->body, MUIM_Notify, MUIA_View_Selected, TRUE, (ULONG)app, 2, MUIM_Application_ReturnID, CW_PAINT + slot);
  DoMethod(k->vs, MUIM_Notify, MUIA_Prop_First, MUIV_EveryTime, (ULONG)k->body, 3, MUIM_Set, MUIA_View_Top, MUIV_TriggerValue);
  DoMethod(k->win, MUIM_Notify, MUIA_Window_InputEvent, (ULONG)"esc", (ULONG)app, 2, MUIM_Application_ReturnID, CW_CLOSE + slot);
  return 1;
}
static void dispose(int slot)
{
  Composer *k = cw[slot];
  if (!k) return;
  if (k->win) { set(k->win, MUIA_Window_Open, FALSE); DoMethod(app, OM_REMMEMBER, (ULONG)k->win); MUI_DisposeObject(k->win); }
  text_free(&k->text);
  dn_compose_free(&k->c);
  { int i; for (i = 0; i < k->npic; i++) dn_free(k->picdata[i]); }
  dn_free(k->qhtml); dn_free(k->qtext); dn_free(k->qraw);
  dn_free(k);
  cw[slot] = NULL;
  if (active == slot) active = -1;
  cs_redraw_window();
}

/* ---------------------------------------------------------------- filling it */
static void set_text(Composer *k, const char *utf8)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_utf8_to_latin1(utf8 ? utf8 : "", utf8 ? strlen(utf8) : 0, &b);
  text_set(&k->text, dn_buf_str(&b), (long)b.n);
  dn_buf_free(&b);
}
/* the account's signature (for new mail, or replies), "" if none */
/* (round 4) an HTML reply: the original's HTML kept to go out below what is written, while the
   quoted text isn't changed (see build) */
static void quote_html_keep(Composer *k, const char *raw, size_t n)
{
  DnMime m;
  long i, off = 0, len;
  char *all;
  if (dn_mime_parse(raw, n, &m)) return;
  if (m.html >= 0) {
    DnBuf h, in;
    dn_buf_init(&h); dn_buf_init(&in);
    dn_part_text(&m, m.html, &h);
    if (!h.oom && !dn_html_body_inner(dn_buf_str(&h), h.n, &in) && in.n) k->qhtml = dn_buf_take(&in);
    dn_buf_free(&h); dn_buf_free(&in);
  }
  dn_mime_free(&m);
  if (!k->qhtml) return;
  k->qline = -1;
  for (i = 0; i < k->text.nlines; i++) {
    if (k->text.lines[i].len >= 32 && !strncmp(k->text.lines[i].s, "________________________________", 32)) { k->qline = i; break; }
    off += k->text.lines[i].len + 1;
  }
  all = text_get(&k->text, &len);
  if (k->qline < 0 || !all || off > len || !(k->qtext = dn_strdup(all + off)) || !(k->qraw = (char *)dn_alloc(n ? n : 1))) {
    dn_free(k->qhtml); k->qhtml = NULL; dn_free(k->qtext); k->qtext = NULL;
  } else { memcpy(k->qraw, raw, n); k->qrawn = n; }
  free(all);
}
/* the quoted part as it was put in? */
static int quote_unchanged(Composer *k)
{
  long i, off = 0, len;
  char *all;
  int same;
  if (!k->qhtml || !k->qtext || k->qline < 0 || k->qline >= k->text.nlines) return 0;
  for (i = 0; i < k->qline; i++) off += k->text.lines[i].len + 1;
  if (strncmp(k->text.lines[k->qline].s, "________________________________", 32)) return 0;
  all = text_get(&k->text, &len);
  same = all && off <= len && !strcmp(all + off, k->qtext);
  free(all);
  return same;
}
/* the original's pictures its HTML shows (cid:), sent along with it */
static void quote_pictures(Composer *k)
{
  DnMime m;
  int i;
  if (!k->qraw || dn_mime_parse(k->qraw, k->qrawn, &m)) return;
  for (i = 0; i < m.np; i++) {
    DnBuf b;
    char ref[300];
    if (!m.p[i].cid || strncmp(m.p[i].type, "image/", 6)) continue;
    snprintf(ref, sizeof ref, "cid:%s", m.p[i].cid);
    if (!strstr(k->qhtml, ref)) continue;
    dn_buf_init(&b);
    if (!dn_part_bytes(&m, i, &b)) { char *fn = dn_part_filename(&m, i); dn_compose_attach(&k->c, fn ? fn : "picture", m.p[i].type, b.p ? b.p : "", b.n, m.p[i].cid); dn_free(fn); }
    dn_buf_free(&b);
  }
  dn_mime_free(&m);
}
static const char *signature(DnAccount *a, int reply)
{
  const char *id = a ? dn_kv_get(&a->kv, reply ? "signature.reply" : "signature.new") : NULL;
  DnSection *s = id ? dn_section_get(ui.store, "signature", (u32)strtoul(id, NULL, 10)) : NULL;
  const char *t = s ? dn_kv_get(&s->kv, "text") : NULL;
  return t ? t : "";
}
static DnAccount *from_account(Composer *k)
{
  LONG i = (LONG)cs_get(k->from, MUIA_Cycle_Active);
  return i >= 0 && i < k->nacc ? dn_account_get(ui.store, k->acc[i]) : dp_account();
}
static void fields_from_compose(Composer *k)
{
  char b[2000];
  list_text(&k->c.to, b, sizeof b); set(k->to, MUIA_String_Contents, (ULONG)b);
  list_text(&k->c.cc, b, sizeof b); set(k->cc, MUIA_String_Contents, (ULONG)b);
  list_text(&k->c.bcc, b, sizeof b); set(k->bcc, MUIA_String_Contents, (ULONG)b);
  if (k->c.bcc.n) k->showbcc = 1;
  to_l1(k->c.subject, b, sizeof b); set(k->subj, MUIA_String_Contents, (ULONG)b);
  if (b[0]) { snprintf(k->title, sizeof k->title, "%s - %s", b, tr("Message")); set(k->win, MUIA_Window_Title, (ULONG)k->title); }
  k->importance = k->c.importance; k->receipt = k->c.read_receipt;
}
/* new mail is HTML unless the mailbox's setting compose.format says plain */
static int compose_default_html(void) { const char *v = dn_kv_get(&ui.store->kv, "compose.format"); return !(v && !strcmp(v, "plain")); }
void compose_open(int mode, DnFolder *f, u32 id, const char *to)
{
  int slot, i;
  Composer *k;
  DnAccount *a = f ? dn_account_get(ui.store, f->account) : dp_account();
  DnBuf raw;
  for (slot = 0; slot < NCW && cw[slot]; slot++) ;
  if (slot == NCW) { dp_status("Eight messages are being written already: send or close one first."); return; }
  if (!(k = (Composer *)dn_calloc(1, sizeof *k))) return;
  dn_compose_init(&k->c);
  if (!text_init(&k->text)) { dn_free(k); return; }
  cw[slot] = k;
  k->mode = mode;
  if (!make_window(k, slot)) { dispose(slot); dp_status("The message window could not be opened."); return; }
  for (i = 0; i < k->nacc; i++) if (a && k->acc[i] == a->id) set(k->from, MUIA_Cycle_Active, i);
  k->showfrom = k->nacc > 1;
  dn_buf_init(&raw);
  if (f && id && mode != CM_NEW && mode != CM_TO && !dn_msg_read(ui.store, f, id, &raw)) {
    k->src_folder = f->id; k->src_id = id;
    if (mode == CM_DRAFT || mode == CM_RESEND) {
      /* the message as it is: its fields, text and attachments */
      DnMime m;
      if (!dn_mime_parse(raw.p, raw.n, &m)) {
        char *v;
        DnBuf t;
        int idx[32], n, j;
        if ((v = dn_field_text(&m.top, "To"))) { dn_addr_parse(v, strlen(v), &k->c.to); dn_free(v); }
        if ((v = dn_field_text(&m.top, "Cc"))) { dn_addr_parse(v, strlen(v), &k->c.cc); dn_free(v); }
        if ((v = dn_field_text(&m.top, "Bcc"))) { dn_addr_parse(v, strlen(v), &k->c.bcc); dn_free(v); }
        if ((v = dn_field_text(&m.top, "Subject"))) { dn_compose_set(&k->c.subject, v); dn_free(v); }
        if ((v = dn_field_raw(&m.top, "In-Reply-To"))) { char *p = v; while (*p == '<') p++; if (p[0] && p[strlen(p) - 1] == '>') p[strlen(p) - 1] = 0; dn_compose_set(&k->c.in_reply_to, p); dn_free(v); }
        if ((v = dn_field_raw(&m.top, "References"))) { dn_compose_set(&k->c.references, v); dn_free(v); }
        dn_buf_init(&t);
        if (m.html >= 0) {
          /* an HTML message comes back with its formatting (rich.c) */
          DnBuf h; DnDoc *doc = NULL;
          dn_buf_init(&h); dn_part_text(&m, m.html, &h);
          if (!dn_html_parse(h.p ? h.p : "", h.n, &doc) && rich_from_doc(&k->text, doc)) k->html = 1;
          if (doc) dn_doc_free(doc);
          if (!k->html) { char *x = dn_html_to_text(h.p ? h.p : "", h.n); if (x) { set_text(k, x); dn_free(x); } k->html = 1; }
          dn_buf_free(&h);
        } else { if (m.text >= 0) dn_part_text(&m, m.text, &t); set_text(k, dn_buf_str(&t)); }
        dn_buf_free(&t);
        n = dn_mime_attachments(&m, idx, NULL, 32);
        for (j = 0; j < n; j++) {
          DnBuf b;
          char *fn = dn_part_filename(&m, idx[j]);
          dn_buf_init(&b);
          if (!dn_part_bytes(&m, idx[j], &b)) dn_compose_attach(&k->c, fn ? fn : "attachment", m.p[idx[j]].type, b.p ? b.p : "", b.n, NULL);
          dn_buf_free(&b); dn_free(fn);
        }
        dn_mime_free(&m);
      }
      if (mode == CM_DRAFT) k->draft_id = id;
    } else {
      DnAddrList me;
      int j;
      static const int modes[] = { 0, DN_REPLY, DN_REPLY_ALL, DN_FORWARD, DN_FORWARD_ATTACH };
      memset(&me, 0, sizeof me);
      for (j = 0; j < ui.store->nacc; j++) if (ui.store->acc[j]->address && ui.store->acc[j]->address[0]) dn_addrlist_add(&me, "", ui.store->acc[j]->address);
      if (a) { dn_compose_set(&k->c.from.name, a->fullname ? a->fullname : ""); dn_compose_set(&k->c.from.addr, a->address ? a->address : ""); }
      if (dn_compose_respond(&k->c, raw.p, raw.n, modes[mode], DN_QUOTE_HEADER, &me, dp_tzoff())) dp_status("The message could not be read.");
      {
        /* answered in the format it came in (a forward: the format new mail has) */
        DnMime om;
        if (mode == CM_FORWARD || mode == CM_FWDATTACH) k->html = compose_default_html();
        else if (!dn_mime_parse(raw.p, raw.n, &om)) { k->html = om.html >= 0; dn_mime_free(&om); }
      }
      dn_addrlist_free(&me);
      {
        /* the signature above the quoted message */
        const char *sig = signature(a, 1);
        DnBuf t;
        dn_buf_init(&t);
        if (sig[0]) { dn_buf_adds(&t, "\n\n-- \n"); dn_buf_adds(&t, sig); }
        dn_buf_adds(&t, k->c.text ? k->c.text : "");
        set_text(k, dn_buf_str(&t));
        dn_buf_free(&t);
      }
      if (k->html && mode != CM_FWDATTACH) quote_html_keep(k, raw.p, raw.n);
    }
    fields_from_compose(k);
  } else {
    const char *sig = signature(a, 0);
    k->html = compose_default_html();
    if (sig[0]) { DnBuf t; dn_buf_init(&t); dn_buf_adds(&t, "\n\n-- \n"); dn_buf_adds(&t, sig); set_text(k, dn_buf_str(&t)); dn_buf_free(&t); }
    if (to) set(k->to, MUIA_String_Contents, (ULONG)to);
  }
  dn_buf_free(&raw);
  k->text.caret.line = 0; k->text.caret.col = 0; k->text.anchor = k->text.caret; k->text.modified = 0;
  set(k->body, MUIA_View_Rich, k->html);
  att_fill(k);
  show_fields(k);
  set(k->win, MUIA_Window_Open, TRUE);
  set(k->win, MUIA_Window_ActiveObject, (ULONG)(mode == CM_REPLY || mode == CM_REPLYALL || mode == CM_DRAFT ? k->body : k->to));
  active = slot;
  k->dirty = 0;
  DoMethod(k->body, MUIM_View_Refresh);
}

/* a composer with what c holds (To, Cc, subject, text, attachments, a calendar part), taken from c
   (which is left empty): Email Calendar, Forward Contact, Contact Attendees, Send Status Report ... */
void compose_open_with(DnCompose *c)
{
  int slot, i;
  Composer *k;
  for (i = 0; i < NCW; i++) if (!cw[i]) break;
  compose_open(CM_NEW, NULL, 0, NULL);
  for (slot = 0; slot < NCW && (!cw[slot] || slot != i); slot++) ;
  if (slot == NCW || !(k = cw[slot])) return;
  dn_addrlist_free(&k->c.to); k->c.to = c->to; memset(&c->to, 0, sizeof c->to);
  dn_addrlist_free(&k->c.cc); k->c.cc = c->cc; memset(&c->cc, 0, sizeof c->cc);
  dn_addrlist_free(&k->c.bcc); k->c.bcc = c->bcc; memset(&c->bcc, 0, sizeof c->bcc);
  if (k->c.bcc.n) k->showbcc = 1;
  dn_compose_set(&k->c.subject, c->subject ? c->subject : "");
  for (i = 0; i < c->natt; i++) dn_compose_attach(&k->c, c->att[i].name, c->att[i].type, c->att[i].data, c->att[i].n, NULL);
  if (c->calendar) { dn_free(k->c.calendar); k->c.calendar = c->calendar; c->calendar = NULL; dn_compose_set(&k->c.calendar_method, c->calendar_method); }
  fields_from_compose(k);
  if (c->text && *c->text) {
    DnBuf t;
    dn_buf_init(&t);
    dn_buf_adds(&t, c->text);
    if (signature(from_account(k), 0)[0]) { dn_buf_adds(&t, "\n\n-- \n"); dn_buf_adds(&t, signature(from_account(k), 0)); }
    set_text(k, dn_buf_str(&t));
    dn_buf_free(&t);
  }
  att_fill(k);
  set(k->win, MUIA_Window_ActiveObject, (ULONG)(k->c.to.n ? k->body : k->to));
  k->text.caret.line = 0; k->text.caret.col = 0; k->text.anchor = k->text.caret;
  DoMethod(k->body, MUIM_View_Refresh);
}

/* ---------------------------------------------------------------- the message out */
static int build(Composer *k, int keep_bcc, DnBuf *out, int check)
{
  DnAccount *a = from_account(k);
  char *u;
  long n;
  char *t;
  dn_buf_init(out);
  k->natt_user = k->c.natt;
  if (parse_list(k->to, &k->c.to) || parse_list(k->cc, &k->c.cc) || parse_list(k->bcc, &k->c.bcc)) return DN_ENOMEM;
  if (check) {
    int i;
    if (!k->c.to.n && !k->c.cc.n && !k->c.bcc.n) { cs_ask("_OK", "%s", tr("Who should get it? Type at least one address in To, Cc or Bcc.")); return DN_EINVAL; }
    for (i = 0; i < k->c.to.n + k->c.cc.n + k->c.bcc.n; i++) {
      const DnAddr *x = i < k->c.to.n ? &k->c.to.a[i] : i < k->c.to.n + k->c.cc.n ? &k->c.cc.a[i - k->c.to.n] : &k->c.bcc.a[i - k->c.to.n - k->c.cc.n];
      if (!strchr(x->addr, '@')) { char l[120]; to_l1(x->addr[0] ? x->addr : x->name, l, sizeof l); cs_ask("_OK", "\"%s\" isn't an e-mail address.", l); return DN_EINVAL; }
    }
  }
  if (a) {
    dn_compose_set(&k->c.from.name, a->fullname ? a->fullname : "");
    dn_compose_set(&k->c.from.addr, a->address && a->address[0] ? a->address : "me@localhost.invalid");
  }
  u = to_utf8((const char *)cs_get(k->subj, MUIA_String_Contents));
  dn_compose_set(&k->c.subject, u ? u : "");
  dn_free(u);
  dn_free(k->c.html); k->c.html = NULL;
  dn_free(k->c.text); k->c.text = NULL;
  k->natt_user = k->c.natt;
  if (k->html) {
    /* the HTML and its plain alternative; the pictures still in the text go with it (multipart/related) */
    int used[NPIC], i;
    long li, ci;
    memset(used, 0, sizeof used);
    for (li = 0; li < k->text.nlines; li++)
      for (ci = 0; ci < k->text.lines[li].len; ci++) {
        unsigned int at = k->text.lines[li].at ? k->text.lines[li].at[ci] : 0;
        if ((at & TA_PICTURE) && (int)TA_PIC(at) < k->npic) used[TA_PIC(at)] = 1;
      }
    for (i = 0; i < k->npic; i++) if (used[i]) dn_compose_attach(&k->c, k->picname[i], dn_mime_type_for(k->picname[i]), k->picdata[i], k->picn[i], k->piccid[i]);
    if (quote_unchanged(k)) { k->c.html = rich_html_reply(&k->text, k->pic, k->npic, k->qline, k->qhtml); quote_pictures(k); }
    else k->c.html = rich_html(&k->text, k->pic, k->npic);
    k->c.text = rich_plain(&k->text, k->pic, k->npic);
    if (!k->c.html || !k->c.text) return DN_ENOMEM;
  } else {
    t = text_get(&k->text, &n);
    u = to_utf8(t ? t : "");
    k->c.text = u;
    free(t);
  }
  k->c.importance = k->importance;
  k->c.read_receipt = k->receipt;
  k->c.flowed = prefs.flowed;
  k->c.date = dp_now(); k->c.tzoff = dp_tzoff();
  k->c.mailer = "Dispatch " DISPATCH_VERSION " (AmigaOS)";
  dn_buf_init(out);
  return dn_compose_build(&k->c, keep_bcc, out);
}
/* the pictures build() put among the attachments taken out again */
static void unbuild(Composer *k)
{
  while (k->c.natt > k->natt_user) {
    DnAttach *x = &k->c.att[--k->c.natt];
    dn_free(x->name); dn_free(x->type); dn_free(x->data); dn_free(x->cid);
  }
}
static DnFolder *kind_folder(Composer *k, int kind)
{
  DnAccount *a = from_account(k);
  DnFolder *f = a ? dn_folder_of_kind(ui.store, a->id, kind) : NULL;
  if (f) dn_folder_load(ui.store, f);
  return f;
}
static int save_draft(Composer *k)
{
  DnBuf b;
  DnFolder *d = kind_folder(k, FK_DRAFTS);
  u32 nid = 0;
  int r;
  if (!d) return DN_ENOTFOUND;
  r = build(k, 1, &b, 0);
  unbuild(k);
  if (r) { dn_buf_free(&b); return r; }
  if (dn_imap_folder_synced(ui.store, d)) {
    /* on a server: the old draft deleted, the new one added and put up at the next sync */
    if (k->draft_id && dn_msg_get(d, k->draft_id)) mc_del(ui.store, d, k->draft_id);
    if (!(r = dn_msg_add(ui.store, d, b.p, b.n, MF_DRAFT | MF_READ, dp_now(), &nid))) dn_imap_append_later(ui.store, d, nid);
  } else if (k->draft_id && dn_msg_get(d, k->draft_id)) r = dn_msg_replace(ui.store, d, k->draft_id, b.p, b.n, &nid);
  else r = dn_msg_add(ui.store, d, b.p, b.n, MF_DRAFT | MF_READ, dp_now(), &nid);
  dn_buf_free(&b);
  if (!r) { k->draft_id = nid; k->dirty = 0; k->text.modified = 0; dn_store_save(ui.store); }
  return r;
}
static void send(int slot)
{
  Composer *k = cw[slot];
  DnBuf copy;
  DnAccount *a = from_account(k);
  DnFolder *src;
  u32 nid;
  int r, started = 0;
  /* the message checked and its fields filled, then into the account's Outbox; SMTP sends it from there */
  if (build(k, 1, &copy, 1)) { unbuild(k); dn_buf_free(&copy); return; }
  dn_buf_free(&copy);
  r = a ? dn_outbox_add(ui.store, a->id, &k->c, &nid) : DN_ENOTFOUND;
  unbuild(k);
  if (r) { dp_status("The message could not be kept."); return; }
  pim_note_sent(ui.store, &k->c);                      /* who was written to, for completion */
  if (k->followup) { DnFolder *ob = dn_folder_of_kind(ui.store, a->id, FK_OUTBOX); if (ob) dn_msg_set_flags(ui.store, ob, nid, MF_FLAGGED, 0); }
  /* the draft it was goes; the message answered is marked */
  if (k->draft_id) { DnFolder *d = kind_folder(k, FK_DRAFTS); if (d && dn_msg_get(d, k->draft_id)) mc_del(ui.store, d, k->draft_id); }
  if (k->src_id && (src = dn_folder_get(ui.store, k->src_folder)) && !dn_folder_load(ui.store, src) && dn_msg_get(src, k->src_id))
    mc_flags(ui.store, src, k->src_id, k->mode == CM_REPLY || k->mode == CM_REPLYALL ? MF_ANSWERED : k->mode == CM_FORWARD || k->mode == CM_FWDATTACH ? MF_FORWARDED : 0, 0);
  dn_store_save(ui.store);
  dispose(slot);
  if (!prefs.offline && a->kind != DN_ACC_LOCAL && ui_sync_start(ui.store, a->id, 1) == DN_OK) started = 1;
  if (started) dp_status("Sending...");
  else if (prefs.offline) dp_status("Working offline: the message waits in the Outbox.");
  else if (a->kind == DN_ACC_LOCAL) dp_status("This account has no outgoing server: the message waits in the Outbox.");
  else dp_status("No TCP/IP stack is running: the message waits in the Outbox.");
  dp_clear_message();
  dp_refresh_list(1);
  dp_refresh_folders();
}
static int close_one(int slot, int asking)
{
  Composer *k = cw[slot];
  if (!k) return 1;
  if (k->dirty || k->text.modified) {
    int a = asking ? cs_ask("_Save|_Don't Save|_Cancel", "%s", tr("Do you want to keep a draft of this message?")) : 1;
    if (a == 0) return 0;
    if (a == 1 && save_draft(k)) { dp_status("The draft could not be kept."); if (asking) return 0; }
  }
  dispose(slot);
  dp_refresh_list(1);
  dp_refresh_folders();
  return 1;
}
/* (round 4) timed saving: a message changed and not kept for compose.autosave minutes (3; 0 never)
   goes to Drafts by itself, as Outlook's "save items that have not been sent" */
void compose_autosave(DnTime now)
{
  long mins = dn_kv_int(&ui.store->kv, "compose.autosave", 3);
  int i, saved = 0;
  for (i = 0; i < NCW; i++) {
    Composer *k = cw[i];
    if (!k) continue;
    if (!(k->dirty || k->text.modified)) { k->changed_at = 0; continue; }
    if (!k->changed_at) { k->changed_at = now; continue; }
    if (mins <= 0 || now < k->changed_at + (DnTime)mins * 60) continue;
    if (!save_draft(k)) saved++;
    k->changed_at = 0;
  }
  if (saved) { DnTm tm; dn_time_split(now, dp_tzoff(), &tm); dp_status("The draft was saved by itself at %02d:%02d.", tm.hour, tm.min); dp_refresh_list(1); }
}
void compose_close_all(void) { int i; for (i = 0; i < NCW; i++) if (cw[i]) close_one(i, 0); }

/* ---------------------------------------------------------------- completion */
static Object *field_obj(Composer *k, int f) { return f == 0 ? k->to : f == 1 ? k->cc : k->bcc; }
static void typed(int slot, int field)
{
  Composer *k = cw[slot];
  const char *s;
  const char *last;
  char u8[200];
  static const char *labels[9];
  struct Window *w;
  int i;
  if (!k) return;
  k->dirty = 1;
  if (field == 3) return;
  s = (const char *)cs_get(field_obj(k, field), MUIA_String_Contents);
  if (!s) return;
  last = strrchr(s, ',');
  last = last ? last + 1 : s;
  while (*last == ' ') last++;
  if (strlen(last) < 2 || strchr(last, '<') || strchr(last, '@')) return;
  {
    char *u = to_utf8(last);
    cs_strlcpy(u8, u ? u : "", sizeof u8);
    dn_free(u);
  }
  k->ncomp = pim_complete(ui.store, u8, k->completing, 8);
  if (!k->ncomp || !(w = _window(field_obj(k, field)))) return;
  for (i = 0; i < k->ncomp; i++) { char l1[128]; to_l1(k->completing[i], l1, sizeof l1); cs_strlcpy(k->completing[i], l1, sizeof k->completing[i]); labels[i] = k->completing[i]; }
  labels[i] = NULL;
  k->field = field;
  {
    Object *o = field_obj(k, field);
    /* (the list's words are names and addresses: tr() leaves them as they are) */
    cs_popup(k->body, w->LeftEdge + _mleft(o), w->TopEdge + _mbottom(o) + 1, _mwidth(o), labels, NULL, k->ncomp, -1, MUIA_View_Pick);
  }
}
static void picked(int slot)
{
  Composer *k = cw[slot];
  LONG i;
  char out[2000];
  const char *s, *last;
  Object *o;
  if (!k) return;
  i = (LONG)cs_get(k->body, MUIA_View_Pick);
  if (k->popkind) {
    /* a Format list opened from the menu */
    static const ULONG ids[5] = { 0, ID_C_FONTLIST, ID_C_SIZELIST, ID_C_COLORLIST, ID_C_HILITELIST };
    int kind = k->popkind;
    k->popkind = 0;
    if (i >= 0) compose_event(ids[kind], i);
    return;
  }
  if (i < 0 || i >= k->ncomp) return;
  o = field_obj(k, k->field);
  s = (const char *)cs_get(o, MUIA_String_Contents);
  last = strrchr(s, ',');
  {
    size_t keep = last ? (size_t)(last - s) + 1 : 0;
    if (keep >= sizeof out) keep = sizeof out - 1;
    memcpy(out, s, keep); out[keep] = 0;
  }
  snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s, ", last ? " " : "", k->completing[i]);
  SetAttrs(o, MUIA_NoNotify, TRUE, MUIA_String_Contents, (ULONG)out, TAG_DONE);
  set(k->win, MUIA_Window_ActiveObject, (ULONG)o);
}

/* ---------------------------------------------------------------- commands */
static void insert(Composer *k, const char *s) { text_insert(&k->text, s, (long)strlen(s)); DoMethod(k->body, MUIM_View_Refresh); k->dirty = 1; }
static void attach_file(Composer *k)
{
  static char path[256] = "RAM:";
  BPTR fh;
  LONG len;
  char *data;
  if (!cs_file_request(0, "Attach File", path, sizeof path, NULL)) return;
  if (!(fh = Open((STRPTR)path, MODE_OLDFILE))) { dp_status("The file could not be read."); return; }
  Seek(fh, 0, OFFSET_END); len = Seek(fh, 0, OFFSET_BEGINNING);
  if (len < 0 || len > 32L * 1024 * 1024 || !cs_memory_check((unsigned long)len * 2, "Attach File") || !(data = (char *)dn_alloc((size_t)len + 1))) { Close(fh); return; }
  if (Read(fh, data, len) == len) {
    char *nm = to_utf8((const char *)FilePart((STRPTR)path));
    dn_compose_attach(&k->c, nm ? nm : "attachment", NULL, data, (size_t)len, NULL);
    dn_free(nm);
    k->dirty = 1;
  } else dp_status("The file could not be read.");
  Close(fh);
  dn_free(data);
  att_fill(k);
}
static void attach_item(Composer *k)
{
  u32 fid = dlg_pick_folder("Attach Item", ui.folder);
  DnFolder *f = fid ? dn_folder_get(ui.store, fid) : NULL;
  DnBuf raw;
  /* the newest message of the folder chosen (the main window's selection when it is that folder) */
  DnMsg *m[1]; u32 fo[1];
  u32 id = 0;
  if (!f || dn_folder_load(ui.store, f)) return;
  if (dp_selection(m, fo, 1) && fo[0] == fid) id = m[0]->id;
  else { int i; for (i = f->nmsg - 1; i >= 0; i--) if (!(f->msg[i].flags & MF_GONE)) { id = f->msg[i].id; break; } }
  if (!id) return;
  dn_buf_init(&raw);
  if (!dn_msg_read(ui.store, f, id, &raw)) {
    DnMsg *mm = dn_msg_get(f, id);
    char nm[120];
    snprintf(nm, sizeof nm, "%s.eml", mm && mm->subject[0] ? mm->subject : "message");
    dn_compose_attach(&k->c, nm, "message/rfc822", raw.p, raw.n, NULL);
    k->dirty = 1;
    att_fill(k);
  }
  dn_buf_free(&raw);
}
static void check_names(Composer *k)
{
  int f, bad = 0;
  for (f = 0; f < 3; f++) {
    Object *o = field_obj(k, f);
    const char *s = (const char *)cs_get(o, MUIA_String_Contents);
    char out[2000], part[200];
    const char *p = s;
    out[0] = 0;
    while (p && *p) {
      const char *e = strchr(p, ',');
      size_t n = e ? (size_t)(e - p) : strlen(p);
      char c8[2][128];
      int m;
      while (n && *p == ' ') { p++; n--; }
      if (n >= sizeof part) n = sizeof part - 1;
      memcpy(part, p, n); part[n] = 0;
      while (n && part[n - 1] == ' ') part[--n] = 0;
      if (n) {
        if (!strchr(part, '@')) {
          /* the contacts first (dn_people_resolve: one person or list), then who the folders show */
          char *u = to_utf8(part);
          DnAddrList l;
          memset(&l, 0, sizeof l);
          if (u && pim_resolve(ui.store, u, &l) == DN_OK && l.n) {
            DnBuf b;
            int j;
            dn_buf_init(&b);
            for (j = 0; j < l.n; j++) { if (j) dn_buf_adds(&b, ", "); dn_addr_display(&l.a[j], &b); }
            to_l1(dn_buf_str(&b), part, sizeof part);
            dn_buf_free(&b);
          } else {
            m = pim_complete(ui.store, u ? u : "", c8, 2);
            if (m == 1) to_l1(c8[0], part, sizeof part); else bad++;
          }
          dn_addrlist_free(&l);
          dn_free(u);
        }
        snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s", out[0] ? ", " : "", part);
      }
      if (!e) break;
      p = e + 1;
    }
    SetAttrs(o, MUIA_NoNotify, TRUE, MUIA_String_Contents, (ULONG)out, TAG_DONE);
  }
  dp_status(bad ? "%d names could not be matched to addresses." : "Every name has its address.", bad);
}
/* ---------------------------------------------------------------- rich text */
static void style(Composer *k, unsigned int mask, unsigned int value)
{
  if (!k->html) return;
  text_apply_style(&k->text, mask, value);
  k->dirty = 1;
  DoMethod(k->body, MUIM_View_Refresh);
}
static void toggle_style(Composer *k, unsigned int bit)
{
  unsigned int mixed, st = text_sel_style(&k->text, &mixed);
  style(k, bit, (st & bit) && !(mixed & bit) ? 0 : bit);
}
/* Format Text > HTML or Plain Text: to plain, the formatting and pictures go (asked first) */
static void set_format(Composer *k, int html)
{
  if (html == k->html) return;
  if (!html && (rich_has_format(&k->text) || k->npic)) {
    char *p;
    if (cs_ask("_Plain Text|_Cancel", "%s", tr("Plain text drops the formatting and the pictures of this message.")) != 1) return;
    if ((p = rich_plain(&k->text, k->pic, k->npic))) { set_text(k, p); dn_free(p); }
  }
  k->html = html;
  k->dirty = 1;
  set(k->body, MUIA_View_Rich, html);
  DoMethod(k->body, MUIM_View_Refresh);
}
/* a Format list chosen from the menu: shown as a pop-up over the text */
static void format_popup(Composer *k, ULONG id)
{
  static const char *labs[RICH_NCOLORS + 3];
  const char *const *src = id == ID_C_FONTLIST ? rich_face_names : id == ID_C_SIZELIST ? rich_size_names : id == ID_C_COLORLIST ? rich_color_names : rich_hilite_names;
  struct Window *w = _window(k->body);
  int n;
  if (!k->html || !w) return;
  for (n = 0; src[n] && n < RICH_NCOLORS + 2; n++) labs[n] = id == ID_C_COLORLIST || id == ID_C_HILITELIST ? tr(src[n]) : src[n];
  labs[n] = NULL;
  k->popkind = id == ID_C_FONTLIST ? 1 : id == ID_C_SIZELIST ? 2 : id == ID_C_COLORLIST ? 3 : 4;
  cs_popup(k->body, w->LeftEdge + _mleft(k->body) + 8, w->TopEdge + _mtop(k->body) + 8, 160, labs, NULL, n, -1, MUIA_View_Pick);
}
/* Insert > Pictures: a picture file put in at the caret, sent inline (cid:) */
static void insert_picture(Composer *k)
{
  static char path[256] = "RAM:";
  BPTR fh;
  LONG len;
  char *data, *nm;
  const char *type;
  int i;
  if (!k->html) return;
  if (k->npic >= NPIC) { dp_status("A message takes %d pictures at most.", NPIC); return; }
  if (!cs_file_request(0, "Insert Picture", path, sizeof path, "#?.(png|jpg|jpeg|gif|bmp)")) return;
  nm = to_utf8((const char *)FilePart((STRPTR)path));
  type = dn_mime_type_for(nm ? nm : "");
  if (strncmp(type, "image/", 6)) { dn_free(nm); dp_status("That isn't a picture Dispatch can send inline (PNG, JPEG, GIF, BMP)."); return; }
  if (!(fh = Open((STRPTR)path, MODE_OLDFILE))) { dn_free(nm); dp_status("The file could not be read."); return; }
  Seek(fh, 0, OFFSET_END); len = Seek(fh, 0, OFFSET_BEGINNING);
  if (len <= 0 || len > 8L * 1024 * 1024 || !cs_memory_check((unsigned long)len * 3, "Insert Picture") || !(data = (char *)dn_alloc((size_t)len))) { Close(fh); dn_free(nm); return; }
  if (Read(fh, data, len) != len) { Close(fh); dn_free(data); dn_free(nm); dp_status("The file could not be read."); return; }
  Close(fh);
  i = k->npic;
  cs_strlcpy(k->picname[i], nm ? nm : "picture", sizeof k->picname[i]);
  snprintf(k->piccid[i], sizeof k->piccid[i], "image%03d.%08lx@dispatch.localhost", i + 1, (unsigned long)dp_now());
  k->picdata[i] = data; k->picn[i] = (size_t)len;
  k->pic[i].name = k->picname[i]; k->pic[i].cid = k->piccid[i]; k->pic[i].data = k->picdata[i]; k->pic[i].n = (unsigned long)k->picn[i];
  k->npic++;
  dn_free(nm);
  /* the picture's place in the text: one letter standing for it */
  k->text.style = TA_MK_PIC(i); k->text.style_pos = k->text.caret; k->text.style_set = 1;
  text_insert(&k->text, "\032", 1);
  k->text.style_set = 0;
  text_break_join(&k->text);
  k->dirty = 1;
  DoMethod(k->body, MUIM_View_Refresh);
}
/* Insert > Business Card: the owner's own card (the contact with the account's address, else the account) as a .vcf */
static void business_card(Composer *k)
{
  DnAccount *a = from_account(k);
  PimContact pc[8];
  const char *name, *email, *phone = NULL, *company = NULL;
  DnBuf b;
  char fn[120];
  int n, i;
  if (!a || !a->address || !a->address[0]) { dp_status("This account has no address of its own to make a card from."); return; }
  name = a->fullname && a->fullname[0] ? a->fullname : a->address;
  email = a->address;
  n = pim_contacts(ui.store, a->address, pc, 8);
  for (i = 0; i < n; i++) if (pc[i].email && !dn_casecmp(pc[i].email, a->address)) { if (pc[i].name && pc[i].name[0]) name = pc[i].name; phone = pc[i].phone; company = pc[i].company; break; }
  dn_buf_init(&b);
  if (rich_card(name, email, phone, company, &b) == DN_OK) {
    snprintf(fn, sizeof fn, "%s.vcf", name);
    dn_compose_attach(&k->c, fn, "text/vcard", b.p, b.n, NULL);
    att_fill(k);
    k->dirty = 1;
  } else dp_status("The card could not be made.");
  dn_buf_free(&b);
}
/* Insert > Calendar: the free times of the next working days, from the calendar, as text */
static void free_times(Composer *k)
{
  static PimEvent ev[200];
  static DnTime busy[400];
  DnTime now = dp_now();
  int n = pim_events(ui.store, now - 86400, now + 8 * 86400, ev, 200), i, nb = 0;
  DnBuf b;
  dn_buf_init(&b);
  for (i = 0; i < n; i++) if (ev[i].busy) { busy[2 * nb] = ev[i].start; busy[2 * nb + 1] = ev[i].end; nb++; }
  dn_buf_adds(&b, tr("My free times:")); dn_buf_addc(&b, '\n');
  if (rich_free_text(busy, nb, now, 7, dp_tzoff(), 9 * 60, 17 * 60, &b) >= 0) insert(k, dn_buf_str(&b));
  dn_buf_free(&b);
}
int compose_state(unsigned long id)
{
  Composer *k = cur();
  int ck = 0, en = CSS_ENABLED;
  if (!k) return 0;
  switch (id) {
  case ID_C_BCC: ck = k->showbcc; break;
  case ID_C_FROM: ck = k->showfrom; break;
  case ID_C_HIGH: ck = k->importance == DN_IMP_HIGH; break;
  case ID_C_LOW: ck = k->importance == DN_IMP_LOW; break;
  case ID_C_RECEIPT: ck = k->receipt; break;
  case ID_C_FOLLOWUP: ck = k->followup; break;
  case ID_C_PLAIN: ck = !k->html; break;
  case ID_C_HTML: ck = k->html; break;
  case ID_C_REMOVEATT: if (!k->c.natt) en = 0; break;
  case ID_C_UNDO: if (!text_can_undo(&k->text)) en = 0; break;
  case ID_C_REDO: if (!text_can_redo(&k->text)) en = 0; break;
  /* rich text: HTML messages only */
  case ID_C_BOLD: case ID_C_ITALIC: case ID_C_UNDERLINE: {
    unsigned int bit = id == ID_C_BOLD ? TA_BOLD : id == ID_C_ITALIC ? TA_ITALIC : TA_UNDER, mixed, st = text_sel_style(&k->text, &mixed);
    if (!k->html) en = 0; else ck = (st & bit) && !(mixed & bit);
    break;
  }
  case ID_C_PAINTER: if (!k->html) en = 0; else ck = k->painter; break;
  case ID_C_FONTLIST: case ID_C_SIZELIST: case ID_C_COLORLIST: case ID_C_HILITELIST: case ID_C_CLEARFMT: case ID_C_PICTURE:
    if (!k->html) en = 0;
    break;
  case ID_C_BULLETS: case ID_C_NUMBERING:
    if (k->html) ck = k->text.lines[k->text.caret.line].para == (id == ID_C_BULLETS ? TP_BULLET : TP_NUMBER);
    break;
  case ID_C_POPOUT: en = 0; break;
  }
  return en | (ck ? CSS_CHECKED : 0);
}
static void replace_text(Composer *k, int all)
{
  char what[100] = "", with[100] = "";
  if (!cs_ask_string("Replace", "Find what:", what, sizeof what) || !what[0]) return;
  if (!cs_ask_string("Replace", "Replace with:", with, sizeof with)) return;
  if (all) { long n = text_replace_all(&k->text, what, with, 0); dp_status("%ld replaced.", n); }
  else if (!text_replace(&k->text, what, with, 0)) dp_status("The words weren't found.");
  DoMethod(k->body, MUIM_View_Refresh);
  k->dirty = 1;
}
int compose_event(ULONG id, LONG value)
{
  Composer *k;
  int slot;
  if (id >= CW_ACTIVATE && id < CW_ACTIVATE + NCW) { active = (int)(id - CW_ACTIVATE); dp_refresh_states(); return 1; }
  if (id >= CW_CLOSE && id < CW_CLOSE + NCW) { close_one((int)(id - CW_CLOSE), 1); return 1; }
  if (id >= CW_TYPED && id < CW_TYPED + NCW * 4) { typed((int)((id - CW_TYPED) / 4), (int)((id - CW_TYPED) % 4)); return 1; }
  if (id >= CW_PICK && id < CW_PICK + NCW) { picked((int)(id - CW_PICK)); return 1; }
  if (id >= CW_PAINT && id < CW_PAINT + NCW) {
    /* Format Painter: the style picked up given to the text just selected */
    Composer *p = cw[id - CW_PAINT];
    if (p && p->painter && text_has_sel(&p->text)) {
      text_apply_style(&p->text, TA_STYLES, p->paint_attr);
      p->painter = 0; p->dirty = 1;
      DoMethod(p->body, MUIM_View_Refresh);
      DoMethod(p->ribbon, MUIM_CsRibbon_Refresh);
    }
    return 1;
  }
  k = cur();
  slot = active;
  if (!k) return 0;
  /* the Edit menu's commands act on the composer while it is the window in front */
  if (id == ID_CUT || id == ID_COPY || id == ID_PASTE || id == ID_UNDO || id == ID_REDO || id == ID_SELECTALL) {
    if (!cs_get(k->win, MUIA_Window_Activate)) return 0;
    id = id == ID_UNDO ? ID_C_UNDO : id == ID_REDO ? ID_C_REDO : id == ID_SELECTALL ? ID_C_SELECTALL : id;
    if (id == ID_CUT || id == ID_COPY) {
      long n;
      char *s = text_sel_get(&k->text, &n);
      if (s && n) clip_write(s, n);
      free(s);
      if (id == ID_CUT) { text_delete_sel(&k->text); k->dirty = 1; }
      DoMethod(k->body, MUIM_View_Refresh);
      return 1;
    }
    if (id == ID_PASTE) { long n; char *s = clip_read(&n); if (s) { text_insert(&k->text, s, n); free(s); k->dirty = 1; DoMethod(k->body, MUIM_View_Refresh); } return 1; }
  }
  if (id < ID_C_SEND || id > ID_C_HILITELIST) return 0;
  if (value < 0 && (id == ID_C_SYMBOLLIST || id == ID_C_SIGLIST)) value = (LONG)cs_get(k->ribbon, MUIA_CsRibbon_Value);
  if (value < 0 && (id == ID_C_FONTLIST || id == ID_C_SIZELIST || id == ID_C_COLORLIST || id == ID_C_HILITELIST)) {
    /* the ribbon's entry, else (the menu) the list as a pop-up over the text */
    value = (LONG)cs_get(k->ribbon, MUIA_CsRibbon_Value);
    set(k->ribbon, MUIA_CsRibbon_Value, -1);
    if (value < 0) { format_popup(k, id); return 1; }
  }
  switch (id) {
  case ID_C_SEND: send(slot); return 1;
  case ID_C_SAVEDRAFT: if (save_draft(k)) dp_status("The draft could not be kept."); else { dp_status("The draft is in Drafts."); dp_refresh_list(1); dp_refresh_folders(); } break;
  case ID_C_DISCARD:
    if (cs_ask("_Discard|_Cancel", "%s", tr("Throw this message away?")) == 1) {
      if (k->draft_id) { DnFolder *d = kind_folder(k, FK_DRAFTS); if (d) mc_del(ui.store, d, k->draft_id); }
      dispose(slot); dp_refresh_list(1); dp_refresh_folders();
      return 1;
    }
    break;
  case ID_C_CLOSE: close_one(slot, 1); return 1;
  case ID_C_CHECKNAMES: check_names(k); break;
  case ID_C_ADDRBOOK: {
    /* the Address Book (pimwin.c): contacts picked into To, Cc and Bcc */
    char to[2000], cc[2000], bcc[2000];
    cs_strlcpy(to, (const char *)cs_get(k->to, MUIA_String_Contents), sizeof to);
    cs_strlcpy(cc, (const char *)cs_get(k->cc, MUIA_String_Contents), sizeof cc);
    cs_strlcpy(bcc, (const char *)cs_get(k->bcc, MUIA_String_Contents), sizeof bcc);
    if (pw_address_book(to, cc, bcc, sizeof to)) {
      set(k->to, MUIA_String_Contents, (ULONG)to); set(k->cc, MUIA_String_Contents, (ULONG)cc); set(k->bcc, MUIA_String_Contents, (ULONG)bcc);
      if (bcc[0] && !k->showbcc) { k->showbcc = 1; show_fields(k); }
      k->dirty = 1;
    }
    break;
  }
  case ID_C_ATTACH: attach_file(k); break;
  case ID_C_ATTACHITEM: attach_item(k); break;
  case ID_C_REMOVEATT: {
    LONG a = (LONG)cs_get(k->attlist, MUIA_List_Active);
    if (a == MUIV_List_Active_Off) a = k->c.natt - 1;
    if (a >= 0 && a < k->c.natt) {
      int i;
      dn_free(k->c.att[a].name); dn_free(k->c.att[a].type); dn_free(k->c.att[a].data); dn_free(k->c.att[a].cid);
      for (i = (int)a; i + 1 < k->c.natt; i++) k->c.att[i] = k->c.att[i + 1];
      k->c.natt--;
      att_fill(k);
      k->dirty = 1;
    }
    break;
  }
  case ID_C_SIGLIST: case ID_C_SIG_NONE: case ID_C_SIG_FIRST: {
    DnAccount *a = from_account(k);
    const char *s = signature(a, k->mode == CM_REPLY || k->mode == CM_REPLYALL);
    if (id == ID_C_SIG_NONE && value < 0) { dlg_signatures(); break; }
    if (s[0]) { DnBuf b; dn_buf_init(&b); dn_buf_adds(&b, "\n-- \n"); dn_utf8_to_latin1(s, strlen(s), &b); insert(k, dn_buf_str(&b)); dn_buf_free(&b); }
    else dlg_signatures();
    break;
  }
  case ID_C_LINK: { char u[200] = "https://"; if (cs_ask_string("Link", "Address:", u, sizeof u) && strlen(u) > 8) insert(k, u); break; }
  case ID_C_FOLLOWUP: k->followup = !k->followup; break;
  case ID_C_HIGH: k->importance = k->importance == DN_IMP_HIGH ? DN_IMP_NORMAL : DN_IMP_HIGH; k->dirty = 1; break;
  case ID_C_LOW: k->importance = k->importance == DN_IMP_LOW ? DN_IMP_NORMAL : DN_IMP_LOW; k->dirty = 1; break;
  case ID_C_BCC: k->showbcc = !k->showbcc; show_fields(k); break;
  case ID_C_FROM: k->showfrom = !k->showfrom; show_fields(k); break;
  case ID_C_RECEIPT: k->receipt = !k->receipt; k->dirty = 1; break;
  case ID_C_DELAY: {
    DnTime t = dp_now() + 3600;
    if (dlg_date("Delay Delivery", &t)) {
      char iso[40];
      dn_date_iso(t, iso);
      dn_kv_set(&k->c.extra, "X-Dispatch-Send-After", iso);
      dp_status("The message will wait in the Outbox until then.");
      k->dirty = 1;
    }
    break;
  }
  case ID_C_REPLYTO: {
    char r[200] = "";
    list_text(&k->c.reply_to, r, sizeof r);
    if (cs_ask_string("Direct Replies To", "Address:", r, sizeof r)) {
      char *u = to_utf8(r);
      dn_addrlist_free(&k->c.reply_to); memset(&k->c.reply_to, 0, sizeof k->c.reply_to);
      if (u) { dn_addr_parse(u, strlen(u), &k->c.reply_to); dn_free(u); }
      k->dirty = 1;
    }
    break;
  }
  case ID_C_FIND: { char w[100] = ""; if (cs_ask_string("Find", "Find what:", w, sizeof w) && w[0]) { if (!text_find(&k->text, w, 0)) dp_status("The words weren't found."); DoMethod(k->body, MUIM_View_Refresh); } break; }
  case ID_C_REPLACE: replace_text(k, cs_ask("_All|_Next|_Cancel", "%s", tr("Replace every one, or the next?")) == 1); break;
  case ID_C_WORDCOUNT: {
    TCount c;
    char b[200];
    text_count(&k->text, &c);
    snprintf(b, sizeof b, tr("Words: %ld\nCharacters (no spaces): %ld\nCharacters (with spaces): %ld\nParagraphs: %ld\nLines: %ld"), c.words, c.chars_nospace, c.chars, c.paragraphs, c.lines);
    cs_ask("_OK", "%s", b);
    break;
  }
  case ID_C_DATETIME: { char b[48]; ml_format_full_date(dp_now(), dp_tzoff(), b); insert(k, b); break; }
  case ID_C_SYMBOLLIST: { const char *const *l = dc_list(ID_C_SYMBOLLIST); int n = 0; while (l && l[n]) n++; if (value >= 0 && value < n) insert(k, l[value]); break; }
  case ID_C_BULLETS: case ID_C_NUMBERING:
    if (k->html) {
      int want = id == ID_C_BULLETS ? TP_BULLET : TP_NUMBER;
      text_set_para(&k->text, k->text.lines[k->text.caret.line].para == want ? TP_NONE : want);
      DoMethod(k->body, MUIM_View_Refresh); k->dirty = 1;
    } else insert(k, id == ID_C_BULLETS ? "\267 " : "1. ");
    break;
  case ID_C_HTML: case ID_C_PLAIN: set_format(k, id == ID_C_HTML); break;
  case ID_C_BOLD: toggle_style(k, TA_BOLD); break;
  case ID_C_ITALIC: toggle_style(k, TA_ITALIC); break;
  case ID_C_UNDERLINE: toggle_style(k, TA_UNDER); break;
  case ID_C_FONTLIST: if (value >= 0 && value < RICH_NFACES) style(k, TA_M_FACE, TA_MK_FACE(value + 1)); break;
  case ID_C_SIZELIST: if (value >= 0 && value < RICH_NSIZES) style(k, TA_M_SIZE, TA_MK_SIZE(value + 1)); break;
  case ID_C_COLORLIST: if (value >= 0 && value <= RICH_NCOLORS) style(k, TA_M_COLOR, TA_MK_COLOR(value)); break;
  case ID_C_HILITELIST: if (value >= 0 && value <= RICH_NHILITES) style(k, TA_M_HILITE, TA_MK_HILITE(value)); break;
  case ID_C_CLEARFMT:
    if (!k->html) break;
    style(k, TA_STYLES, 0);
    text_set_para(&k->text, TP_NONE);
    DoMethod(k->body, MUIM_View_Refresh);
    break;
  case ID_C_PAINTER:
    if (k->painter) k->painter = 0;
    else { k->paint_attr = text_sel_style(&k->text, NULL) & TA_STYLES; k->painter = 1; dp_status("Select the text to give this formatting to."); }
    break;
  case ID_C_PICTURE: insert_picture(k); break;
  case ID_C_BUSINESSCARD: business_card(k); break;
  case ID_C_CALENDAR: free_times(k); break;
  case ID_C_INDENT: text_indent(&k->text, 0); DoMethod(k->body, MUIM_View_Refresh); k->dirty = 1; break;
  case ID_C_UNDO: text_undo(&k->text); DoMethod(k->body, MUIM_View_Refresh); break;
  case ID_C_REDO: text_redo(&k->text); DoMethod(k->body, MUIM_View_Refresh); break;
  case ID_C_SELECTALL: text_select_all(&k->text); DoMethod(k->body, MUIM_View_Refresh); break;
  default: return 1;
  }
  if (cw[slot]) DoMethod(k->ribbon, MUIM_CsRibbon_Refresh);
  return 1;
}
