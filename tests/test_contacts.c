/* test_contacts.c - vCard 2.1/3.0/4.0 in and out, address books in the store, groups, search,
 * duplicates merged, address completion and Check Names. SPDX-License-Identifier: GPL-2.0-only */
#include "../core/contacts.h"

static const char vcards[] =
  /* Outlook's 2.1, quoted-printable Latin-1, bare types, a photo */
  "BEGIN:VCARD\r\nVERSION:2.1\r\nN;ENCODING=QUOTED-PRINTABLE;CHARSET=ISO-8859-1:M=FCller;J=FCrgen;;Dr.\r\nFN;ENCODING=QUOTED-PRINTABLE;CHARSET=ISO-8859-1:Dr. J=FCrgen M=FCller\r\n"
  "ORG:Example GmbH;Vertrieb\r\nTITLE:Leiter\r\nTEL;WORK;VOICE:+49 30 1234567\r\nTEL;CELL;VOICE:+49 170 1234567\r\n"
  "ADR;WORK;ENCODING=QUOTED-PRINTABLE;CHARSET=ISO-8859-1:;;Hauptstra=DFe 1;Berlin;;10115;Deutschland\r\n"
  "EMAIL;PREF;INTERNET:juergen@example.com\r\nEMAIL;INTERNET:jm@example.org\r\nBDAY:19650615\r\n"
  "NOTE;ENCODING=QUOTED-PRINTABLE:Zeile eins=0D=0A=\r\nZeile zwei\r\nPHOTO;JPEG;ENCODING=BASE64:\r\n /9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAgGBgcGBQgHBwcJCQgKDBQNDAsLDBkSEw8U\r\n\r\n"
  "X-MS-OL-DEFAULT-POSTAL-ADDRESS:2\r\nEND:VCARD\r\n"
  /* 3.0 with Apple's group, item groups and an escaped note */
  "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ada Lovelace\r\nN:Lovelace;Ada;King;Lady;\r\nNICKNAME:Ada\r\nitem1.EMAIL;type=INTERNET;type=pref:ada@example.org\r\n"
  "item1.X-ABLabel:_$!<Other>!$_\r\nTEL;type=HOME;type=VOICE:+44 20 7946 0000\r\nURL:https://example.org/ada\r\nBDAY:--1210\r\n"
  "NOTE:Count\\, of Lovelace\\nmathematician\r\nCATEGORIES:Friends,VIP\r\nUID:ada-1\r\nX-DISPATCH-FAVORITE:1\r\nEND:VCARD\r\n"
  "BEGIN:VCARD\r\nVERSION:3.0\r\nX-ADDRESSBOOKSERVER-KIND:group\r\nFN:Team\r\nN:Team;;;;\r\nUID:team-1\r\n"
  "X-ADDRESSBOOKSERVER-MEMBER:urn:uuid:ada-1\r\nX-ADDRESSBOOKSERVER-MEMBER:mailto:bob@example.com\r\nEND:VCARD\r\n"
  /* 4.0: KIND, MEMBER, a data: photo, PREF, tel: URIs, ANNIVERSARY */
  "BEGIN:VCARD\r\nVERSION:4.0\r\nKIND:individual\r\nFN:Bob Smith\r\nN:Smith;Bob;;;\r\nEMAIL;TYPE=work;PREF=1:bob@example.com\r\n"
  "TEL;VALUE=uri;TYPE=\"voice,cell\":tel:+1-555-555-0100\r\nPHOTO:data:image/png;base64,iVBORw0KGgo=\r\nANNIVERSARY:20100601\r\n"
  "UID:urn:uuid:bob-4\r\nREV:20261118T090000Z\r\nEND:VCARD\r\n"
  "BEGIN:VCARD\r\nVERSION:4.0\r\nKIND:group\r\nFN:Everyone\r\nMEMBER:urn:uuid:team-1\r\nMEMBER:mailto:carol@example.net\r\nMEMBER:urn:uuid:everyone-4\r\nUID:everyone-4\r\nEND:VCARD\r\n";

static DnContact *by_name(DnContact **v, int n, const char *name)
{
  int i;
  for (i = 0; i < n; i++) if (!strcmp(dn_contact_name(v[i]), name)) return v[i];
  return NULL;
}

