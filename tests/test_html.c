/* test_html.c - core/html.c: HTML mail into blocks and runs, safely; plain text documents */

static DnDoc *hp(const char *h)
{
  DnDoc *d = NULL;
  CHECK(dn_html_parse(h, strlen(h), &d) == DN_OK);
  return d;
}
static char *htext(const char *h)
{
  char *t = dn_html_to_text(h, strlen(h));
  return t ? t : dn_strdup("(null)");
}
#define HT(html, want) do { char *t_ = htext(html); CHECK_STR(t_, want); dn_free(t_); } while (0)

TEST(html_entities_colors)
{
  u32 cp;
  CHECK(dn_html_entity("&amp;", 5, &cp) == 5 && cp == '&');
  CHECK(dn_html_entity("&eacute;x", 9, &cp) == 8 && cp == 0xE9);
  CHECK(dn_html_entity("&eacute", 7, &cp) == 7 && cp == 0xE9);
  CHECK(dn_html_entity("&#233;", 6, &cp) == 6 && cp == 0xE9);
  CHECK(dn_html_entity("&#x20AC;", 8, &cp) == 8 && cp == 0x20AC);
  CHECK(dn_html_entity("&#150;", 6, &cp) == 6 && cp == 0x2013);    /* Windows-1252 */
  CHECK(dn_html_entity("&#0;", 4, &cp) == 4 && cp == 0xFFFD);
  CHECK(dn_html_entity("&#99999999999;", 14, &cp) == 14 && cp == 0xFFFD);
  CHECK(dn_html_entity("&ampx", 5, &cp) == 4 && cp == '&');
  CHECK(dn_html_entity("&nosuch;", 8, &cp) == 0);
  CHECK(dn_html_entity("& x", 3, &cp) == 0);
  CHECK(dn_html_color("#fff", 4) == (0xFFFFFF | DN_COLOR_SET));
  CHECK(dn_html_color(" #1A2b3C ", 9) == (0x1A2B3C | DN_COLOR_SET));
  CHECK(dn_html_color("rgb(255, 0, 10)", 15) == (0xFF000A | DN_COLOR_SET));
  CHECK(dn_html_color("Navy", 4) == (0x000080 | DN_COLOR_SET));
  CHECK(dn_html_color("#ff0000 !important", 18) == (0xFF0000 | DN_COLOR_SET));
  CHECK(dn_html_color("transparent", 11) == 0);
  CHECK(dn_html_color("#12345", 6) == 0);
}

TEST(html_structure)
{
  DnDoc *d = hp("<html><head><title>Hi &amp; bye</title><style>p{color:red}</style></head>"
                "<body bgcolor=\"#eeeeee\"><h1>Title</h1><p>One <b>bold</b> and <i>it</i>.</p>"
                "<ul><li>first<li>second<ol start=3><li>three</li><li>four</li></ol></ul>"
                "<blockquote>quoted<br>line two</blockquote><hr><pre>  keep   spaces\n  here</pre></body></html>");
  size_t len;
  const char *t;
  if (!d) return;
  CHECK_STR(d->title, "Hi & bye");
  CHECK(d->bgcolor == (0xEEEEEE | DN_COLOR_SET));
  CHECK_INT(d->nblocks, 9);
  if (d->nblocks == 9) {
    CHECK(d->blocks[0].kind == DN_BK_HEADING && d->blocks[0].level == 1);
    t = dn_block_text(d, &d->blocks[0], &len); CHECK(len == 5 && !memcmp(t, "Title", 5));
    CHECK(d->blocks[1].kind == DN_BK_PARA && d->blocks[1].nrun == 5);
    CHECK(d->runs[d->blocks[1].run + 1].style == DN_ST_BOLD);
    CHECK(d->blocks[2].kind == DN_BK_ITEM && d->blocks[2].number == 0 && d->blocks[2].level == 1);
    CHECK(d->blocks[4].kind == DN_BK_ITEM && d->blocks[4].number == 3 && d->blocks[4].level == 2);
    CHECK(d->blocks[5].number == 4);
    CHECK(d->blocks[6].quote == 1);
    t = dn_block_text(d, &d->blocks[6], &len); CHECK(len == 15 && !memcmp(t, "quoted\nline two", 15));
    CHECK(d->blocks[7].kind == DN_BK_RULE);
    CHECK(d->blocks[8].kind == DN_BK_PRE);
    t = dn_block_text(d, &d->blocks[8], &len); CHECK(len == 22 && !memcmp(t, "  keep   spaces\n  here", 22));
  }
  dn_doc_free(d);
  HT("<p>One <b>bold</b> and <i>it</i>.</p><ul><li>first<li>second<ol start=3><li>three</ol></ul><blockquote>q<br>r</blockquote><hr>",
     "One bold and it.\n\n- first\n- second\n\n  3. three\n>\n> q\n> r\n\n----------------------------------------\n");
}

