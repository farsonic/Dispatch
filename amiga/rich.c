/* rich.c - see rich.h: the composer's rich text as HTML, as plain text, and read back
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "rich.h"
#include "../core/dn.h"
#include "../core/charset.h"
#include "../core/vcard.h"
#include "../core/datetime.h"
#include "lang.h"

const char *const rich_face_names[RICH_NFACES + 1] = { "Arial", "Times New Roman", "Courier New", "Arial Narrow", NULL };
const char *const rich_face_fonts[RICH_NFACES] = { "QuillSans", "QuillSerif", "QuillMono", "QuillSansC" };
const char *const rich_face_css[RICH_NFACES] = { "Arial,Helvetica,sans-serif", "'Times New Roman',Times,serif", "'Courier New',Courier,monospace",
                                                 "'Arial Narrow',Arial,sans-serif" };
const int rich_sizes[RICH_NSIZES] = { 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36 };
const char *const rich_size_names[RICH_NSIZES + 1] = { "8", "9", "10", "11", "12", "14", "16", "18", "20", "24", "28", "36", NULL };
/* Outlook's standard colours, then black, grey and white */
const unsigned long rich_colors[RICH_NCOLORS] = { 0xC00000, 0xFF0000, 0xFFC000, 0xFFFF00, 0x92D050, 0x00B050, 0x00B0F0, 0x0070C0,
                                                  0x002060, 0x7030A0, 0x000000, 0x808080, 0xFFFFFF };
const char *const rich_color_names[RICH_NCOLORS + 2] = { "Automatic", "Dark Red", "Red", "Orange", "Yellow", "Light Green", "Green", "Light Blue",
                                                         "Blue", "Dark Blue", "Purple", "Black", "Gray", "White", NULL };
const unsigned long rich_hilites[RICH_NHILITES] = { 0xFFFF00, 0x00FF00, 0x00FFFF, 0xFF00FF, 0x0000FF, 0xFF0000, 0xC0C0C0, 0x808080 };
const char *const rich_hilite_names[RICH_NHILITES + 2] = { "No Color", "Yellow", "Bright Green", "Turquoise", "Pink", "Blue", "Red", "Gray 25%",
                                                           "Gray 50%", NULL };

int rich_has_format(const EText *t)
{
  long i, k;
  for (i = 0; i < t->nlines; i++) {
    const TLine *l = &t->lines[i];
    if (l->para) return 1;
    if (l->at) for (k = 0; k < l->len; k++) if (l->at[k]) return 1;
  }
  return 0;
}

/* Latin-1 bytes into b as UTF-8, escaped for HTML; spaces at a line's start or after another
   (s[-1] is looked at when first is 0) kept as &nbsp; */