TEST(vcard_read_write)
{
  DnContact **v, *c;
  int n, i;
  CHECK_INT(dn_vcard_read(vcards, sizeof vcards - 1, &v, &n), DN_OK);
  CHECK_INT(n, 5);
  c = by_name(v, n, "Dr. J\303\274rgen M\303\274ller");
  CHECK(c != NULL);
  if (c) {
    CHECK_STR(c->family, "M\303\274ller");
    CHECK_STR(c->given, "J\303\274rgen");
    CHECK_STR(c->prefix, "Dr.");
    CHECK_STR(c->org, "Example GmbH");
    CHECK_STR(c->dept, "Vertrieb");
    CHECK_INT(c->ntel, 2);
    CHECK(c->ntel == 2 && !strcmp(c->tel[1].type, "cell,voice"));
    CHECK(c->nadr == 1 && !strcmp(c->adr[0].street, "Hauptstra\303\237e 1") && !strcmp(c->adr[0].city, "Berlin") && !strcmp(c->adr[0].type, "work"));
    CHECK_INT(c->nemail, 2);
    CHECK_STR(dn_contact_email(c), "juergen@example.com");
    CHECK(c->bday_y == 1965 && c->bday_m == 6 && c->bday_d == 15);
    CHECK_STR(c->note, "Zeile eins\nZeile zwei");
    CHECK(c->nphoto == 51 && c->photo_type && !strcmp(c->photo_type, "image/jpeg") && (u8)c->photo[0] == 0xFF);
    CHECK(c->extra && strstr(c->extra, "X-MS-OL-DEFAULT-POSTAL-ADDRESS:2"));
  }
  c = by_name(v, n, "Ada Lovelace");
  CHECK(c != NULL);
  if (c) {
    CHECK(c->nemail == 1 && !strcmp(c->email[0].type, "pref"));
    CHECK(c->bday_y == 0 && c->bday_m == 12 && c->bday_d == 10);
    CHECK_STR(c->note, "Count, of Lovelace\nmathematician");
    CHECK(c->ncat == 2 && c->favorite);
    CHECK_STR(c->middle, "King");
    CHECK(c->extra && strstr(c->extra, "item1.X-ABLABEL:"));
  }
  c = by_name(v, n, "Team");
  CHECK(c && c->group && c->nmember == 2);
  c = by_name(v, n, "Bob Smith");
  CHECK(c != NULL);
  if (c) {
    CHECK(c->ntel == 1 && !strcmp(c->tel[0].value, "+1-555-555-0100") && !strcmp(c->tel[0].type, "voice,cell"));
    CHECK(c->nemail == 1 && !strcmp(c->email[0].type, "work,pref"));
    CHECK(c->nphoto == 8 && !strcmp(c->photo_type, "image/png"));
    CHECK(c->anniv_y == 2010 && c->anniv_m == 6);
    CHECK_INT(c->rev, dn_time_make(2026, 11, 18, 9, 0, 0, 0));
  }
  /* each written as 3.0 and 4.0 and read back: the same */
  for (i = 0; i < n; i++) {
    int ver;
    for (ver = 3; ver <= 4; ver++) {
      DnBuf b;
      DnContact **w;
      int m;
      dn_buf_init(&b);
      CHECK_INT(dn_vcard_write(v[i], ver, &b), DN_OK);
      CHECK_INT(dn_vcard_read(b.p, b.n, &w, &m), DN_OK);
      CHECK_INT(m, 1);
      if (m == 1) {
        DnContact *x = v[i], *y = w[0];
        int same = !strcmp(dn_contact_name(x), dn_contact_name(y)) && x->nemail == y->nemail && x->ntel == y->ntel && x->nadr == y->nadr &&
                   x->nphoto == y->nphoto && (!x->nphoto || !memcmp(x->photo, y->photo, x->nphoto)) && x->group == y->group &&
                   x->nmember == y->nmember && x->bday_m == y->bday_m && x->bday_y == y->bday_y && x->favorite == y->favorite &&
                   x->ncat == y->ncat && !strcmp(x->note ? x->note : "", y->note ? y->note : "") && x->anniv_y == y->anniv_y;
        int k;
        for (k = 0; k < x->nemail && same; k++) same = !strcmp(x->email[k].value, y->email[k].value) && !strcmp(x->email[k].type, y->email[k].type);
        for (k = 0; k < x->ntel && same; k++) same = !strcmp(x->tel[k].type, y->tel[k].type);
        if (!same) { printf("   card %d as %d.0 differs\n", i, ver); t_show("text", b.p); }
        CHECK(same);
        dn_contact_free(w[0]);
      }
      dn_free(w);
      dn_buf_free(&b);
    }
  }
  {
    DnBuf b;
    c = by_name(v, n, "Ada Lovelace");
    dn_buf_init(&b);
    dn_vcard_write(c, 3, &b);
    CHECK(strstr(b.p, "EMAIL;TYPE=INTERNET,PREF:ada@example.org\r\n") && strstr(b.p, "BDAY:--12-10\r\n") && strstr(b.p, "N:Lovelace;Ada;King;Lady;\r\n"));
    dn_buf_clear(&b);
    dn_vcard_write(c, 4, &b);
    CHECK(strstr(b.p, "EMAIL;PREF=1:ada@example.org\r\n") && strstr(b.p, "BDAY:--1210\r\n"));
    dn_buf_free(&b);
  }
  for (i = 0; i < n; i++) dn_contact_free(v[i]);
  dn_free(v);
  /* names split as people write them */
  c = dn_contact_new();
  dn_contact_set_name(c, "Lovelace, Ada King");
  CHECK(!strcmp(c->family, "Lovelace") && !strcmp(c->given, "Ada") && !strcmp(c->middle, "King"));
  dn_contact_set_name(c, "Prof. Charles Xavier Babbage");
  CHECK(!strcmp(c->prefix, "Prof.") && !strcmp(c->given, "Charles") && !strcmp(c->middle, "Xavier") && !strcmp(c->family, "Babbage"));
  dn_contact_set_name(c, "Cher");
  CHECK(!strcmp(c->given, "Cher") && !c->family && !strcmp(c->fn, "Cher"));
  {
    DnBuf b;
    dn_buf_init(&b);
    dn_contact_set_name(c, "Grace Hopper");
    dn_contact_file_as(c, &b);
    CHECK_STR(dn_buf_str(&b), "Hopper, Grace");
    dn_buf_free(&b);
  }
  dn_contact_free(c);
  /* hostile cards */
  {
    static const char bad[] = "BEGIN:VCARD\nPHOTO;ENCODING=b:!!!!\nPHOTO:data:image/x;base64\nEMAIL:\nBDAY:--1399\nBDAY:2026-02-30\nN:;;;;;;;;;;;;;\nEND:VCARD\nBEGIN:VCARD\nEND:VCARD";
    CHECK_INT(dn_vcard_read(bad, sizeof bad - 1, &v, &n), DN_OK);
    CHECK_INT(n, 2);
    for (i = 0; i < n; i++) dn_contact_free(v[i]);
    dn_free(v);
  }
}

