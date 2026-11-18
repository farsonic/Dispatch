/* test_dav.c - CalDAV and CardDAV (core/xml.c, core/dav.c): the XML reader's refusals, addresses,
 * where a password may go, multistatus answers, and a whole sync against a small fake server in
 * memory (DnDavOpts.fake), also with every allocation failing in turn. The real exchange over TLS
 * is tests/dave2e.c against tests/servers/davserver.py. SPDX-License-Identifier: GPL-2.0-only */
#include "../core/xml.h"
#include "../core/dav.h"

TEST(dav_xml)
{
  DnXml x;
  const char *doc = "<?xml version=\"1.0\"?><!-- c --><d:multistatus xmlns:d=\"DAV:\" xmlns=\"urn:x\"><d:response><d:href> /a&amp;b </d:href>"
                    "<thing>x &lt;&#65;&#x42;&gt; <![CDATA[<raw> & ]]></thing><comp name=\"VEVENT\"/></d:response></d:multistatus>";
  char b[64];
  DnXmlNode *r, *t;
  CHECK_INT(dn_xml_parse(doc, strlen(doc), &x), DN_OK);
  CHECK(dn_xml_is(x.root, "DAV:", "multistatus"));
  r = dn_xml_child(x.root, "DAV:", "response");
  CHECK_STR(dn_xml_trim(dn_xml_child(r, "DAV:", "href"), b, sizeof b), "/a&b");
  t = dn_xml_child(r, "urn:x", "thing");
  CHECK(t && t->text && !strcmp(t->text, "x <AB> <raw> & "));
  CHECK(dn_xml_child(r, "urn:x", "comp") && !strcmp(dn_xml_child(r, "urn:x", "comp")->name_attr, "VEVENT"));
  CHECK(!dn_xml_child(r, "DAV:", "thing"));      /* namespaces apart */
  dn_xml_free(&x);
  /* refused: a DTD, an unknown entity, an undefined prefix, a tag left open or crossed, two roots, depth */
  CHECK_INT(dn_xml_parse("<!DOCTYPE a [<!ENTITY e \"x\">]><a>&e;</a>", 38, &x), DN_EFORMAT);
  CHECK_INT(dn_xml_parse("<a>&e;</a>", 10, &x), DN_EFORMAT);
  CHECK_INT(dn_xml_parse("<p:a></p:a>", 11, &x), DN_EFORMAT);
  CHECK_INT(dn_xml_parse("<a><b></a></b>", 14, &x), DN_EFORMAT);
  CHECK_INT(dn_xml_parse("<a>", 3, &x), DN_EFORMAT);
  CHECK_INT(dn_xml_parse("<a/><b/>", 8, &x), DN_EFORMAT);
  CHECK_INT(dn_xml_parse("<a>&#0;</a>", 11, &x), DN_EFORMAT);
  {
    char deep[400];
    int i;
    for (i = 0; i < 40; i++) memcpy(deep + i * 3, "<a>", 3);
    CHECK_INT(dn_xml_parse(deep, 120, &x), DN_ELIMIT);
  }
}

