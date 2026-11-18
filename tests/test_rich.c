/* test_rich.c - round 3: the composer's rich text (amiga/etext.c's attributes and list paragraphs,
 * amiga/rich.c's HTML, plain alternative and reading back). Included by tests/uitest.c. */
#include "../amiga/rich.h"

static void sel(EText *t, long l0, long c0, long l1, long c1) { TPos a, b; a.line = l0; a.col = c0; b.line = l1; b.col = c1; text_set_caret(t, a, 0); text_set_caret(t, b, 1); }

static void rich_text(void)
{
  EText t;
  char *h, *p;
  unsigned int mixed;
  RichPic pics[1];
  DnDoc *d = NULL;
  CHECK(text_init(&t));
  CHECK(text_insert(&t, "Hello world", 11));
  CHECK(!rich_has_format(&t));
  /* bold on "world"; undo and redo it */
  sel(&t, 0, 6, 0, 11);
  CHECK(text_apply_style(&t, TA_BOLD, TA_BOLD));
  CHECK(t.lines[0].at[6] == TA_BOLD && t.lines[0].at[5] == 0);
  CHECK(text_sel_style(&t, &mixed) == TA_BOLD && mixed == 0);
  sel(&t, 0, 4, 0, 8);
  text_sel_style(&t, &mixed);
  CHECK(mixed & TA_BOLD);
  CHECK(text_undo(&t));
  CHECK(t.lines[0].at[6] == 0);
  CHECK(text_redo(&t));
  CHECK(t.lines[0].at[6] == TA_BOLD);
  /* typing after a bold letter is bold; a style chosen with no selection is what comes next */
  sel(&t, 0, 11, 0, 11);
  CHECK(text_insert(&t, "!", 1));
  CHECK(t.lines[0].at[11] == TA_BOLD);
  CHECK(text_apply_style(&t, TA_BOLD | TA_M_COLOR, TA_MK_COLOR(2)));
  CHECK(text_insert(&t, " ok", 3));
  CHECK(t.lines[0].at[13] == TA_MK_COLOR(2) && t.lines[0].at[12] == TA_MK_COLOR(2));
  /* a deletion undone brings the attributes back */
  sel(&t, 0, 5, 0, 12);
  CHECK(text_delete_sel(&t));
  CHECK(t.lines[0].len == 8);
  CHECK(text_undo(&t));
  CHECK(t.lines[0].len == 15 && t.lines[0].at[6] == TA_BOLD && t.lines[0].at[13] == TA_MK_COLOR(2));
  /* a list: Enter keeps it; lines made bullets in one step */
  sel(&t, 0, 15, 0, 15);
  CHECK(text_insert(&t, "\nfirst\nsecond", 13));
  sel(&t, 1, 0, 2, 3);
  CHECK(text_set_para(&t, TP_BULLET));
  CHECK(t.lines[0].para == TP_NONE && t.lines[1].para == TP_BULLET && t.lines[2].para == TP_BULLET);
  sel(&t, 2, 6, 2, 6);
  CHECK(text_insert(&t, "\nthird", 6));
  CHECK(t.lines[3].para == TP_BULLET);
  CHECK(text_undo(&t)); CHECK(text_undo(&t));
  CHECK(t.lines[1].para == TP_NONE);
  CHECK(text_redo(&t));
  CHECK(t.lines[1].para == TP_BULLET);
  CHECK(text_redo(&t));
  CHECK(rich_has_format(&t));
  /* a picture, a link, a size and a face */
  sel(&t, 3, 5, 3, 5);
  text_append_attr(&t, "\n", 1, 0);
  t.lines[4].para = TP_NONE;
  text_append_attr(&t, "See https://example.org/a. ", 27, TA_MK_SIZE(5) | TA_MK_FACE(2));
  text_append_attr(&t, "\032", 1, TA_MK_PIC(0));
  text_append_attr(&t, " <&> caf\351", 10, TA_UNDER | TA_MK_HILITE(1));
  memset(pics, 0, sizeof pics);
  pics[0].name = "photo.png"; pics[0].cid = "p1@dispatch";
  h = rich_html(&t, pics, 1);
  CHECK(h != NULL);
  if (h) {
    CHECK(strstr(h, "<div>Hello <b>world!</b><span style=\"color:#FF0000\"> ok</span></div>") != NULL);
    CHECK(strstr(h, "<ul>\r\n<li><span style=\"color:#FF0000\">first</span></li>\r\n<li><span style=\"color:#FF0000\">second</span></li>\r\n<li><span style=\"color:#FF0000\">third</span></li>\r\n</ul>") != NULL);
    CHECK(strstr(h, "<span style=\"font-family:'Times New Roman',Times,serif;font-size:12pt\">See <a href=\"https://example.org/a\">https://example.org/a</a>. </span>") != NULL);
    CHECK(strstr(h, "<img src=\"cid:p1@dispatch\" alt=\"photo.png\">") != NULL);
    CHECK(strstr(h, "<span style=\"background-color:#FFFF00\"><u> &lt;&amp;&gt; caf\303\251</u></span>") != NULL);
    CHECK(!strstr(h, "class=") && !strstr(h, "<style"));
    /* read back: the same marks */
    CHECK(dn_html_parse(h, strlen(h), &d) == DN_OK);
    if (d) {
      EText u;
      text_init(&u);
      CHECK(rich_from_doc(&u, d));
      CHECK(u.nlines >= 5);
      if (u.nlines >= 5) {
        CHECK(!strncmp(u.lines[0].s, "Hello world! ok", 15));
        CHECK(u.lines[0].at[6] & TA_BOLD);
        CHECK(TA_COLOR(u.lines[0].at[13]) == 2);
        CHECK(u.lines[1].para == TP_BULLET && u.lines[3].para == TP_BULLET && u.lines[4].para == TP_NONE);
        /* (round 4) the face and size come back too (a draft opened again), the body's Arial 11 as no attribute */
        CHECK(TA_FACE(u.lines[4].at[0]) == 2 && TA_SIZE(u.lines[4].at[0]) == 5);
        CHECK(TA_FACE(u.lines[0].at[0]) == 0 && TA_SIZE(u.lines[0].at[0]) == 0);
      }
      text_free(&u);
      dn_doc_free(d);
    }
    dn_free(h);
  }
  p = rich_plain(&t, pics, 1);
  CHECK(p && strstr(p, "Hello world! ok\n* first\n* second\n* third\nSee https://example.org/a. [photo.png] <&> caf\303\251"));
  dn_free(p);
  /* numbering counts from 1 in each list */
  sel(&t, 1, 0, 3, 2);
  text_set_para(&t, TP_NUMBER);
  p = rich_plain(&t, pics, 1);
  CHECK(p && strstr(p, "\n1. first\n2. second\n3. third\n"));
  dn_free(p);
  h = rich_html(&t, pics, 1);
  CHECK(h && strstr(h, "<ol>\r\n<li><span"));
  dn_free(h);
  /* Clear All Formatting */
  text_select_all(&t);
  CHECK(text_apply_style(&t, TA_STYLES, 0));
  text_set_para(&t, TP_NONE);
  CHECK(t.lines[0].at[6] == 0);
  CHECK(TA_PIC(t.lines[4].at[t.lines[4].len - 11]) == 0 && (t.lines[4].at[t.lines[4].len - 11] & TA_PICTURE));   /* the picture stays */
  /* fonts and sizes the view opens */
  {
    char f[40];
    rich_font_name(TA_BOLD | TA_ITALIC | TA_MK_FACE(2), 0, f, sizeof f); CHECK_STR(f, "QuillSerifBI.font");
    rich_font_name(0, 1, f, sizeof f); CHECK_STR(f, "QuillMono.font");
    CHECK_INT(rich_pixels(TA_MK_SIZE(12), 11), 36);
    CHECK_INT(rich_pixels(0, 14), 14);
    CHECK_INT(rich_nearest(rich_colors, RICH_NCOLORS, 0xFE0101), 2);
  }
  text_free(&t);
  /* (round 4) an HTML reply: what was written, Outlook's header, the original's own HTML */
  {
    EText r;
    char *x;
    text_init(&r);
    text_insert(&r, "Thanks!\n\n________________________________\nFrom: Bob <bob@example.org>\nSubject: Caf\351\n\nHello there", 96);
    x = rich_html_reply(&r, NULL, 0, 2, "<p style=\"color:red\">Hello <b>there</b></p>");
    CHECK(x && strstr(x, "<div>Thanks!</div>"));
    CHECK(x && strstr(x, "<b>From:</b> Bob &lt;bob@example.org&gt;<br>") && strstr(x, "<b>Subject:</b> Caf\303\251<br>"));
    CHECK(x && strstr(x, "<div><p style=\"color:red\">Hello <b>there</b></p></div>\r\n</body></html>"));
    CHECK(x && !strstr(x, "<div>Hello there</div>"));      /* the text of the quote isn't written twice */
    dn_free(x);
    text_free(&r);
  }
  {
    /* Insert > Business Card and Calendar */
    DnBuf b;
    DnTime mon = dn_time_make(2026, 11, 23, 0, 0, 0, 0), busy[6];
    dn_buf_init(&b);
    CHECK(rich_card("Ada Lovelace", "ada@example.com", "+44 20 7946 0000", "Analytical", &b) == DN_OK);
    CHECK(strstr(dn_buf_str(&b), "BEGIN:VCARD") && strstr(dn_buf_str(&b), "FN:Ada Lovelace") && strstr(dn_buf_str(&b), "ada@example.com")
          && strstr(dn_buf_str(&b), "ORG:Analytical"));
    dn_buf_clear(&b);
    busy[0] = mon + 10 * 3600; busy[1] = mon + 11 * 3600 + 1800;          /* Monday 10:00 - 11:30 */
    busy[2] = mon + 16 * 3600 + 45 * 60; busy[3] = mon + 17 * 3600;       /* 16:45 - 17:00 */
    busy[4] = mon + 86400; busy[5] = mon + 2 * 86400;                     /* Tuesday all day */
    lang_set(LANG_EN);
    CHECK(rich_free_text(busy, 3, mon, 7, 0, 9 * 60, 17 * 60, &b) == 5);  /* Saturday and Sunday left out */
    CHECK(strstr(dn_buf_str(&b), "Monday 23 November: 09:00 - 10:00, 11:30 - 16:45\nTuesday 24 November: busy\nWednesday 25 November: 09:00 - 17:00\n") != NULL);
    CHECK(!strstr(dn_buf_str(&b), "Saturday"));
    dn_buf_free(&b);
  }
}