static void esc2(DnBuf *b, const char *s, long n, int first);
static void esc(DnBuf *b, const char *s, long n) { esc2(b, s, n, 1); }
static void esc2(DnBuf *b, const char *s, long n, int first)
{
  long i;
  for (i = 0; i < n; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c == '&') dn_buf_adds(b, "&amp;");
    else if (c == '<') dn_buf_adds(b, "&lt;");
    else if (c == '>') dn_buf_adds(b, "&gt;");
    else if (c == '"') dn_buf_adds(b, "&quot;");
    else if (c == ' ' && ((i == 0 && (first || s[-1] == ' ')) || (i > 0 && s[i - 1] == ' '))) dn_buf_adds(b, "&nbsp;");   /* spaces typed in a row stay */
    else if (c < 32 && c != '\t') ;
    else if (c < 0x80) dn_buf_addc(b, c);
    else { dn_buf_addc(b, 0xC0 | (c >> 6)); dn_buf_addc(b, 0x80 | (c & 0x3F)); }
  }
}
/* the length of a web address starting at s (0 if none starts there) */
static long url_at(const char *s, long n)
{
  long k;
  if (n > 8 && !strncmp(s, "https://", 8)) k = 8;
  else if (n > 7 && !strncmp(s, "http://", 7)) k = 7;
  else if (n > 4 && !strncmp(s, "www.", 4)) k = 4;
  else return 0;
  while (k < n && (unsigned char)s[k] > ' ' && s[k] != '<' && s[k] != '>' && s[k] != '"' && (unsigned char)s[k] < 0x80) k++;
  while (k > 0 && strchr(".,;:!?)'", s[k - 1])) k--;
  return k > 8 ? k : 0;
}
/* a run's text (first: it starts the line), its web addresses as links */
static void run_text(DnBuf *b, const char *s, long n, int first)
{
  long i = 0, start = 0;
  while (i < n) {
    long u = (i == 0 || s[i - 1] == ' ' || s[i - 1] == '(') ? url_at(s + i, n - i) : 0;
    if (!u) { i++; continue; }
    esc2(b, s + start, i - start, first && start == 0);
    dn_buf_adds(b, "<a href=\"");
    if (s[i] == 'w') dn_buf_adds(b, "https://");
    esc(b, s + i, u);
    dn_buf_adds(b, "\">");
    esc(b, s + i, u);
    dn_buf_adds(b, "</a>");
    i += u; start = i;
  }
  esc2(b, s + start, n - start, first && start == 0);
}
static void open_run(DnBuf *b, unsigned int a)
{
  int f = (int)TA_FACE(a), z = (int)TA_SIZE(a), c = (int)TA_COLOR(a), h = (int)TA_HILITE(a);
  if (f > RICH_NFACES) f = 0;
  if (z > RICH_NSIZES) z = 0;
  if (c > RICH_NCOLORS) c = 0;
  if (h > RICH_NHILITES) h = 0;
  if (f || z || c || h) {
    dn_buf_adds(b, "<span style=\"");
    if (f) dn_buf_printf(b, "font-family:%s;", rich_face_css[f - 1]);
    if (z) dn_buf_printf(b, "font-size:%dpt;", rich_sizes[z - 1]);
    if (c) dn_buf_printf(b, "color:#%06lX;", rich_colors[c - 1]);
    if (h) dn_buf_printf(b, "background-color:#%06lX;", rich_hilites[h - 1]);
    b->n--;                                           /* the last ';' */
    if (b->p) b->p[b->n] = 0;
    dn_buf_adds(b, "\">");
  }
  if (a & TA_BOLD) dn_buf_adds(b, "<b>");
  if (a & TA_ITALIC) dn_buf_adds(b, "<i>");
  if (a & TA_UNDER) dn_buf_adds(b, "<u>");
}
static void close_run(DnBuf *b, unsigned int a)
{
  if (a & TA_UNDER) dn_buf_adds(b, "</u>");
  if (a & TA_ITALIC) dn_buf_adds(b, "</i>");
  if (a & TA_BOLD) dn_buf_adds(b, "</b>");
  if (a & TA_STYLES & ~(TA_BOLD | TA_ITALIC | TA_UNDER)) dn_buf_adds(b, "</span>");
}
static void line_html(DnBuf *b, const TLine *l, const RichPic *pics, int npics)
{
  long k = 0;
  if (!l->len) { dn_buf_adds(b, "<br>"); return; }
  while (k < l->len) {
    unsigned int a = l->at ? l->at[k] : 0;
    long e = k + 1;
    if (a & TA_PICTURE) {
      int i = (int)TA_PIC(a);
      if (i < npics && pics[i].cid) {
        dn_buf_adds(b, "<img src=\"cid:");
        esc(b, pics[i].cid, (long)strlen(pics[i].cid));
        dn_buf_adds(b, "\" alt=\"");
        dn_buf_adds(b, pics[i].name ? pics[i].name : "");     /* (names are UTF-8 already) */
        dn_buf_adds(b, "\">");
      }
      k = e;
      continue;
    }
    while (e < l->len && (l->at ? l->at[e] : 0) == a) e++;
    open_run(b, a);
    run_text(b, l->s + k, e - k, k == 0);
    close_run(b, a);
    k = e;
  }
}
char *rich_html(const EText *t, const RichPic *pics, int npics)
{
  DnBuf b;
  long i;
  int list = TP_NONE;
  dn_buf_init(&b);
  dn_buf_adds(&b, "<!DOCTYPE html>\r\n<html><head><meta charset=\"UTF-8\"></head>\r\n<body style=\"font-family:Arial,Helvetica,sans-serif;font-size:11pt\">\r\n");
  for (i = 0; i < t->nlines; i++) {
    const TLine *l = &t->lines[i];
    if (l->para != list) {
      if (list) dn_buf_adds(&b, list == TP_BULLET ? "</ul>\r\n" : "</ol>\r\n");
      if (l->para) dn_buf_adds(&b, l->para == TP_BULLET ? "<ul>\r\n" : "<ol>\r\n");
      list = l->para;
    }
    dn_buf_adds(&b, list ? "<li>" : "<div>");
    line_html(&b, l, pics, npics);
    dn_buf_adds(&b, list ? "</li>\r\n" : "</div>\r\n");
  }
  if (list) dn_buf_adds(&b, list == TP_BULLET ? "</ul>\r\n" : "</ol>\r\n");
  dn_buf_adds(&b, "</body></html>\r\n");
  return b.oom ? NULL : dn_buf_take(&b);
}
/* (round 4) an HTML reply: what was written above line qline as rich_html has it, then Outlook's
   header (the rule and the From/Sent/To/Cc/Subject lines from qline on) and the original's own
   HTML (inner: what was inside its <body>, UTF-8) */