TEST(people_store)
{
  DnStore *s;
  DnPeople p;
  DnBook *b;
  DnContact *c, *team, *ada, *bob;
  DnAddrList l;
  DnPeopleHit *hits;
  DnSuggestList sl;
  int added, updated, nh, i, *da, *db, nd;
  CHECK_INT(dn_store_open(pim_fresh("people1"), &s), DN_OK);
  CHECK_INT(dn_people_open(s, &p), DN_OK);
  CHECK_INT(p.nbook, 1);
  b = dn_book_default(&p);
  CHECK(b && !strcmp(b->name, "Contacts"));
  CHECK_INT(dn_book_import(&p, b, vcards, sizeof vcards - 1, NOW, &added, &updated), DN_OK);
  CHECK(added == 5 && updated == 0 && b->n == 5);
  CHECK_INT(dn_book_import(&p, b, vcards, sizeof vcards - 1, NOW, &added, &updated), DN_OK);
  CHECK(added == 1 && updated == 4 && b->n == 6);    /* the 2.1 card has no UID: it comes again */
  /* groups expanded: Everyone = Team (Ada, bob@) + carol, itself once */
  team = dn_people_by_uid(&p, "team-1", NULL);
  CHECK(team != NULL);
  memset(&l, 0, sizeof l);
  CHECK_INT(dn_group_expand(&p, dn_people_by_uid(&p, "everyone-4", NULL), &l), DN_OK);
  CHECK_INT(l.n, 3);
  if (l.n == 3) {
    CHECK(!strcmp(l.a[0].addr, "ada@example.org") && !strcmp(l.a[0].name, "Ada Lovelace"));
    CHECK(!strcmp(l.a[1].addr, "bob@example.com") && !strcmp(l.a[1].name, "Bob Smith"));
    CHECK_STR(l.a[2].addr, "carol@example.net");
  }
  dn_addrlist_free(&l);
  /* search and favourites */
  CHECK_INT(dn_people_search(&p, "muller berlin", &hits, &nh), DN_OK);
  CHECK_INT(nh, 2);
  dn_free(hits);
  CHECK_INT(dn_people_search(&p, "", &hits, &nh), DN_OK);
  CHECK_INT(nh, 6);
  /* sorted by File As: Everyone, Lovelace, Müller (x2), Smith, Team */
  CHECK(nh == 6 && !strcmp(dn_contact_name(hits[0].c), "Everyone") && !strcmp(hits[1].c->family, "Lovelace") && !strcmp(hits[4].c->family, "Smith"));
  dn_free(hits);
  CHECK_INT(dn_people_favorites(&p, &hits, &nh), DN_OK);
  CHECK(nh == 1 && !strcmp(hits[0].c->given, "Ada"));
  dn_free(hits);
  /* the two Müllers are duplicates: merged */
  CHECK_INT(dn_people_duplicates(b, &da, &db, &nd), DN_OK);
  CHECK_INT(nd, 1);
  if (nd == 1) {
    u32 keep = b->c[da[0]]->id, drop = b->c[db[0]]->id;
    dn_labeled_add(&b->c[db[0]]->tel, &b->c[db[0]]->ntel, "+49 30 7654321", "home");
    CHECK_INT(dn_contact_merge(&p, b, keep, drop, NOW), DN_OK);
    CHECK_INT(b->n, 5);
    c = dn_contact_get(b, keep);
    CHECK(c && c->ntel == 3 && c->nemail == 2);
  }
  dn_free(da);
  dn_free(db);
  /* Add Sender to Contacts */
  CHECK_INT(dn_people_add_sender(&p, b, "Grace Hopper", "grace@example.net", NOW, &c), DN_OK);
  CHECK(c && !strcmp(c->family, "Hopper") && b->n == 6);
  CHECK_INT(dn_people_add_sender(&p, b, "Someone Else", "GRACE@example.net", NOW, &c), DN_OK);
  CHECK(b->n == 6 && !strcmp(c->given, "Grace"));
  /* a new list */
  ada = dn_people_by_addr(&p, "ada@example.org", NULL);
  bob = dn_people_by_addr(&p, "bob@example.com", NULL);
  c = dn_group_new(&p, b, "Lunch", NOW);
  CHECK(c && ada && bob);
  if (c && ada && bob) {
    dn_group_add_contact(c, ada);
    dn_group_add_address(c, "Dave", "dave@example.org");
    CHECK_INT(dn_group_add_contact(c, c), DN_EINVAL);
    CHECK_INT(c->nmember, 2);
  }
  /* completion: what was mailed counts most; words of names and parts of addresses */
  dn_people_note_sent(&p, "Carol Jones", "carol@example.net", NOW - 86400);
  dn_people_note_sent(&p, "Carol Jones", "carol@example.net", NOW - 86400);
  dn_people_note_sent(&p, "Carl", "carl.zeiss@example.com", NOW - 86400 * 400);
  {
    DnCompose cm;
    dn_compose_init(&cm);
    dn_addrlist_add(&cm.to, "Ada Lovelace", "ada@example.org");
    dn_addrlist_add(&cm.cc, "", "zed@example.com");
    dn_people_note_compose(&p, &cm, NOW);
    dn_compose_free(&cm);
  }
  CHECK_INT(dn_people_complete(&p, "car", 10, NOW, &sl), DN_OK);
  CHECK_INT(sl.n, 2);
  if (sl.n == 2) { CHECK_STR(sl.v[0].addr, "carol@example.net"); CHECK_STR(sl.v[1].addr, "carl.zeiss@example.com"); }
  dn_suggest_free(&sl);
  CHECK_INT(dn_people_complete(&p, "zeiss", 10, NOW, &sl), DN_OK);
  CHECK(sl.n == 1 && !strcmp(sl.v[0].addr, "carl.zeiss@example.com"));
  dn_suggest_free(&sl);
  CHECK_INT(dn_people_complete(&p, "LOVE", 10, NOW, &sl), DN_OK);
  CHECK(sl.n == 1 && sl.v[0].c == ada && !strcmp(sl.v[0].name, "Ada Lovelace"));
  dn_suggest_free(&sl);
  CHECK_INT(dn_people_complete(&p, "jurg", 10, NOW, &sl), DN_OK);     /* Jürgen, accents ignored */
  CHECK_INT(sl.n, 2);
  dn_suggest_free(&sl);
  CHECK_INT(dn_people_complete(&p, "tea", 10, NOW, &sl), DN_OK);
  CHECK(sl.n == 1 && sl.v[0].c == team && !sl.v[0].addr[0]);
  dn_suggest_free(&sl);
  /* Check Names */
  memset(&l, 0, sizeof l);
  CHECK_INT(dn_people_resolve(&p, "Team", NOW, &l), DN_OK);
  CHECK_INT(l.n, 2);
  CHECK_INT(dn_people_resolve(&p, "zeiss", NOW, &l), DN_OK);
  CHECK(l.n == 3 && !strcmp(l.a[2].addr, "carl.zeiss@example.com"));
  CHECK_INT(dn_people_resolve(&p, "dr. j\303\274rgen m\303\274ller", NOW, &l), DN_OK);
  CHECK(l.n == 4 && !strcmp(l.a[3].addr, "juergen@example.com"));
  CHECK_INT(dn_people_resolve(&p, "nobody-like-this", NOW, &l), DN_ENOTFOUND);
  CHECK_INT(dn_people_resolve(&p, "\"X Y\" <xy@example.org>, z@example.org", NOW, &l), DN_OK);
  CHECK(l.n == 6 && !strcmp(l.a[4].name, "X Y"));
  CHECK_INT(dn_people_resolve(&p, "c", NOW, &l), DN_EINVAL);
  dn_addrlist_free(&l);
  dn_people_close(&p);
  dn_store_close(s);
  /* read back from the drawer */
  CHECK_INT(dn_store_open(pim_dir, &s), DN_OK);
  CHECK_INT(dn_people_open(s, &p), DN_OK);
  b = dn_book_default(&p);
  CHECK(b && b->n == 7);
  CHECK(p.nseen == 4);
  {
    DnContact *g = NULL;
    for (i = 0; b && i < b->n; i++) if (!strcmp(dn_contact_name(b->c[i]), "Lunch")) g = b->c[i];
    CHECK(g && g->group && g->nmember == 2);
    c = dn_people_by_addr(&p, "bob@example.com", NULL);
    CHECK(c && c->nphoto == 8);
  }
  {
    DnBook *b2 = dn_book_add(&p, "Work");
    CHECK(b2 && p.nbook == 2);
    CHECK_INT(dn_book_remove(&p, b2->id), DN_OK);
  }
  dn_people_close(&p);
  dn_store_close(s);
}