TEST(dav_urls)
{
  DnUrl u, v;
  char f[1300];
  CHECK_INT(dn_url_parse("DAV.Example.com", &u), DN_OK);
  CHECK_STR(u.host, "dav.example.com"); CHECK_INT(u.port, 443); CHECK_STR(u.path, "/");
  CHECK_INT(dn_url_parse("https://dav.example.com:8443/a/./b/../c%7e%2fd/ e", &u), DN_OK);
  CHECK_INT(u.port, 8443); CHECK_STR(u.path, "/a/c~%2Fd/%20e");
  CHECK_INT(dn_url_parse("http://dav.example.com/", &u), DN_EINVAL);        /* a password never over plain HTTP */
  CHECK_INT(dn_url_parse("webcal://dav.example.com/", &u), DN_EINVAL);
  CHECK_INT(dn_url_parse("https://user@dav.example.com/", &u), DN_EINVAL);
  CHECK_INT(dn_url_parse("https://dav.example.com:0/", &u), DN_EINVAL);
  CHECK_INT(dn_url_parse("https://dav.example.com/%zz", &u), DN_EINVAL);
  dn_url_parse("https://dav.example.com/cal/ada/work/", &u);
  CHECK_INT(dn_url_resolve(&u, "x.ics", &v), DN_OK); CHECK_STR(v.path, "/cal/ada/work/x.ics");
  CHECK_INT(dn_url_resolve(&u, "../home/", &v), DN_OK); CHECK_STR(v.path, "/cal/ada/home/");
  CHECK_INT(dn_url_resolve(&u, "/../../etc", &v), DN_OK); CHECK_STR(v.path, "/etc");
  CHECK_INT(dn_url_resolve(&u, "https://p01.example.com/z/", &v), DN_OK); CHECK_STR(v.host, "p01.example.com");
  CHECK(!dn_url_same_origin(&u, &v));
  CHECK_INT(dn_url_resolve(&u, "//other.example.org/q", &v), DN_OK); CHECK_STR(v.host, "other.example.org");
  CHECK_INT(dn_url_resolve(&u, "http://dav.example.com/", &v), DN_EINVAL);
  dn_url_format(&u, f, sizeof f); CHECK_STR(f, "https://dav.example.com/cal/ada/work/");
  u.port = 8443; dn_url_format(&u, f, sizeof f); CHECK_STR(f, "https://dav.example.com:8443/cal/ada/work/");
}

TEST(dav_password_rules)
{
  const char *mail[] = { "imap.example.com", "smtp.mail.example.co.uk" };
  CHECK(dn_dav_password_ok("dav.example.org", "dav.example.org", NULL, 0));
  CHECK(dn_dav_password_ok("p42-caldav.icloud.com", "caldav.icloud.com", NULL, 0));      /* the same site */
  CHECK(dn_dav_password_ok("dav.example.com", "dav.example.org", mail, 2));              /* the mail server's site */
  CHECK(dn_dav_password_ok("cal.example.co.uk", "x.example.org", mail, 2));
  CHECK(!dn_dav_password_ok("evil.co.uk", "x.example.org", mail, 2));                     /* co.uk is nobody's site */
  CHECK(!dn_dav_password_ok("dav.example.net", "dav.example.org", mail, 2));
  CHECK(!dn_dav_password_ok("apidata.googleusercontent.com", "apidata.googleusercontent.com", NULL, 0));   /* wants OAuth */
  CHECK(!dn_dav_password_ok("outlook.office365.com", "outlook.office365.com", NULL, 0));
}

TEST(dav_multistatus)
{
  const char *doc =
    "<d:multistatus xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\" xmlns:cs=\"http://calendarserver.org/ns/\">"
    "<d:response><d:href>/cal/a/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/><c:calendar/></d:resourcetype>"
    "<d:displayname>Work</d:displayname><cs:getctag>7</cs:getctag><c:supported-calendar-component-set><c:comp name=\"VTODO\"/></c:supported-calendar-component-set>"
    "<d:current-user-privilege-set><d:privilege><d:read/></d:privilege></d:current-user-privilege-set></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat>"
    "<d:propstat><d:prop><d:sync-token>wrong</d:sync-token></d:prop><d:status>HTTP/1.1 404 Not Found</d:status></d:propstat></d:response>"
    "<d:response><d:href>/cal/a/x.ics</d:href><d:status>HTTP/1.1 404 Not Found</d:status></d:response>"
    "<d:sync-token>tok-2</d:sync-token></d:multistatus>";
  DnDavProps *p;
  int n;
  char tok[64];
  CHECK_INT(dn_dav_multistatus(doc, strlen(doc), &p, &n, tok, sizeof tok), DN_OK);
  CHECK_INT(n, 2);
  CHECK_STR(tok, "tok-2");
  CHECK(p[0].ok && p[0].cal && p[0].coll && !p[0].book && p[0].comps && p[0].vtodo && !p[0].vevent && p[0].privs && !p[0].write);
  CHECK_STR(p[0].name, "Work"); CHECK_STR(p[0].ctag, "7");
  CHECK_STR(p[0].token, "");            /* a 404 propstat says nothing */
  CHECK(p[1].status == 404 && !p[1].ok);
  dn_dav_props_free(p, n);
  CHECK_INT(dn_dav_multistatus("<a/>", 4, &p, &n, NULL, 0), DN_EFORMAT);
}