char *rich_html_reply(const EText *t, const RichPic *pics, int npics, long qline, const char *inner)
{
  EText head = *t;
  char *h, *end;
  DnBuf b;
  long i;
  if (qline < 0 || qline >= t->nlines) return rich_html(t, pics, npics);
  head.nlines = qline;
  if (!(h = rich_html(&head, pics, npics))) return NULL;
  end = strstr(h, "</body></html>");
  dn_buf_init(&b);
  dn_buf_add(&b, h, end ? (size_t)(end - h) : strlen(h));
  dn_free(h);
  dn_buf_adds(&b, "<div style=\"border:none;border-top:solid #E1E1E1 1.0pt;padding:3.0pt 0 0 0\">\r\n<div>");
  for (i = qline + 1; i < t->nlines && t->lines[i].len; i++) {
    const TLine *l = &t->lines[i];
    const char *colon = memchr(l->s, ':', (size_t)l->len);
    if (colon) {
      dn_buf_adds(&b, "<b>");
      esc(&b, l->s, (long)(colon - l->s) + 1);
      dn_buf_adds(&b, "</b>");
      esc2(&b, colon + 1, l->len - (long)(colon - l->s) - 1, 0);
    } else esc(&b, l->s, l->len);
    dn_buf_adds(&b, "<br>\r\n");
  }
  dn_buf_adds(&b, "</div></div>\r\n<div><br></div>\r\n<div>");
  dn_buf_adds(&b, inner ? inner : "");
  dn_buf_adds(&b, "</div>\r\n</body></html>\r\n");
  return b.oom ? NULL : dn_buf_take(&b);
}
char *rich_plain(const EText *t, const RichPic *pics, int npics)
{
  DnBuf b, l1;
  long i, k;
  int number = 0;
  dn_buf_init(&b);
  dn_buf_init(&l1);
  for (i = 0; i < t->nlines; i++) {
    const TLine *l = &t->lines[i];
    dn_buf_clear(&l1);
    if (l->para == TP_BULLET) dn_buf_adds(&l1, "* ");
    if (l->para == TP_NUMBER) dn_buf_printf(&l1, "%d. ", ++number); else number = 0;
    for (k = 0; k < l->len; k++) {
      unsigned int a = l->at ? l->at[k] : 0;
      if (a & TA_PICTURE) {
        int p = (int)TA_PIC(a);
        if (p < npics) {
          /* the name is UTF-8: kept for the end, the rest converted first */
          dn_latin1_to_utf8(l1.p ? l1.p : "", l1.n, &b); dn_buf_clear(&l1);
          dn_buf_addc(&b, '['); dn_buf_adds(&b, pics[p].name ? pics[p].name : ""); dn_buf_addc(&b, ']');
        }
      } else dn_buf_addc(&l1, l->s[k]);
    }
    dn_latin1_to_utf8(l1.p ? l1.p : "", l1.n, &b);
    if (i + 1 < t->nlines) dn_buf_addc(&b, '\n');
  }
  dn_buf_free(&l1);
  return b.oom ? NULL : dn_buf_take(&b);
}

