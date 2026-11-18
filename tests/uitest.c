/*
 * uitest.c - native tests of the interface's portable parts (amiga/ files with no AmigaOS calls):
 * the command table, menus within Intuition's limits, the icons, every ribbon tab fitting a
 * 640-pixel window in every language (classic and simplified, measured with the real QuillSans 11
 * screen font in tests/fonts), translated words fitting where they are drawn, the message list
 * (filtering, sorting, conversations, groups, rows, places, selection, keys, speed with 20,000
 * messages), the folder pane, the reading pane's layout, Undo/Redo, address completion, dates and
 * sizes as the list writes them. Built by tools/test.sh with the sanitizers:
 *   cc ... core/(all) amiga/(the portable files) tests/uitest.c
 * Run from the repository root. TMP=<dir> for the files it makes.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../core/dn.h"
#include "../core/store.h"
#include "../core/datetime.h"
#include "../core/html.h"
#include "../core/thread.h"
#include "../amiga/dcmd.h"
#include "../amiga/lang.h"
#include "../amiga/mlist.h"
#include "../amiga/fpane.h"
#include "../amiga/rlayout.h"
#include "../amiga/undo.h"
#include "../amiga/pim.h"
#include "../amiga/etext.h"
#include "../amiga/cs_util.h"

static int t_run, t_fail;
static const char *t_name = "";
#define CHECK(c) do { t_run++; if (!(c)) { t_fail++; printf("FAIL %s (%s:%d): %s\n", t_name, __FILE__, __LINE__, #c); } } while (0)
#define CHECK_INT(g, w) do { long g_ = (long)(g), w_ = (long)(w); t_run++; if (g_ != w_) { t_fail++; printf("FAIL %s (%s:%d): %s = %ld, want %ld\n", t_name, __FILE__, __LINE__, #g, g_, w_); } } while (0)
#define CHECK_STR(g, w) do { const char *g_ = (g), *w_ = (w); t_run++; if (!g_ || strcmp(g_, w_)) { t_fail++; printf("FAIL %s (%s:%d): %s = \"%s\", want \"%s\"\n", t_name, __FILE__, __LINE__, #g, g_ ? g_ : "(null)", w_); } } while (0)
#define RUN(f) do { t_name = #f; f(); } while (0)

static char tmpdir[512];
static const char *fresh_dir(const char *name)
{
  static char d[700];
  char cmd[2000];
  snprintf(d, sizeof d, "%s/%s", tmpdir, name);
  snprintf(cmd, sizeof cmd, "mkdir -p '%s' && cd '%s' && rm -f store.txt store.new store.old f*.mbx f*.idx f*.new", d, d);
  if (system(cmd) != 0) printf("could not make %s\n", d);
  return d;
}

/* ---------------------------------------------------------------- the screen font */
static int fw[257], fhi, flo, font_ok;
static unsigned g32(const unsigned char *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static int g16(const unsigned char *p) { return (short)(p[0] << 8 | p[1]); }
/* an Amiga bitmap font file's widths (its CharSpace + CharKern, or its XSize) */
static int load_font(const char *path, int *w)
{
  FILE *f = fopen(path, "rb");
  unsigned char b[8192], *d;
  long n, i, k;
  unsigned cspace, ckern;
  int xs, lo, hi;
  if (!f) return 0;
  n = (long)fread(b, 1, sizeof b, f);
  fclose(f);
  for (i = 0; i + 8 < n; i += 2) if ((g32(b + i) & 0x3FFFFFFF) == 0x3E9) break;
  if (i + 8 >= n) return 0;
  d = b + i + 8;
  d += 4 + 14 + 2 + 2 + 4 + 32 + 20;                    /* to the TextFont's tf_YSize */
  xs = g16(d + 4); lo = d[12]; hi = d[13];
  cspace = g32(d + 14 + 10); ckern = g32(d + 14 + 14);
  d = b + i + 8;
  for (k = 0; k < 257; k++) w[k] = xs;
  for (k = lo; k <= hi + 1 && k < 257; k++) {
    int sp = cspace ? g16(d + cspace + 2 * (k - lo)) : xs, kn = ckern ? g16(d + ckern + 2 * (k - lo)) : 0;
    w[k] = sp + kn;
  }
  flo = lo; fhi = hi;
  return 1;
}
static long textw(void *ctx, const char *s)
{
  long w = 0;
  for (; *s; s++) { int c = (unsigned char)*s; w += c >= flo && c <= fhi ? fw[c] : fw[fhi + 1]; }
  return w;
}
static long textwn(void *ctx, int style, const char *s, int n)
{
  long w = 0;
  int i;
  for (i = 0; i < n; i++) { int c = (unsigned char)s[i]; w += c >= flo && c <= fhi ? fw[c] : fw[fhi + 1]; }
  return (style & DN_ST_BOLD) ? w + n / 4 : w;
}
static int fonth(void *ctx, int style) { return style & DN_ST_BIG ? 15 : 12; }

/* ---------------------------------------------------------------- commands, menus, icons */
static int menu_problems;
static void report(const char *line) { printf("  menu: %s\n", line); menu_problems++; }
static void commands(void)
{
  int i, k, n = cs_cmd_count(), r, t, g;
  for (i = 0; i < n; i++)
    for (k = i + 1; k < n; k++) if (cs_cmd_at(i)->id == cs_cmd_at(k)->id) { printf("  command %lu twice\n", cs_cmd_at(i)->id); CHECK(0); }
  CHECK(n == dispatch_ncommands);
  menu_problems = 0;
  CHECK_INT(cs_menu_check(dispatch_menus, report), 0);
  /* every icon well formed and on the grid */
  for (i = 0; i < DISPATCH_NICONS; i++) {
    int c = cs_icon_check(dispatch_icons[i]);
    if (c) printf("  icon %s: %d\n", dispatch_icon_names[i], c);
    CHECK(c == 0);
  }
  CHECK(cs_icon_count_app() == DISPATCH_NICONS);
  /* every ribbon item a known command with an icon; every drop-down a list */
  for (r = 0; r < RB_N; r++)
    for (t = 0; t < dispatch_ribbons[r].ntabs; t++)
      for (g = 0; g < dispatch_ribbons[r].tabs[t].n; g++) {
        const CsRbGroup *gr = &dispatch_ribbons[r].tabs[t].groups[g];
        for (i = 0; i < gr->n; i++) {
          const CsRbItem *it = &gr->items[i];
          const CsCommand *c = cs_cmd_find(it->id);
          if (!c) printf("  ribbon item %lu unknown\n", it->id);
          CHECK(c != NULL);
          if (c && !cs_rb_item_icon(it)) printf("  ribbon item %s has no icon\n", c->label);
          CHECK(cs_rb_item_icon(it) != 0);
          if (it->kind == CSK_DROP || it->kind == CSK_SPLIT) { if (!it->list) printf("  %s: no list\n", c ? c->label : "?"); CHECK(it->list != NULL); }
        }
      }
  /* the lists run the commands their entries name */
  CHECK(dc_list_target(ID_FOLLOWLIST, 1) == ID_FLAG_TOMORROW);
  CHECK(dc_list_target(ID_FOLLOWLIST, -1) == ID_FLAG);
  CHECK(dc_list_target(ID_READLIST, 2) == ID_READ_OFF);
  CHECK(dc_list_target(ID_ARRANGELIST, 3) == ID_SORT_SUBJECT);
  {
    const char *const labs[] = { "Inbox", "Projects", "Other Folder..." };
    const unsigned long ids[] = { ID_MOVE, ID_MOVE, ID_MOVE };
    dc_set_list(ID_MOVELIST, labs, ids, 3);
    CHECK_STR(dc_list(ID_MOVELIST)[1], "Projects");
    CHECK(dc_list(ID_MOVELIST)[3] == NULL);
  }
  /* the command search finds commands in the language shown */
  {
    unsigned long ids[8];
    int m;
    lang_set(LANG_EN);
    m = cs_cmd_search("reply all", ids, 8);
    CHECK(m >= 1 && ids[0] == ID_REPLYALL);
    lang_set(LANG_DE);
    m = cs_cmd_search("allen antworten", ids, 8);
    CHECK(m >= 1 && ids[0] == ID_REPLYALL);
    lang_set(LANG_EN);
  }
}

/* every ribbon tab of every ribbon, in every language, classic and simplified, in a 640 window */
static void ribbon_fit(void)
{
  CsRbMetrics m;
  CsRbLayout *l = (CsRbLayout *)malloc(sizeof *l);
  int lang, r, t, simple, widths[2] = { 618, 1000 }, wi, bad = 0, collapsed1000 = 0;
  m.fh = 11; m.textw = textw; m.ctx = NULL;
  CHECK(font_ok);
  for (simple = 0; simple < 2; simple++)
    for (lang = 0; lang < UI_NLANG; lang++) {
      lang_set(lang);
      cs_rb_simple = simple;
      for (r = 0; r < RB_N; r++)
        for (t = 0; t < dispatch_ribbons[r].ntabs; t++)
          for (wi = 0; wi < 2; wi++) {
            int i, last = 0;
            cs_rb_layout(&dispatch_ribbons[r], t, widths[wi], 0, 0, &m, l);
            if (l->tab != t) continue;                    /* (a contextual tab not shown now) */
            if (l->overflow) { printf("  %s ribbon %d tab %s: %d pixels too wide at %d%s\n", lang_code(lang), r, dispatch_ribbons[r].tabs[t].name, l->overflow, widths[wi], simple ? " (simplified)" : ""); bad++; }
            for (i = 0; i < l->nitem; i++) if (l->item[i].x1 > last) last = l->item[i].x1;
            if (last >= widths[wi]) { printf("  %s ribbon %d tab %s: an item past the edge\n", lang_code(lang), r, dispatch_ribbons[r].tabs[t].name); bad++; }
            /* the tabs and the Quick Access buttons don't overlap */
            for (i = 0; i < dispatch_ribbons[r].ntabs && i < CS_RB_MAXTABS; i++)
              if (l->tabbox[i].x0 >= 0 && l->qa[0].x0 >= 0 && l->tabbox[i].x1 >= l->qa[0].x0) { printf("  %s ribbon %d: tab %d under Quick Access\n", lang_code(lang), r, i); bad++; }
            if (wi == 1 && !simple && lang == 0) for (i = 0; i < l->ngroup; i++) collapsed1000 += l->collapsed[i];
          }
    }
  CHECK_INT(bad, 0);
  /* on a wide screen (1000 pixels) the English classic ribbon collapses nothing */
  CHECK_INT(collapsed1000, 0);
  /* the simplified ribbon is one row: lower than the classic one */
  cs_rb_simple = 1;
  {
    int hs = cs_rb_height(11, 0);
    cs_rb_simple = 0;
    CHECK(hs < cs_rb_height(11, 0));
    CHECK_INT(cs_rb_height(11, 0), 97);
  }
  /* at 640 the Home tab collapses groups from the right, as Quill's does, and the first stays whole */
  lang_set(LANG_DE);
  cs_rb_layout(&dispatch_ribbons[RB_MAIL], 0, 618, 0, 0, &m, l);
  {
    int g, nc = 0;
    for (g = 0; g < l->ngroup; g++) nc += l->collapsed[g];
    printf("  Home at 640 in German: %s, %d of %d groups collapsed\n", l->squeeze ? "squeezed" : "whole", nc, l->ngroup);
    CHECK(l->squeeze || nc);
    CHECK(!l->collapsed[0]);
  }
  lang_set(LANG_EN);
  free(l);
}

/* words drawn in places of a fixed width fit them (German is the longest) */
static void langfit(void)
{
  int lang, i, bad = 0, n;
  const CsWords *tab = lang_table(&n);
  static const char *const rail[] = { "Mail", "Calendar", "People", "Tasks" };
  static const char *const days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
  for (lang = 0; lang < UI_NLANG; lang++) {
    lang_set(lang);
    /* the folder pane (150 pixels wide at 640 with the reading pane at the bottom; less its indent and
       count) shows the standard folders whole */
    for (i = FK_INBOX; i < FK_COUNT; i++) if (textw(NULL, tr(dn_folder_kind_title(i))) > 112) { printf("  %s: folder \"%s\" too wide\n", lang_code(lang), tr(dn_folder_kind_title(i))); bad++; }
    /* the rail's words fit under its icons (the rail is 56 pixels wide) */
    for (i = 0; i < 4; i++) if (textw(NULL, tr(rail[i])) > 54) { printf("  %s: rail \"%s\" too wide\n", lang_code(lang), tr(rail[i])); bad++; }
    /* the weekdays in the list's dates are short */
    for (i = 0; i < 7; i++) if (textw(NULL, tr(days[i])) > 30) { printf("  %s: \"%s\" too wide\n", lang_code(lang), tr(days[i])); bad++; }
    /* the one-line list's column titles fit their columns at 640 */
    {
      MlCols c;
      ml_columns(300, textw, NULL, &c);
      for (i = 0; i < MLC_N; i++) if (c.w[i] && textw(NULL, tr(ml_column_title(i))) > c.w[i] - 4) { printf("  %s: column \"%s\" too wide\n", lang_code(lang), tr(ml_column_title(i))); bad++; }
    }
    /* every group heading the list can show has its words */
    {
      DnGroup g;
      memset(&g, 0, sizeof g);
      for (i = DN_GRP_PINNED; i <= DN_GRP_NOCATEGORY; i++) {
        if (i == DN_GRP_TEXT) continue;
        g.kind = i; g.arg = 1;
        if (lang && !strcmp(tr(dn_group_label(&g)), dn_group_label(&g)) && strcmp(dn_group_label(&g), "Category")) { printf("  %s: group \"%s\" not translated\n", lang_code(lang), dn_group_label(&g)); bad++; }
      }
    }
  }
  /* every row of the table translated in all four */
  for (i = 0; i < n; i++) for (lang = 1; lang < UI_NLANG; lang++) if (!tab[i].s[lang] || !tab[i].s[lang][0]) bad++;
  lang_set(LANG_EN);
  CHECK_INT(bad, 0);
}

/* ---------------------------------------------------------------- the message list */
static DnMsg *fake_msgs(int n, DnTime now, char **strs)
{
  DnMsg *m = (DnMsg *)calloc((size_t)n, sizeof *m);
  int i;
  char *s = (char *)calloc((size_t)n, 64);
  *strs = s;
  for (i = 0; i < n; i++) {
    char *p = s + i * 64;
    m[i].id = (u32)i + 1;
    m[i].received = m[i].date = now - (DnTime)(i * 3700);       /* about an hour apart, the newest first */
    m[i].flags = (i % 3) ? MF_READ : 0;
    if (i % 7 == 0) m[i].flags |= MF_ATTACH;
    if (i % 11 == 0) m[i].flags |= MF_FLAGGED;
    snprintf(p, 64, "Sender %d", i % 50);
    m[i].from_name = p;
    m[i].from_addr = "someone@example.org";
    m[i].rcpt = "me@example.com";
    m[i].subject = (i % 5) ? "Budget" : "Plans";
    m[i].preview = "";
    m[i].srvid = "";
    m[i].len = (u32)(1000 + i * 37);
    m[i].msgid = dn_hash(&i, sizeof i);
    m[i].root = (i % 10 < 3 && i >= 10) ? m[i - (i % 10)].msgid : m[i].msgid;   /* small conversations */
    if (i % 10 && i % 10 < 3 && i >= 10) m[i].parent = m[i].root;
    m[i].len = 5000;
  }
  return m;
}
static int keep_budget(void *ctx, const DnMsg *m, u32 f) { return !strcmp(m->subject, "Budget"); }
static void message_list(void)
{
  MlView v;
  DnTime now = dn_time_make(2026, 11, 18, 15, 0, 0, 0);   /* a Wednesday */
  char *strs;
  int n = 200, r, i, g, total;
  DnMsg *m = fake_msgs(n, now, &strs), *sel[300];
  ml_init(&v);
  v.now = now; v.week_start = 1;
  v.h_msg = 36; v.h_group = 20; v.h_child = 18;
  CHECK(ml_add_source(&v, m, n, 7));
  CHECK_INT(ml_build(&v), DN_OK);
  CHECK_INT(v.nitem, n);
  /* grouped by date, newest first: Today first */
  CHECK(v.nrow > n);
  CHECK(v.row[0].kind == ML_GROUP);
  CHECK_STR(dn_group_label(&v.group[0].g), "Today");
  CHECK(v.row[1].kind == ML_MSG && ml_row_msg(&v, 1) == &m[0]);
  for (g = 0, total = 0; g < v.ngroup; g++) total += v.group[g].count;
  CHECK_INT(total, n);
  CHECK(ml_folder_of(&v, &m[5]) == 7);
  /* places: rows one after another, binary search */
  CHECK_INT(ml_row_y(&v, 0), 0);
  CHECK_INT(ml_row_y(&v, 1), 20);
  CHECK_INT(ml_row_y(&v, 2), 56);
  CHECK_INT(ml_row_at(&v, 0), 0);
  CHECK_INT(ml_row_at(&v, 19), 0);
  CHECK_INT(ml_row_at(&v, 20), 1);
  CHECK_INT(ml_row_at(&v, 55), 1);
  CHECK_INT(ml_row_at(&v, ml_height(&v)), -1);
  for (r = 0; r < v.nrow; r++) if (ml_row_at(&v, ml_row_y(&v, r) + ml_row_h(&v, r) / 2) != r) break;
  CHECK_INT(r, v.nrow);
  {
    int a, b;
    ml_visible(&v, 30, 100, &a, &b);
    CHECK_INT(a, 1);
    CHECK(b >= 3);
    CHECK_INT(ml_scroll_to(&v, 10, 0, 100), ml_row_y(&v, 10) + ml_row_h(&v, 10) - 100);
    CHECK_INT(ml_scroll_to(&v, 1, 500, 100), 20);
  }
  /* closing the first group hides its rows and keeps its heading */
  {
    int before = v.nrow, cnt = v.group[0].count;
    CHECK(ml_toggle(&v, 0));
    CHECK_INT(v.nrow, before - cnt);
    CHECK(v.row[1].kind == ML_GROUP);
    CHECK(ml_toggle(&v, 0));
    CHECK_INT(v.nrow, before);
    /* and stays closed when the list is made again */
    ml_toggle(&v, 0);
    ml_build(&v);
    CHECK_INT(v.nrow, before - cnt);
    ml_expand_all(&v, 1);
    CHECK_INT(v.nrow, before);
    ml_expand_all(&v, 0);
    CHECK_INT(v.nrow, v.ngroup);
    ml_expand_all(&v, 1);
  }
  /* selection: one, ranges, toggles; it survives a new sort */
  ml_select(&v, 1, ML_SEL_ONLY);
  CHECK(ml_is_selected(&v, 1));
  ml_select(&v, 4, ML_SEL_RANGE);
  CHECK_INT(ml_selected(&v, sel, 300), 4);
  ml_select(&v, 1, ML_SEL_ONLY);
  ml_select(&v, 3, ML_SEL_TOGGLE);
  CHECK_INT(ml_selected(&v, sel, 300), 2);
  CHECK(sel[0] == ml_row_msg(&v, 1));
  v.sort = DN_SORT_FROM; v.descending = 0;
  ml_build(&v);
  CHECK_INT(ml_selected(&v, NULL, 0), 2);
  CHECK(v.row[0].kind == ML_GROUP && v.group[0].g.kind == DN_GRP_TEXT);
  CHECK_STR(dn_group_label(&v.group[0].g), "Sender 0");
  /* a heading selects its messages */
  ml_select(&v, 0, ML_SEL_ONLY);
  CHECK_INT(ml_selected(&v, NULL, 0), v.group[0].count);
  ml_select_all(&v);
  CHECK_INT(ml_selected(&v, NULL, 0), n);
  /* keys */
  v.sort = DN_SORT_DATE; v.descending = 1;
  ml_build(&v);
  ml_select(&v, 1, ML_SEL_ONLY);
  CHECK_INT(ml_key(&v, ML_KEY_DOWN, 5, 0), 2);
  CHECK_INT(ml_key(&v, ML_KEY_UP, 5, 0), 1);
  CHECK_INT(ml_key(&v, ML_KEY_HOME, 5, 0), 0);
  CHECK_INT(ml_key(&v, ML_KEY_END, 5, 0), v.nrow - 1);
  CHECK_INT(ml_key(&v, ML_KEY_PGUP, 5, 0), v.nrow - 5);
  ml_select(&v, 3, ML_SEL_ONLY);
  CHECK_INT(ml_key(&v, ML_KEY_LEFT, 5, 0), 0);            /* to its heading */
  CHECK_INT(ml_key(&v, ML_KEY_LEFT, 5, 0), 0);            /* the heading closed */
  CHECK(!(v.row[0].flags & ML_F_EXPANDED));
  CHECK_INT(ml_key(&v, ML_KEY_RIGHT, 5, 0), 0);
  CHECK(v.row[0].flags & ML_F_EXPANDED);
  ml_select(&v, 3, ML_SEL_ONLY);
  CHECK_INT(ml_key(&v, ML_KEY_DOWN, 5, 1), 4);            /* Shift: the range grows */
  CHECK_INT(ml_selected(&v, NULL, 0), 2);
  /* filters and the search box's predicate */
  v.filter = ML_FILT_UNREAD;
  ml_build(&v);
  for (i = 0; i < v.nitem; i++) if (v.item[i]->flags & MF_READ) break;
  CHECK_INT(i, v.nitem);
  CHECK_INT(v.nitem, (n + 2) / 3);
  v.filter = ML_FILT_ATTACH; ml_build(&v); CHECK_INT(v.nitem, (n + 6) / 7);
  v.filter = ML_FILT_FLAGGED; ml_build(&v); CHECK_INT(v.nitem, (n + 10) / 11);
  v.filter = ML_FILT_TOME; v.me = "other@example.net, me@example.com"; ml_build(&v); CHECK_INT(v.nitem, n);
  v.me = "other@example.net"; ml_build(&v); CHECK_INT(v.nitem, 0);
  v.filter = ML_FILT_ALL; v.keep = keep_budget; ml_build(&v); CHECK_INT(v.nitem, n - n / 5);
  v.keep = NULL;
  /* snoozed messages hide until their time */
  m[0].snooze = now + 3600; ml_build(&v); CHECK_INT(v.nitem, n - 1);
  m[0].snooze = now - 1; ml_build(&v); CHECK_INT(v.nitem, n);
  m[0].snooze = 0;
  /* conversations: one row each; opening one shows its other messages under it */
  v.convs = 1; v.grouped = 0;
  CHECK_INT(ml_build(&v), DN_OK);
  CHECK(v.ncv < n);
  for (r = 0; r < v.nrow; r++) if (v.row[r].flags & ML_F_CONV) break;
  CHECK(r < v.nrow);
  if (r < v.nrow) {
    int c = v.conv[v.row[r].ref], before = v.nrow;
    CHECK(v.cn[c] == 3);
    CHECK(ml_toggle(&v, r));
    CHECK_INT(v.nrow, before + v.cn[c] - 1);
    CHECK(v.row[r + 1].kind == ML_CHILD && (v.row[r + 2].flags & ML_F_LASTCHILD));
    CHECK(ml_is_open_conv(&v, c));
    /* the head is the newest: a child is older */
    CHECK(ml_row_msg(&v, r + 1)->received < ml_row_msg(&v, r)->received);
    ml_build(&v);
    CHECK_INT(v.nrow, before + v.cn[c] - 1);              /* still open */
  }
  ml_free(&v);
  free(m); free(strs);

  /* 20,000 messages: building and scrolling stay quick (on the host; the 68040 is some 100 times slower) */
  {
    clock_t t0 = clock();
    double secs;
    int a, b, k;
    n = 20000;
    m = fake_msgs(n, now, &strs);
    ml_init(&v);
    v.now = now; v.week_start = 1; v.convs = 1;
    ml_add_source(&v, m, n, 1);
    CHECK_INT(ml_build(&v), DN_OK);
    for (k = 0; k < 2000; k++) { ml_visible(&v, (long)k * 300, 400, &a, &b); if (b < a) break; }
    secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("  20,000 messages listed with conversations and groups in %.3f s\n", secs);
    CHECK(secs < 2.0);
    ml_select_all(&v);
    t0 = clock();
    ml_build(&v);
    CHECK_INT(ml_selected(&v, NULL, 0), n);
    CHECK((double)(clock() - t0) / CLOCKS_PER_SEC < 2.0);
    ml_free(&v);
    free(m); free(strs);
  }
}

static long colw(void *ctx, const char *s) { return (long)strlen(s) * 6; }
static void columns_dates(void)
{
  MlCols c;
  char buf[40];
  DnTime now = dn_time_make(2026, 11, 18, 15, 0, 0, 0);
  int i, x = 0;
  ml_columns(600, colw, NULL, &c);
  for (i = 0; i < MLC_N; i++) { CHECK(c.w[i] >= 0); if (c.w[i]) { CHECK(c.x[i] >= x); x = c.x[i] + c.w[i]; } }
  CHECK(x <= 600);
  CHECK(c.w[MLC_SIZE] > 0 && c.w[MLC_CATS] > 0);
  ml_columns(300, colw, NULL, &c);
  CHECK(c.w[MLC_CATS] == 0);
  CHECK(c.w[MLC_FROM] >= 40 && c.w[MLC_SUBJECT] > c.w[MLC_FROM]);
  CHECK_INT(ml_column_sort(MLC_FROM), DN_SORT_FROM);
  lang_set(LANG_EN);
  ml_format_date(dn_time_make(2026, 11, 18, 9, 5, 0, 0), now, 0, 1, buf); CHECK_STR(buf, "09:05");
  ml_format_date(dn_time_make(2026, 11, 16, 9, 5, 0, 0), now, 0, 1, buf); CHECK_STR(buf, "Mon 09:05");
  ml_format_date(dn_time_make(2026, 11, 15, 9, 5, 0, 0), now, 0, 1, buf); CHECK_STR(buf, "15/11/2026");
  ml_format_date(dn_time_make(2026, 11, 15, 9, 5, 0, 0), now, 0, 0, buf); CHECK_STR(buf, "Sun 09:05");   /* weeks from Sunday */
  ml_format_date(dn_time_make(2026, 11, 18, 23, 30, 0, 0), now, 60, 1, buf); CHECK_STR(buf, "19/11/2026"); /* tomorrow there */
  lang_set(LANG_DE);
  ml_format_date(dn_time_make(2026, 11, 16, 9, 5, 0, 0), now, 0, 1, buf); CHECK_STR(buf, "Mo 09:05");
  ml_format_date(dn_time_make(2026, 1, 2, 9, 5, 0, 0), now, 0, 1, buf); CHECK_STR(buf, "02.01.2026");
  ml_format_full_date(dn_time_make(2026, 11, 18, 10, 42, 0, 0), 0, buf); CHECK_STR(buf, "Mi 18.11.2026 10:42");
  lang_set(LANG_EN);
  ml_format_size(980, buf); CHECK_STR(buf, "980 B");
  ml_format_size(12 * 1024 + 100, buf); CHECK_STR(buf, "12 KB");
  ml_format_size(1258291, buf); CHECK_STR(buf, "1.2 MB");
  ml_format_date(0, now, 0, 1, buf); CHECK_STR(buf, "");
}

/* ---------------------------------------------------------------- the folder pane */
static void folder_pane(void)
{
  DnStore *s = NULL;
  FpView v;
  DnFolder *inbox, *proj, *y26, *arch;
  DnAccount *a, *b;
  char buf[200];
  int r, i;
  CHECK_INT(dn_store_open(fresh_dir("ui_fpane"), &s), DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "On This Computer", "");
  b = dn_account_add(s, DN_ACC_IMAP, "Work", "me@example.com");
  CHECK(a && b);
  inbox = dn_folder_of_kind(s, b->id, FK_INBOX);
  proj = dn_folder_add(s, b->id, inbox->id, "Projects", FK_CUSTOM);
  y26 = dn_folder_add(s, b->id, proj->id, "2026", FK_CUSTOM);
  dn_folder_add(s, b->id, 0, "Aardvarks", FK_CUSTOM);
  arch = dn_folder_of_kind(s, b->id, FK_ARCHIVE);
  CHECK(proj && y26 && arch);
  fp_init(&v);
  CHECK_INT(fp_build(&v, s), DN_OK);
  /* no favourites yet: the accounts, standard folders in Outlook's order, then the others */
  CHECK(v.row[0].kind == FP_ACCOUNT && v.row[0].id == a->id);
  CHECK(v.row[1].kind == FP_FOLDER && dn_folder_get(s, v.row[1].id)->kind == FK_INBOX);
  CHECK(dn_folder_get(s, v.row[2].id)->kind == FK_DRAFTS);
  CHECK(dn_folder_get(s, v.row[3].id)->kind == FK_SENT);
  CHECK(dn_folder_get(s, v.row[4].id)->kind == FK_DELETED);
  CHECK(dn_folder_get(s, v.row[5].id)->kind == FK_ARCHIVE);
  r = fp_row_of_folder(&v, inbox->id);
  CHECK(r > 0 && v.row[r].kids && !v.row[r].open);
  CHECK(fp_row_of_folder(&v, proj->id) < 0);                  /* inside a closed Inbox */
  CHECK(fp_toggle(&v, s, r));
  CHECK(v.row[r + 1].id == proj->id && v.row[r + 1].depth == 2 && v.row[r + 1].kids);
  CHECK(fp_toggle(&v, s, r + 1));
  CHECK(v.row[r + 2].id == y26->id && v.row[r + 2].depth == 3);
  /* the last custom folder comes after the standard ones */
  for (i = 0; i < v.nrow; i++) if (v.row[i].kind == FP_FOLDER && !strcmp(dn_folder_get(s, v.row[i].id)->name, "Aardvarks")) break;
  CHECK(i < v.nrow && dn_folder_get(s, v.row[i - 1].id)->kind != FK_CUSTOM);
  /* favourites at the top */
  y26->fflags |= DN_FF_FAVORITE; inbox->fflags |= DN_FF_FAVORITE;
  fp_build(&v, s);
  CHECK(v.row[0].kind == FP_FAVHEAD && v.row[1].kind == FP_FAV && v.row[1].id == inbox->id && v.row[2].id == y26->id);
  CHECK(fp_row_of_folder(&v, y26->id) > 3);                    /* the tree's row before the favourite's */
  CHECK(fp_toggle(&v, s, 0));
  CHECK(v.row[1].kind == FP_ACCOUNT);
  /* closing an account */
  r = 1;
  CHECK(fp_toggle(&v, s, r));
  CHECK(v.row[r + 1].kind == FP_ACCOUNT);
  v.rowh = 18;
  CHECK_INT(fp_row_at(&v, 37), 2);
  CHECK_INT(fp_row_at(&v, 18 * v.nrow), -1);
  /* names */
  lang_set(LANG_DE);
  CHECK_STR(fp_folder_title(inbox, buf, sizeof buf), "Posteingang");
  CHECK_STR(fp_folder_path(s, y26, buf, sizeof buf), "Posteingang > Projects > 2026");
  dn_folder_rename(s, inbox, "Eingang");
  CHECK_STR(fp_folder_title(inbox, buf, sizeof buf), "Eingang");           /* named by the user: kept */
  lang_set(LANG_EN);
  inbox->unread = 3; inbox->total = 9;
  CHECK_INT(fp_count(inbox), 3);
  CHECK_INT(fp_count(dn_folder_of_kind(s, b->id, FK_DRAFTS)), dn_folder_of_kind(s, b->id, FK_DRAFTS)->total);
  {
    u32 all[64];
    CHECK_INT(fp_all_folders(s, all, 64), s->nfold);
  }
  fp_free(&v);
  dn_store_close(s);
}

/* ---------------------------------------------------------------- the reading pane */
static int test_imgsize(void *ctx, int image, int *w, int *h) { *w = 160; *h = 120; return 1; }
static void reading_layout(void)
{
  DnDoc *d = NULL;
  RlLayout l;
  RlMetrics m;
  const char *text = "Hello Ada,\n\nthe budget is at https://example.org/budget for you to see.\n\n> On Monday you wrote:\n> > Can we meet?\n> Yes.\n";
  int k, quoted = 0, link = -1, deep = 0;
  char *t;
  m.textw = textwn; m.fonth = fonth; m.imgsize = NULL; m.ctx = NULL;
  CHECK_INT(dn_text_doc(text, strlen(text), &d), DN_OK);
  rl_init(&l);
  CHECK_INT(rl_layout(&l, d, 200, &m), DN_OK);
  CHECK(l.nline >= 5);
  for (k = 0; k < l.nline; k++) {
    int j;
    if (l.line[k].quote) quoted++;
    if (l.line[k].quote == 2) deep++;
    for (j = 0; j < l.line[k].nseg; j++) {
      const RlSeg *sg = &l.seg[l.line[k].seg + j];
      CHECK(sg->x + sg->w <= 200 - RL_MARGIN + 6);                    /* (a trailing space may hang over) */
      if (sg->link >= 0 && link < 0) { link = sg->link; CHECK(rl_link_at(&l, sg->x + 1, l.line[k].y + 1) == link); }
    }
    if (k) CHECK(l.line[k].y >= l.line[k - 1].y + l.line[k - 1].h);
  }
  CHECK(quoted >= 3);
  CHECK(deep == 1);
  CHECK(link >= 0 && !strcmp(d->links[link], "https://example.org/budget"));
  CHECK_INT(rl_link_at(&l, 2, 1), -1);
  CHECK(rl_line_at(&l, l.line[1].y) == 1);
  t = rl_text(&l, 0, l.nline - 1);
  CHECK(t && strstr(t, "Hello Ada,") && strstr(t, "> > Can we meet?"));
  dn_free(t);
  /* narrower: more lines; a word wider than the line is cut, never past the edge */
  {
    int before = l.nline;
    rl_layout(&l, d, 90, &m);
    CHECK(l.nline > before);
    for (k = 0; k < l.nseg; k++) CHECK(l.seg[k].x + l.seg[k].w <= 90);
  }
  dn_doc_free(d);
  /* HTML: a heading, a list, a rule, a picture (a box with its alt), centred text, UTF-8 in Latin-1 */
  {
    const char *h = "<h1>Weekly news</h1><ul><li>One</li><li>Two</li></ul><ol><li>First</li></ol><hr>"
                    "<img src=\"https://example.com/p.png\" alt=\"A chart\" width=\"300\" height=\"200\"><p align=center>caf\xc3\xa9 \xe2\x80\x9cquoted\xe2\x80\x9d</p>";
    int heads = 0, items = 0, rules = 0, images = 0, centred = 0;
    d = NULL;
    CHECK_INT(dn_html_parse(h, strlen(h), &d), DN_OK);
    CHECK_INT(rl_layout(&l, d, 300, &m), DN_OK);
    for (k = 0; k < l.nline; k++) {
      if (l.line[k].heading == 1) { heads++; CHECK(l.line[k].h == 15); CHECK(l.line[k].nseg && (l.seg[l.line[k].seg].style & DN_ST_BOLD)); }
      if (l.line[k].mark[0]) items++;
      if (l.line[k].kind == RL_RULE) rules++;
      if (l.line[k].kind == RL_IMAGE) images++;
      if (l.line[k].nseg && !memcmp(l.text + l.seg[l.line[k].seg].off, "caf\351", 4)) { centred++; CHECK(l.seg[l.line[k].seg].x > 60); }
    }
    CHECK_INT(heads, 1); CHECK_INT(items, 3); CHECK_INT(rules, 1); CHECK_INT(images, 1); CHECK_INT(centred, 1);
    CHECK(strstr(l.text, "\"quoted\"") != NULL);
    for (k = 0; k < l.nline; k++) if (l.line[k].mark[0] && l.line[k].mark[0] == '1') break;
    CHECK(k < l.nline && !strcmp(l.line[k].mark, "1."));
    /* (round 4) a picture that is drawn is as tall as it is */
    m.imgsize = test_imgsize;
    rl_layout(&l, d, 300, &m);
    for (k = 0; k < l.nline; k++) if (l.line[k].kind == RL_IMAGE) CHECK_INT(l.line[k].h, 124);
    m.imgsize = NULL;
    dn_doc_free(d);
  }
  /* an empty document, and a long one */
  CHECK_INT(rl_layout(&l, NULL, 300, &m), DN_OK);
  CHECK_INT(l.nline, 0);
  {
    char *big = (char *)malloc(400000);
    int i;
    for (i = 0; i < 399990; i++) big[i] = (i % 61 == 60) ? '\n' : (i % 7 == 6) ? ' ' : 'a' + i % 26;
    big[i] = 0;
    d = NULL;
    CHECK_INT(dn_text_doc(big, strlen(big), &d), DN_OK);
    CHECK_INT(rl_layout(&l, d, 250, &m), DN_OK);
    CHECK(l.nline > 6000);
    dn_doc_free(d);
    free(big);
  }
  rl_free(&l);
}

/* ---------------------------------------------------------------- Undo and Redo */
static const char msg1[] = "From: Ada <ada@example.org>\r\nTo: me@example.com\r\nSubject: Budget\r\nMessage-ID: <a1@example.org>\r\nDate: Tue, 17 Nov 2026 10:00:00 +0000\r\n\r\nHello.\r\n";
static void undo_redo(void)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnFolder *in, *del;
  UnStack u;
  u32 id = 0, nid = 0;
  DnMsg *m;
  CHECK_INT(dn_store_open(fresh_dir("ui_undo"), &s), DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "On This Computer", "");
  in = dn_folder_of_kind(s, a->id, FK_INBOX); del = dn_folder_of_kind(s, a->id, FK_DELETED);
  CHECK_INT(dn_msg_add(s, in, msg1, sizeof msg1 - 1, 0, 0, &id), DN_OK);
  un_init(&u);
  CHECK(!un_can_undo(&u));
  un_begin(&u, "Mark as Read");
  CHECK_INT(un_set_flags(&u, s, in, id, MF_READ | MF_FLAGGED, 0), DN_OK);
  un_end(&u);
  CHECK(un_can_undo(&u) && !un_can_redo(&u));
  CHECK_STR(un_undo_what(&u), "Mark as Read");
  CHECK((dn_msg_get(in, id)->flags & (MF_READ | MF_FLAGGED)) == (MF_READ | MF_FLAGGED));
  CHECK_INT(un_undo(&u, s), DN_OK);
  CHECK(!(dn_msg_get(in, id)->flags & (MF_READ | MF_FLAGGED)));
  CHECK(un_can_redo(&u));
  CHECK_INT(un_redo(&u, s), DN_OK);
  CHECK(dn_msg_get(in, id)->flags & MF_READ);
  /* an empty step is no step */
  un_begin(&u, "Nothing"); un_end(&u);
  CHECK_STR(un_undo_what(&u), "Mark as Read");
  /* categories and a move: undone, the message is back in the Inbox; redone, in Deleted Items again */
  un_begin(&u, "Categorize"); un_set_cats(&u, s, in, id, 5); un_end(&u);
  CHECK_INT(dn_msg_get(in, id)->cats, 5);
  un_undo(&u, s);
  CHECK_INT(dn_msg_get(in, id)->cats, 0);
  un_redo(&u, s);
  un_begin(&u, "Delete");
  CHECK_INT(un_move(&u, s, in, id, del, &nid), DN_OK);
  un_end(&u);
  CHECK(dn_msg_get(del, nid) != NULL);
  CHECK(!dn_msg_get(in, id) || (dn_msg_get(in, id)->flags & MF_GONE));
  CHECK_INT(un_undo(&u, s), DN_OK);
  {
    int i, live = 0;
    for (i = 0; i < in->nmsg; i++) if (!(in->msg[i].flags & MF_GONE)) { live++; m = &in->msg[i]; CHECK_INT(m->cats, 5); }
    CHECK_INT(live, 1);
  }
  CHECK_INT(un_redo(&u, s), DN_OK);
  {
    int i, live = 0;
    for (i = 0; i < del->nmsg; i++) if (!(del->msg[i].flags & MF_GONE)) live++;
    CHECK_INT(live, 1);
  }
  /* undoing, then doing something new, drops what could have been redone */
  un_undo(&u, s);
  un_begin(&u, "Pin");
  {
    int i;
    for (i = 0; i < in->nmsg; i++) if (!(in->msg[i].flags & MF_GONE)) un_set_flags(&u, s, in, in->msg[i].id, MF_PINNED, 0);
  }
  un_end(&u);
  CHECK(!un_can_redo(&u));
  un_forget_folder(&u, in->id);
  CHECK(!un_can_undo(&u));
  un_free(&u);
  dn_store_close(s);
}