TEST(html_safety)
{
  DnDoc *d = hp("<script>alert('x')</script><p onclick=\"evil()\">Click <a href=\"javascript:evil()\">here</a> "
                "or <a href=\"https://example.com/a?b=1&amp;c=2\">there</a></p>"
                "<iframe src=\"https://example.com\">frame text</iframe><object>obj</object><form><input value=x>"
                "<select><option>opt</select></form><img src=\"https://tracker.example.com/p.gif\" width=1 height=1>"
                "<img src=\"http://example.com/logo.png\" alt=\"Logo\"><img src=\"cid:pic@x\" alt=\"Pic\">"
                "<img src=\"data:image/png;base64,iVBOR\"><img src=\"file:///etc/passwd\"><svg><text>svg</text></svg>"
                "<style>body{}</style><!-- <p>comment</p> --><template>tmpl</template>");
  if (!d) return;
  CHECK_INT(d->nlinks, 1);
  if (d->nlinks == 1) CHECK_STR(d->links[0], "https://example.com/a?b=1&c=2");
  CHECK_INT(d->remote, 2);
  CHECK_INT(d->nimages, 3);
  if (d->nimages == 3) {
    CHECK(d->images[0].kind == DN_IMG_REMOTE && !strcmp(d->images[0].alt, "Logo"));
    CHECK(d->images[1].kind == DN_IMG_CID && !strcmp(d->images[1].src, "cid:pic@x"));
    CHECK(d->images[2].kind == DN_IMG_DATA);
  }
  {
    char *t = dn_doc_text(d);
    CHECK_STR(t, "Click here or there\n\n[Logo]\n[Pic]\n[picture]\n");
    dn_free(t);
  }
  dn_doc_free(d);
}

TEST(html_hidden_and_styles)
{
  DnDoc *d = hp("<div style=\"display:none\">preheader</div><span style=\"font-size:0px\">zero</span>"
                "<div style='max-height:0;overflow:hidden'>gone</div><p style=\"mso-hide:all\">mso</p>"
                "<p style=\"color: #336699; font-weight: bold; text-align:center; background-color: yellow\">Shown"
                " <span style=\"font-style:italic;text-decoration:underline line-through\">styled</span></p>"
                "<p><font color=red face=\"Courier New\">mono red</font> <code>c</code><sup>2</sup></p>"
                "<p hidden>attr hidden</p><div style=\"opacity:0\">clear</div>&zwnj;&#8203;");
  if (!d) return;
  CHECK_INT(d->nblocks, 2);
  if (d->nblocks == 2) {
    const DnRun *r = &d->runs[d->blocks[0].run];
    CHECK(d->blocks[0].align == DN_AL_CENTER);
    CHECK(d->blocks[0].bg == (0xFFFF00 | DN_COLOR_SET));
    CHECK(r[0].color == (0x336699 | DN_COLOR_SET) && (r[0].style & DN_ST_BOLD));
    CHECK(r[1].style == (DN_ST_BOLD | DN_ST_ITALIC | DN_ST_UNDER | DN_ST_STRIKE));
    r = &d->runs[d->blocks[1].run];
    CHECK(r[0].color == (0xFF0000 | DN_COLOR_SET) && (r[0].style & DN_ST_MONO));
    CHECK(d->blocks[1].nrun == 3 && (r[2].style & DN_ST_SUP) && (r[1].style & DN_ST_MONO));   /* the space before <code> joins its run */
  }
  dn_doc_free(d);
}