int rich_nearest(const unsigned long *pal, int n, unsigned long rgb)
{
  int i, best = 1;
  long bd = -1;
  for (i = 0; i < n; i++) {
    long dr = (long)((pal[i] >> 16) & 255) - (long)((rgb >> 16) & 255), dg = (long)((pal[i] >> 8) & 255) - (long)((rgb >> 8) & 255),
         db = (long)(pal[i] & 255) - (long)(rgb & 255), d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
    if (bd < 0 || d < bd) { bd = d; best = i + 1; }
  }
  return best;
}
static unsigned int attr_of_run(const DnRun *r)
{
  unsigned int a = 0;
  if (r->style & DN_ST_BOLD) a |= TA_BOLD;
  if (r->style & DN_ST_ITALIC) a |= TA_ITALIC;
  if (r->style & DN_ST_UNDER) a |= TA_UNDER;
  /* the face and size asked for (Arial at 11 points is the default: nothing) */
  if (r->face > DN_FACE_SANS && r->face <= DN_FACE_NARROW) a |= TA_MK_FACE(r->face);
  else if (r->style & DN_ST_MONO) a |= TA_MK_FACE(3);
  if (r->pt && r->pt != RICH_DEFAULT_PT) {
    int i, best = 0;
    for (i = 1; i < RICH_NSIZES; i++) if (abs(rich_sizes[i] - r->pt) < abs(rich_sizes[best] - r->pt)) best = i;
    if (rich_sizes[best] != RICH_DEFAULT_PT) a |= TA_MK_SIZE(best + 1);
  } else if (!r->pt && (r->style & DN_ST_BIG)) a |= TA_MK_SIZE(7);   /* 16 pt */
  else if (!r->pt && (r->style & DN_ST_SMALL)) a |= TA_MK_SIZE(2);   /* 9 pt */
  if ((r->color & DN_COLOR_SET) && (r->color & 0xFFFFFF) != 0) a |= TA_MK_COLOR(rich_nearest(rich_colors, RICH_NCOLORS, r->color & 0xFFFFFF));
  if ((r->bg & DN_COLOR_SET) && (r->bg & 0xFFFFFF) != 0xFFFFFF) a |= TA_MK_HILITE(rich_nearest(rich_hilites, RICH_NHILITES, r->bg & 0xFFFFFF));
  return a;
}
int rich_from_doc(EText *t, const DnDoc *d)
{
  EText n;
  int i, first = 1;
  DnBuf l1;
  if (!text_init(&n)) return 0;
  dn_buf_init(&l1);
  for (i = 0; i < d->nblocks; i++) {
    const DnBlock *bk = &d->blocks[i];
    u32 r;
    int para = bk->kind == DN_BK_ITEM ? (bk->number ? TP_NUMBER : TP_BULLET) : TP_NONE;
    if (bk->kind == DN_BK_IMAGE || bk->kind == DN_BK_RULE) continue;
    if (!first) text_append_attr(&n, "\n", 1, 0);
    /* an empty paragraph between two (<div><br></div>, <p>s): a line of its own */
    if (!first && bk->space && bk->kind == DN_BK_PARA && i > 0 && d->blocks[i - 1].kind == DN_BK_PARA) { n.lines[n.nlines - 1].para = TP_NONE; text_append_attr(&n, "\n", 1, 0); }
    first = 0;
    n.lines[n.nlines - 1].para = para;
    for (r = bk->run; r < bk->run + bk->nrun && r < (u32)d->nruns; r++) {
      const DnRun *rn = &d->runs[r];
      long k;
      dn_buf_clear(&l1);
      if (rn->off + rn->len > d->text.n) continue;
      dn_utf8_to_latin1(d->text.p + rn->off, rn->len, &l1);
      /* a <br> inside the block: a new line in the same list */
      for (k = 0; k < (long)l1.n; k++) if (l1.p[k] == '\n') { text_append_attr(&n, l1.p, k, attr_of_run(rn)); text_append_attr(&n, "\n", 1, 0); n.lines[n.nlines - 1].para = para; memmove(l1.p, l1.p + k + 1, l1.n - (size_t)k - 1); l1.n -= (size_t)k + 1; k = -1; }
      if (!text_append_attr(&n, l1.p ? l1.p : "", (long)l1.n, attr_of_run(rn))) { dn_buf_free(&l1); text_free(&n); return 0; }
    }
  }
  dn_buf_free(&l1);
  memcpy(n.path, t->path, sizeof n.path);
  text_free(t);
  *t = n;
  return 1;
}