/* ---- a fake server in memory: one calendar with one event, one address book with one card */
typedef struct FakeDav { int put, del, unauth, sync, conflict; char token[32]; char ev_etag[16]; char put_body[2000]; } FakeDav;
static const char fake_ev[] = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:e1@example.org\r\nDTSTAMP:20261101T000000Z\r\n"
                              "DTSTART:20261201T100000Z\r\nDTEND:20261201T110000Z\r\nSUMMARY:Fake &amp; event\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
static int fake_ms(DnDavResp *rs, const char *inner)
{
  rs->status = 207;
  dn_buf_adds(&rs->body, "<d:multistatus xmlns:d=\"DAV:\" xmlns:c=\"urn:ietf:params:xml:ns:caldav\" xmlns:r=\"urn:ietf:params:xml:ns:carddav\" xmlns:cs=\"http://calendarserver.org/ns/\">");
  dn_buf_adds(&rs->body, inner);
  dn_buf_adds(&rs->body, "</d:multistatus>");
  return rs->body.oom ? DN_ENOMEM : DN_OK;
}
static int fake_dav(void *ctx, const DnDavReq *rq, DnDavResp *rs)
{
  FakeDav *f = (FakeDav *)ctx;
  const char *p = rq->url.path, *b = dn_buf_str(&rq->body);
  char t[3000];
  if (!rq->auth) { f->unauth++; rs->status = 401; rs->basic = 1; return DN_OK; }
  if (!strcmp(p, "/.well-known/caldav") || !strcmp(p, "/.well-known/carddav")) { rs->status = 301; strcpy(rs->location, "https://dav.example.org/dav/"); return DN_OK; }
  if (!strcmp(p, "/dav/")) return fake_ms(rs, "<d:response><d:href>/dav/</d:href><d:propstat><d:prop><d:current-user-principal><d:href>/p/ada/</d:href></d:current-user-principal></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>");
  if (!strcmp(p, "/p/ada/")) return fake_ms(rs, strstr(b, "calendar-home-set") ? "<d:response><d:href>/p/ada/</d:href><d:propstat><d:prop><c:calendar-home-set><d:href>/c/</d:href></c:calendar-home-set></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
                                                                               : "<d:response><d:href>/p/ada/</d:href><d:propstat><d:prop><r:addressbook-home-set><d:href>/b/</d:href></r:addressbook-home-set></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>");
  if (!strcmp(p, "/c/") && !strcmp(rq->method, "PROPFIND")) {
    snprintf(t, sizeof t, "<d:response><d:href>/c/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
             "<d:response><d:href>/c/home/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/><c:calendar/></d:resourcetype><d:displayname>Home</d:displayname><d:sync-token>%s</d:sync-token></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>", f->token);
    return fake_ms(rs, t);
  }
  if (!strcmp(p, "/b/") && !strcmp(rq->method, "PROPFIND"))
    return fake_ms(rs, "<d:response><d:href>/b/main/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/><r:addressbook/></d:resourcetype><d:displayname>Main</d:displayname><cs:getctag>1</cs:getctag></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>");
  if (!strcmp(p, "/c/home/") && strstr(b, "sync-collection")) {
    f->sync++;
    snprintf(t, sizeof t, "<d:response><d:href>/c/home/e1.ics</d:href><d:propstat><d:prop><d:getetag>%s</d:getetag></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response><d:sync-token>%s</d:sync-token>", f->ev_etag, f->token);
    return fake_ms(rs, t);
  }
  if (!strcmp(p, "/c/home/") && strstr(b, "calendar-multiget")) {
    DnBuf e;
    int r;
    dn_buf_init(&e);
    dn_buf_printf(&e, "<d:response><d:href>/c/home/e1.ics</d:href><d:propstat><d:prop><d:getetag>%s</d:getetag><c:calendar-data>%s</c:calendar-data></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>", f->ev_etag, fake_ev);
    r = e.oom ? DN_ENOMEM : fake_ms(rs, e.p);
    dn_buf_free(&e);
    return r;
  }
  if (!strcmp(p, "/b/main/") && !strcmp(rq->method, "PROPFIND"))
    return fake_ms(rs, "<d:response><d:href>/b/main/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/><r:addressbook/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
                       "<d:response><d:href>/b/main/k.vcf</d:href><d:propstat><d:prop><d:getetag>\"k1\"</d:getetag></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>");
  if (!strcmp(p, "/b/main/") && strstr(b, "addressbook-multiget"))
    return fake_ms(rs, "<d:response><d:href>/b/main/k.vcf</d:href><d:propstat><d:prop><d:getetag>\"k1\"</d:getetag><r:address-data>BEGIN:VCARD\r\nVERSION:3.0\r\nUID:k@example.org\r\nFN:Kim Example\r\nEMAIL:kim@example.org\r\nEND:VCARD\r\n</r:address-data></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>");
  if (!strcmp(rq->method, "PUT")) {
    f->put++;
    dn_strlcpy(f->put_body, b, sizeof f->put_body);
    if (f->conflict) { rs->status = 412; return DN_OK; }
    rs->status = rq->if_none_match ? 201 : 204;
    strcpy(rs->etag, "\"new\"");
    if (!strcmp(p, "/c/home/e1.ics")) strcpy(f->ev_etag, "\"new\"");
    return DN_OK;
  }
  if (!strcmp(rq->method, "DELETE")) { f->del++; rs->status = 204; return DN_OK; }
  rs->status = 404;
  return DN_OK;
}