TEST(html_tables)
{
  DnDoc *d = hp("<table border=1><tr><th>Name</th><th>Qty</th></tr><tr><td>Apples<td bgcolor=#00ff00>3</tr>"
                "<tr><td colspan=2>Total <table><tr><td>inner</td></tr></table></td></tr></table><p>after");
  if (!d) return;
  CHECK_INT(d->ntables, 2);
  if (d->ntables == 2) {
    CHECK(d->tables[0].rows == 3 && d->tables[0].cols == 2 && d->tables[0].border == 1);
    CHECK(d->tables[1].parent == 0 && d->tables[1].depth == 2);
  }
  CHECK_INT(d->nblocks, 7);
  if (d->nblocks == 7) {
    CHECK(d->blocks[0].table == 0 && d->blocks[0].row == 0 && d->blocks[0].col == 0 && d->blocks[0].align == DN_AL_CENTER);
    CHECK(d->blocks[3].row == 1 && d->blocks[3].col == 1 && d->blocks[3].bg == (0x00FF00 | DN_COLOR_SET));
    CHECK(d->blocks[4].colspan == 2);
    CHECK(d->blocks[5].table == 1);
    CHECK(d->blocks[6].table == -1);
  }
  dn_doc_free(d);
  HT("<table><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table>", "a\tb\nc\td\n");
}

TEST(html_broken)
{
  HT("<p>unclosed <b>bold <i>both", "unclosed bold both\n");
  HT("</b></p></div>stray ends", "stray ends\n");
  HT("a < b and c > d", "a < b and c > d\n");
  HT("<p>one<p>two<p>three", "one\n\ntwo\n\nthree\n");
  HT("<!-- never closed <p>x", "");
  HT("<script>never closed", "");
  HT("x<br/>y</br>z", "x\ny\nz\n");
  HT("<q>said</q>", "\"said\"\n");
  HT("  lots   of\n\n spaces  ", "lots of spaces\n");
  HT("<div>Gmail</div><div>lines</div><div><br></div><div>next</div>", "Gmail\nlines\n\nnext\n");   /* (round 3) a <div><br></div> is the blank line a browser shows */
  HT("<dl><dt>Term<dd>Meaning</dl>", "Term\n  Meaning\n");
  HT("<textarea>a &lt; b</textarea><xmp><b>raw</b></xmp>", "a < b\n\n<b>raw</b>\n");
  HT("", "");
  {
    /* deep nesting and many blocks stay within their bounds */
    DnBuf b;
    DnDoc *d;
    int i;
    dn_buf_init(&b);
    for (i = 0; i < 2000; i++) dn_buf_adds(&b, "<div><span><b>");
    dn_buf_adds(&b, "deep");
    CHECK(dn_html_parse(b.p, b.n, &d) == DN_OK);
    CHECK(d->truncated && d->nblocks == 1);
    dn_doc_free(d);
    dn_buf_clear(&b);
    for (i = 0; i < 30000; i++) dn_buf_adds(&b, "<p>x");
    CHECK(dn_html_parse(b.p, b.n, &d) == DN_OK);
    CHECK(d->truncated && d->nblocks == DN_HTML_MAX_BLOCKS);
    dn_doc_free(d);
    dn_buf_free(&b);
  }
}

TEST(text_docs)
{
  DnDoc *d = NULL;
  const char *t = "Hello Ada,\r\n\r\nSee https://example.com/x. and www.example.org\n> quoted\n>> deeper\n\nBye";
  char *s;
  CHECK(dn_text_doc(t, strlen(t), &d) == DN_OK);
  if (!d) return;
  CHECK_INT(d->nblocks, 5);
  CHECK_INT(d->nlinks, 2);
  if (d->nlinks == 2) { CHECK_STR(d->links[0], "https://example.com/x"); CHECK_STR(d->links[1], "http://www.example.org"); }
  if (d->nblocks == 5) {
    CHECK(d->blocks[1].space && d->blocks[2].quote == 1 && d->blocks[3].quote == 2 && d->blocks[4].space);
    CHECK(d->runs[d->blocks[1].run + 1].link == 0);
  }
  s = dn_doc_text(d);
  CHECK_STR(s, "Hello Ada,\n\nSee https://example.com/x. and www.example.org\n> quoted\n>> deeper\n\nBye\n");
  dn_free(s);
  dn_doc_free(d);
}