void rich_font_name(unsigned int attr, int mono_default, char *out, int cap)
{
  int f = (int)TA_FACE(attr);
  const char *base = f >= 1 && f <= RICH_NFACES ? rich_face_fonts[f - 1] : mono_default ? "QuillMono" : "QuillSans";
  snprintf(out, (size_t)cap, "%s%s%s.font", base, attr & TA_BOLD ? "B" : "", attr & TA_ITALIC ? "I" : "");
}
int rich_pixels(unsigned int attr, int base)
{
  int z = (int)TA_SIZE(attr);
  if (z < 1 || z > RICH_NSIZES) return base;
  /* points to pixels as the composer's base size (11 pixels for 11 points at normal size) says */
  return (rich_sizes[z - 1] * base + RICH_DEFAULT_PT / 2) / RICH_DEFAULT_PT;
}

int rich_card(const char *name, const char *email, const char *phone, const char *company, DnBuf *out)
{
  DnContact *c = dn_contact_new();
  int r = DN_ENOMEM;
  if (!c) return r;
  if (!dn_contact_set(&c->fn, name && name[0] ? name : email ? email : "")
      && (!email || !email[0] || !dn_labeled_add(&c->email, &c->nemail, email, "internet,pref"))
      && (!phone || !phone[0] || !dn_labeled_add(&c->tel, &c->ntel, phone, "voice"))
      && (!company || !company[0] || !dn_contact_set(&c->org, company)))
    r = dn_vcard_write(c, 3, out);
  dn_contact_free(c);
  return r;
}

static void hm(DnBuf *b, int mins) { dn_buf_printf(b, "%02d:%02d", mins / 60, mins % 60); }
int rich_free_text(const DnTime *busy, int nbusy, DnTime from, int days, int tzoff, int work_from, int work_to, DnBuf *out)
{
  static const char *const wd[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
  static const char *const mo[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October",
                                    "November", "December" };
  DnTm tm;
  long day0;
  int d, shown = 0;
  dn_time_split(from, tzoff, &tm);
  day0 = dn_days_from_civil(tm.year, tm.month, tm.day);
  for (d = 0; d < days; d++) {
    long day = day0 + d;
    DnTime mid = (DnTime)(day * 86400L - (long)tzoff * 60);    /* that day's local midnight, in UTC */
    int m, first = 1, free_from = -1;
    dn_time_split(mid + 43200, tzoff, &tm);
    if (tm.wday == 0 || tm.wday == 6) continue;               /* working days only */
    dn_buf_printf(out, "%s %d %s: ", tr(wd[tm.wday]), tm.day, tr(mo[tm.month - 1]));
    /* minute by quarter hour: free unless a busy time covers it (and not before now) */
    for (m = work_from; m <= work_to; m += 15) {
      DnTime t = mid + (DnTime)m * 60;
      int i, isfree = m < work_to && t >= from;
      for (i = 0; i < nbusy && isfree; i++) if (busy[2 * i] < t + 15 * 60 && busy[2 * i + 1] > t) isfree = 0;
      if (isfree && free_from < 0) free_from = m;
      if (!isfree && free_from >= 0) {
        if (m - free_from >= 30) { if (!first) dn_buf_adds(out, ", "); hm(out, free_from); dn_buf_adds(out, " - "); hm(out, m); first = 0; }
        free_from = -1;
      }
    }
    if (first) dn_buf_adds(out, tr("busy"));
    dn_buf_addc(out, '\n');
    shown++;
  }
  return out->oom ? DN_ENOMEM : shown;
}