TEST(people_scan_sent)
{
  DnStore *s;
  DnPeople p;
  DnAccount *a;
  DnFolder *sent;
  static const char m1[] = "From: me@example.org\r\nTo: Ada Lovelace <ada@example.org>, bob@example.com\r\nCc: \"Smith, J\" <js@example.net>\r\nDate: Mon, 16 Nov 2026 10:00:00 +0000\r\nSubject: a\r\n\r\nx\r\n";
  static const char m2[] = "From: me@example.org\r\nTo: ada@example.org\r\nDate: Tue, 17 Nov 2026 10:00:00 +0000\r\nSubject: b\r\n\r\ny\r\n";
  DnSuggestList sl;
  CHECK_INT(dn_store_open(pim_fresh("people2"), &s), DN_OK);
  a = dn_account_add(s, DN_ACC_LOCAL, "Local", "me@example.org");
  sent = dn_folder_of_kind(s, a->id, FK_SENT);
  CHECK(sent != NULL);
  dn_msg_add(s, sent, m1, sizeof m1 - 1, MF_READ, 0, NULL);
  dn_msg_add(s, sent, m2, sizeof m2 - 1, MF_READ, 0, NULL);
  CHECK_INT(dn_people_open(s, &p), DN_OK);
  CHECK_INT(dn_people_scan_sent(&p, s, sent), DN_OK);
  CHECK_INT(p.nseen, 3);
  CHECK_INT(dn_people_complete(&p, "a", 5, NOW, &sl), DN_OK);
  CHECK(sl.n >= 1 && !strcmp(sl.v[0].addr, "ada@example.org") && !strcmp(sl.v[0].name, "Ada Lovelace"));
  dn_suggest_free(&sl);
  CHECK_INT(dn_people_complete(&p, "smith", 5, NOW, &sl), DN_OK);
  CHECK(sl.n == 1 && !strcmp(sl.v[0].name, "Smith, J"));
  dn_suggest_free(&sl);
  dn_people_close(&p);
  dn_store_close(s);
}

static void contacts_tests(void)
{
  RUN(vcard_read_write);
  RUN(people_store);
  RUN(people_scan_sent);
}