/* (round 4) the font a run asks for: face by the first family, size in points */
TEST(html_fonts)
{
  const char *h = "<div style=\"font-family:'Times New Roman',serif;font-size:18pt\">a<span style=\"font-size:16px\">b</span></div>"
                  "<font face=\"Courier New\" size=\"5\">c</font><p style=\"font-family:Arial Narrow\">d</p><p>e</p>";
  DnDoc *d = NULL;
  CHECK_INT(dn_html_parse(h, strlen(h), &d), DN_OK);
  if (!d) return;
  CHECK(d->nruns >= 5);
  if (d->nruns >= 5) {
    CHECK(d->runs[0].face == DN_FACE_SERIF && d->runs[0].pt == 18);
    CHECK(d->runs[1].face == DN_FACE_SERIF && d->runs[1].pt == 12);
    CHECK(d->runs[2].face == DN_FACE_MONO && d->runs[2].pt == 18);
    CHECK(d->runs[3].face == DN_FACE_NARROW && d->runs[3].pt == 0);
    CHECK(d->runs[4].face == DN_FACE_NONE && d->runs[4].pt == 0);
  }
  dn_doc_free(d);
  CHECK_INT(dn_html_face("\"Segoe UI\", sans-serif", 22), DN_FACE_SANS);
  CHECK_INT(dn_html_face("Georgia", 7), DN_FACE_SERIF);
}

TEST(html_body_inner)
{
  const char *h = "<!DOCTYPE html><html><head><title>x</title><style>p{color:red}</style></head><BODY bgcolor=white><p>Hi <b>there</b></p>"
                  "<script>alert(1)</script><!-- c --><img src=\"cid:a@b\"><iframe src=x></iframe></body></html>";
  DnBuf b;
  dn_buf_init(&b);
  CHECK_INT(dn_html_body_inner(h, strlen(h), &b), DN_OK);
  CHECK_STR(dn_buf_str(&b), "<p>Hi <b>there</b></p><img src=\"cid:a@b\">");
  CHECK_INT(dn_html_body_inner("<p>no body<script>x", 19, &b), DN_OK);
  CHECK_STR(dn_buf_str(&b), "<p>no body");
  dn_buf_free(&b);
}

/* (round 4) <style> sheets: simple selectors applied, the element's own style after them */
TEST(html_style_sheets)
{
  const char *h = "<html><head><style type=\"text/css\"><!-- /* c */ .hide{display:none} p.note, #warn {color:#C00000;font-weight:bold}"
                  " @media screen { p { color: blue } } div p { color: green } b { font-style: italic } --></style></head>"
                  "<body><p class=\"x note\">red</p><p class=\"hide\">gone</p><p id=\"warn\" style=\"color:#0000FF\">blue</p><b>it</b><p>plain</p></body></html>";
  DnDoc *d = NULL;
  int i;
  CHECK_INT(dn_html_parse(h, strlen(h), &d), DN_OK);
  if (!d) return;
  CHECK(!strstr(dn_buf_str(&d->text), "gone"));
  for (i = 0; i < d->nruns; i++) {
    const DnRun *r = &d->runs[i];
    const char *t = d->text.p + r->off;
    if (!strncmp(t, "red", 3)) CHECK((r->color & 0xFFFFFF) == 0xC00000 && (r->style & DN_ST_BOLD));
    if (!strncmp(t, "blue", 4)) CHECK((r->color & 0xFFFFFF) == 0x0000FF && (r->style & DN_ST_BOLD));
    if (!strncmp(t, "it", 2)) CHECK((r->style & DN_ST_ITALIC) && (r->style & DN_ST_BOLD));
    if (!strncmp(t, "plain", 5)) CHECK(!(r->color & DN_COLOR_SET));
  }
  dn_doc_free(d);
}

static void html_tests(void)
{
  RUN(html_style_sheets);
  RUN(html_body_inner);
  RUN(html_fonts);
  RUN(html_entities_colors);
  RUN(html_structure);
  RUN(html_safety);
  RUN(html_hidden_and_styles);
  RUN(html_tables);
  RUN(html_broken);
  RUN(text_docs);
}