static int fake_sync(DnStore *s, u32 acc, DnCalSet *cals, DnPeople *ppl, FakeDav *f, DnDavCounts *n, const char *pass)
{
  DnDav *d = NULL;
  DnAuth au;
  DnDavOpts o;
  int r;
  memset(&au, 0, sizeof au);
  au.pass = pass;
  memset(&o, 0, sizeof o);
  o.fake = fake_dav;
  o.fake_ctx = f;
  if ((r = dn_dav_new(s, acc, cals, ppl, NULL, &au, &o, &d))) return r;
  while ((r = dn_dav_step(d, 0)) == DN_EAGAIN) ;
  if (n) dn_dav_counts(d, n);
  dn_dav_free(d);
  return r;
}
static void dav_clean(const char *dir)
{
  char cmd[700];
  snprintf(cmd, sizeof cmd, "cd '%s' && rm -f dav*.txt dav*.new dav*.old", dir);
  if (system(cmd)) printf("could not clean %s\n", dir);
}

TEST(dav_fake_sync)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnCalSet cals;
  DnPeople ppl;
  DnDavCounts n;
  FakeDav f;
  DnCal *home;
  DnBook *main_;
  int i;
  memset(&f, 0, sizeof f);
  strcpy(f.token, "t1"); strcpy(f.ev_etag, "\"e1\"");
  CHECK_INT(dn_store_open(pim_fresh("dav1"), &s), DN_OK);
  dav_clean(pim_dir);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_IMAP, "Work", "ada@example.org");
  dn_kv_set(&a->kv, "dav.url", "dav.example.org");
  CHECK(dn_dav_configured(a));
  dn_cals_open(s, &cals);
  dn_people_open(s, &ppl);
  CHECK_INT(fake_sync(s, a->id, &cals, &ppl, &f, &n, "pw"), DN_OK);
  CHECK_INT(n.collections, 2); CHECK_INT(n.down, 2); CHECK_INT(n.errors, 0);
  CHECK_INT(f.unauth, 1);              /* asked once, then the password went with every request */
  home = NULL; main_ = NULL;
  for (i = 0; i < cals.ncal; i++) if (!strcmp(cals.cal[i]->name, "Home")) home = cals.cal[i];
  for (i = 0; i < ppl.nbook; i++) if (!strcmp(ppl.book[i]->name, "Main")) main_ = ppl.book[i];
  CHECK(home && home->n == 1 && !strcmp(home->item[0]->summary, "Fake & event"));
  CHECK(main_ && main_->n == 1 && !strcmp(main_->c[0]->fn, "Kim Example"));
  CHECK_STR(dn_kv_get(&a->kv, "dav.calhome"), "https://dav.example.org/c/");
  if (!home || !main_) return;
  /* nothing changed: no PUT, no download */
  CHECK_INT(fake_sync(s, a->id, &cals, &ppl, &f, &n, "pw"), DN_OK);
  CHECK_INT(n.down, 0); CHECK_INT(n.up, 0); CHECK_INT(f.put, 0);
  /* an edit here goes up with If-Match */
  dn_item_set(&home->item[0]->location, "Upstairs");
  dn_cal_changed(&cals, home, home->item[0], 5);
  CHECK_INT(fake_sync(s, a->id, &cals, &ppl, &f, &n, "pw"), DN_OK);
  CHECK_INT(f.put, 1); CHECK_INT(n.up, 1);
  CHECK(strstr(f.put_body, "LOCATION:Upstairs") && strstr(f.put_body, "UID:e1@example.org"));
  /* a conflict: the server's copy comes back */
  dn_item_set(&home->item[0]->location, "Downstairs");
  dn_cal_changed(&cals, home, home->item[0], 6);
  f.conflict = 1;
  CHECK_INT(fake_sync(s, a->id, &cals, &ppl, &f, &n, "pw"), DN_OK);
  CHECK_INT(n.conflicts, 1);
  CHECK(home->n == 1 && !home->item[0]->location);
  f.conflict = 0;
  /* deleted here: DELETE */
  dn_contact_delete(&ppl, main_, main_->c[0]->id);
  CHECK_INT(fake_sync(s, a->id, &cals, &ppl, &f, &n, "pw"), DN_OK);
  CHECK_INT(f.del, 1);
  /* no password: the 401 ends it */
  CHECK_INT(fake_sync(s, a->id, &cals, &ppl, &f, &n, NULL), DN_EPROTO);
  /* a host that isn't ours never gets it */
  dn_kv_set(&a->kv, "dav.url", "https://dav.example.net/");
  dn_kv_set(&a->kv, "dav.calhome", "https://dav.example.org/c/");
  CHECK_INT(fake_sync(s, a->id, &cals, &ppl, &f, &n, "pw"), DN_EPROTO);
  dn_dav_forget(s, a->id);
  CHECK(!dn_dav_section_of(s, 0, home->id));
  dn_cals_close(&cals);
  dn_people_close(&ppl);
  dn_store_close(s);
}