/* ---------------------------------------------------------------- completion, the editor */
static const char msg2[] = "From: Grace Hopper <grace@example.net>\r\nTo: me@example.com\r\nSubject: Hi\r\nDate: Tue, 17 Nov 2026 10:00:00 +0000\r\n\r\nHi.\r\n";
static void completion(void)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnFolder *in, *sent;
  char out[8][128];
  u32 id;
  int n;
  CHECK_INT(dn_store_open(fresh_dir("ui_complete"), &s), DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "On This Computer", "");
  in = dn_folder_of_kind(s, a->id, FK_INBOX); sent = dn_folder_of_kind(s, a->id, FK_SENT);
  dn_msg_add(s, in, msg1, sizeof msg1 - 1, 0, 0, &id);
  dn_msg_add(s, in, msg2, sizeof msg2 - 1, 0, 0, &id);
  dn_msg_add(s, in, msg2, sizeof msg2 - 1, 0, 0, &id);
  pim_learn_folder(s, in);
  pim_learn_folder(s, sent);
  n = pim_complete(s, "gr", out, 8);
  CHECK_INT(n, 1);
  CHECK_STR(out[0], "Grace Hopper <grace@example.net>");
  n = pim_complete(s, "hop", out, 8);                       /* the start of any word of the name */
  CHECK_INT(n, 1);
  n = pim_complete(s, "ada@", out, 8);
  CHECK_INT(n, 1);
  CHECK_INT(pim_complete(s, "zz", out, 8), 0);
  CHECK_INT(pim_complete(s, "", out, 8), 0);
  {
    PimEvent e;
    memset(&e, 0, sizeof e);
    CHECK_INT(pim_events(s, 0, 0xFFFFFFFFu, &e, 1), 0);
    CHECK_INT(pim_event_add(s, &e, &id), DN_ENOTFOUND);
  }
  dn_store_close(s);
}
static void editor(void)
{
  EText t;
  char *s;
  long n;
  CHECK(text_init(&t));
  CHECK(text_insert(&t, "Dear Ada,\nthe budget.", 21));
  s = text_get(&t, &n);
  CHECK(s && n == 21 && !strcmp(s, "Dear Ada,\nthe budget."));
  free(s);
  CHECK_INT(t.nlines, 2);
  CHECK(text_undo(&t));
  s = text_get(&t, &n);
  CHECK(s && n == 0);
  free(s);
  text_free(&t);
}

#include "test_rich.c"

int main(void)
{
  const char *e = getenv("TMP");
  char cmd[700];
  snprintf(tmpdir, sizeof tmpdir, "%s/dispatch_ui_files", e && *e ? e : "/tmp");
  snprintf(cmd, sizeof cmd, "mkdir -p '%s'", tmpdir);
  if (system(cmd) != 0) printf("could not make %s\n", tmpdir);
  font_ok = load_font("tests/fonts/QuillSans-11", fw);
  lang_init();
  dc_init();
  RUN(commands);
  RUN(ribbon_fit);
  RUN(langfit);
  RUN(message_list);
  RUN(columns_dates);
  RUN(folder_pane);
  RUN(reading_layout);
  RUN(undo_redo);
  RUN(completion);
  RUN(editor);
  RUN(rich_text);
  printf("%d tests, %d failed\n", t_run, t_fail);
  return t_fail ? 1 : 0;
}