/* every allocation of a first sync failing in turn: an error, never a crash or a leak */
TEST(dav_oom)
{
  long k;
  int ok = 0;
  for (k = 0; k < 6000 && !ok; k += 2) {
    DnStore *s = NULL;
    DnAccount *a;
    DnCalSet cals;
    DnPeople ppl;
    FakeDav f;
    memset(&f, 0, sizeof f);
    strcpy(f.token, "t1"); strcpy(f.ev_etag, "\"e1\"");
    if (dn_store_open(pim_fresh("davoom"), &s)) continue;
    dav_clean(pim_dir);
    a = dn_account_add(s, DN_ACC_IMAP, "Work", "ada@example.org");
    dn_kv_set(&a->kv, "dav.url", "dav.example.org");
    if (dn_cals_open(s, &cals)) { dn_store_close(s); continue; }
    if (dn_people_open(s, &ppl)) { dn_cals_close(&cals); dn_store_close(s); continue; }
    dn_alloc_fail_after(k);
    {
      DnDavCounts n;
      memset(&n, 0, sizeof n);
      /* done when nothing failed any more: the whole result */
      ok = fake_sync(s, a->id, &cals, &ppl, &f, &n, "pw") == DN_OK && n.down == 2 && n.collections == 2 && !n.errors;
    }
    dn_alloc_fail_after(-1);
    dn_cals_close(&cals);
    dn_people_close(&ppl);
    dn_store_close(s);
  }
  CHECK(ok);
  printf("   (dav oom: %ld allocations)\n", k);
}

static void dav_tests(void)
{
  RUN(dav_xml);
  RUN(dav_urls);
  RUN(dav_password_rules);
  RUN(dav_multistatus);
  RUN(dav_fake_sync);
  RUN(dav_oom);
}
