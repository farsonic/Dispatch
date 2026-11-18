/* test_ical.c - content lines, iCalendar items read and written, time zones a file defines.
 * SPDX-License-Identifier: GPL-2.0-only */

static const char outlook_invite[] =
  "BEGIN:VCALENDAR\r\n"
  "METHOD:REQUEST\r\n"
  "PRODID:Microsoft Exchange Server 2010\r\n"
  "VERSION:2.0\r\n"
  "BEGIN:VTIMEZONE\r\n"
  "TZID:W. Europe Standard Time\r\n"
  "BEGIN:STANDARD\r\n"
  "DTSTART:16010101T030000\r\n"
  "TZOFFSETFROM:+0200\r\n"
  "TZOFFSETTO:+0100\r\n"
  "RRULE:FREQ=YEARLY;INTERVAL=1;BYDAY=-1SU;BYMONTH=10\r\n"
  "END:STANDARD\r\n"
  "BEGIN:DAYLIGHT\r\n"
  "DTSTART:16010101T020000\r\n"
  "TZOFFSETFROM:+0100\r\n"
  "TZOFFSETTO:+0200\r\n"
  "RRULE:FREQ=YEARLY;INTERVAL=1;BYDAY=-1SU;BYMONTH=3\r\n"
  "END:DAYLIGHT\r\n"
  "END:VTIMEZONE\r\n"
  "BEGIN:VEVENT\r\n"
  "ORGANIZER;CN=Ada Lovelace:mailto:ada@example.org\r\n"
  "ATTENDEE;ROLE=REQ-PARTICIPANT;PARTSTAT=NEEDS-ACTION;RSVP=TRUE;CN=Bob Smith:\r\n"
  " mailto:bob@example.com\r\n"
  "ATTENDEE;ROLE=OPT-PARTICIPANT;PARTSTAT=NEEDS-ACTION;RSVP=TRUE;CN=\"Carol, the \r\n"
  " Second\":mailto:carol@example.net\r\n"
  "ATTENDEE;CUTYPE=RESOURCE;ROLE=NON-PARTICIPANT;CN=Room 4:mailto:room4@example.org\r\n"
  "DESCRIPTION;LANGUAGE=en-US:Agenda:\\n1. Budget\\, again\\n2. Plans\\; more\\n\r\n"
  "UID:040000008200E00074C5B7101A82E00800000000A0B1C2D3E4F5@example.org\r\n"
  "SUMMARY;LANGUAGE=en-US:Budget review\r\n"
  "DTSTART;TZID=W. Europe Standard Time:20261124T100000\r\n"
  "DTEND;TZID=W. Europe Standard Time:20261124T113000\r\n"
  "CLASS:PUBLIC\r\n"
  "PRIORITY:5\r\n"
  "DTSTAMP:20261118T090000Z\r\n"
  "TRANSP:OPAQUE\r\n"
  "STATUS:CONFIRMED\r\n"
  "SEQUENCE:2\r\n"
  "LOCATION;LANGUAGE=en-US:Room 4\r\n"
  "X-MICROSOFT-CDO-APPT-SEQUENCE:2\r\n"
  "X-MICROSOFT-CDO-BUSYSTATUS:TENTATIVE\r\n"
  "X-MICROSOFT-CDO-INTENDEDSTATUS:BUSY\r\n"
  "X-MICROSOFT-DISALLOW-COUNTER:FALSE\r\n"
  "BEGIN:VALARM\r\n"
  "DESCRIPTION:REMINDER\r\n"
  "TRIGGER;RELATED=START:-PT15M\r\n"
  "ACTION:DISPLAY\r\n"
  "END:VALARM\r\n"
  "END:VEVENT\r\n"
  "END:VCALENDAR\r\n";

TEST(ical_lines)
{
  static const char t[] =
    "BEGIN:VCARD\nVERSION:2.1\nitem1.EMAIL;type=INTERNET;type=pref:a@example.org\n"
    "TEL;WORK;VOICE:+1 555 0100\nNOTE;ENCODING=QUOTED-PRINTABLE;CHARSET=ISO-8859-1:Gr=FC=DFe=0D=0A=\nzweite Zeile\n"
    "X-CARET;X-P=\"a^'b^nc^^\":v\nX-Q;X-L=\"x:y;z\",plain:val:with:colons\nbad line without colon\n"
    "N;LANGUAGE=de:L\xe4nge;Ada\nEND:VCARD\n"
    "BEGIN:VCALENDAR\r\nX-A:1\r\nBEGIN:VEVENT\r\nX-B:2\r\nEND:VCALENDAR\r\nX-C:3\r\nEND:NOTHING\r\n";
  DnIcComp *root;
  const DnIcProp *p;
  const DnIcComp *c;
  char *s;
  char **parts;
  int n;
  CHECK_INT(dn_ic_parse(t, sizeof t - 1, &root), DN_OK);
  CHECK_INT(root->nsub, 2);
  c = root->sub[0];
  CHECK_STR(c->name, "VCARD");
  p = dn_ic_prop(c, "EMAIL", 0);
  CHECK(p != NULL);
  if (p) {
    CHECK_STR(p->group, "item1");
    CHECK(dn_ic_param_has(p, "TYPE", "pref"));
    CHECK(dn_ic_param_has(p, "TYPE", "internet"));
    CHECK(!dn_ic_param_has(p, "TYPE", "home"));
  }
  p = dn_ic_prop(c, "TEL", 0);
  CHECK(p && dn_ic_param_has(p, "TYPE", "WORK") && dn_ic_param_has(p, "TYPE", "VOICE"));
  p = dn_ic_prop(c, "NOTE", 0);
  CHECK(p != NULL);
  if (p) CHECK_STR(p->value, "Gr\303\274\303\237e\r\nzweite Zeile");
  p = dn_ic_prop(c, "X-CARET", 0);
  CHECK(p && !strcmp(dn_ic_param(p, "X-P"), "a\"b\nc^"));
  p = dn_ic_prop(c, "X-Q", 0);
  CHECK(p && !strcmp(dn_ic_param(p, "X-L"), "x:y;z,plain") && !strcmp(p->value, "val:with:colons"));
  p = dn_ic_prop(c, "N", 0);
  CHECK(p && !strcmp(p->value, "L\303\244nge;Ada"));     /* Latin-1 made UTF-8 */
  /* VEVENT never ended: END:VCALENDAR closes it too; END:NOTHING is ignored */
  c = root->sub[1];
  CHECK_INT(c->nsub, 1);
  CHECK(dn_ic_prop(root, "X-C", 0) != NULL);
  dn_ic_free(root);

  s = dn_ic_text("a\\nb\\,c\\;d\\\\e\\N");
  CHECK_STR(s, "a\nb,c;d\\e\n");
  dn_free(s);
  CHECK_INT(dn_ic_split("Lovelace;Ada;;Lady\\;x;", ';', &parts, &n), DN_OK);
  CHECK_INT(n, 5);
  if (n == 5) { CHECK_STR(parts[0], "Lovelace"); CHECK_STR(parts[2], ""); CHECK_STR(parts[3], "Lady;x"); CHECK_STR(parts[4], ""); }
  dn_ic_strings_free(parts, n);
  {
    DnBuf b;
    char longv[300];
    int i;
    const char *q, *e;
    dn_buf_init(&b);
    for (i = 0; i < 100; i++) { longv[2 * i] = '\303'; longv[2 * i + 1] = '\251'; }
    longv[200] = 0;
    dn_ic_put_text(&b, "SUMMARY", longv);
    /* every physical line at most 75 octets, none cut inside a character */
    for (q = b.p; *q; q = e + 2) {
      e = strstr(q, "\r\n");
      CHECK(e && e - q <= 75);
      if (!e) break;
      CHECK(((u8)e[-1] & 0xC0) != 0xC0);
    }
    CHECK_INT(dn_ic_parse(b.p, b.n, &root), DN_OK);
    CHECK(root->nprop == 1 && !strcmp(root->prop[0].value, longv));
    dn_ic_free(root);
    dn_buf_clear(&b);
    dn_ic_put_text(&b, "X", "a,b;c\\d\ne");
    CHECK_STR(dn_buf_str(&b), "X:a\\,b\\;c\\\\d\\ne\r\n");
    dn_buf_free(&b);
  }
  {
    long d;
    char b[32];
    CHECK_INT(dn_ic_duration("-PT15M", &d), DN_OK); CHECK_INT(d, -900);
    CHECK_INT(dn_ic_duration("P1DT2H3M4S", &d), DN_OK); CHECK_INT(d, 93784);
    CHECK_INT(dn_ic_duration("P2W", &d), DN_OK); CHECK_INT(d, 1209600);
    CHECK_INT(dn_ic_duration("PT", &d), DN_EFORMAT);
    CHECK_INT(dn_ic_duration("P1H", &d), DN_EFORMAT);
    CHECK_INT(dn_ic_duration("15M", &d), DN_EFORMAT);
    dn_ic_duration_format(-900, b); CHECK_STR(b, "-PT15M");
    dn_ic_duration_format(93784, b); CHECK_STR(b, "P1DT2H3M4S");
    dn_ic_duration_format(86400, b); CHECK_STR(b, "P1D");
    dn_ic_duration_format(0, b); CHECK_STR(b, "PT0S");
    dn_ic_duration_format(1209600, b); CHECK_STR(b, "P2W");
  }
}

TEST(ical_outlook_invitation)
{
  DnIcal c;
  DnItem *e;
  DnBuf out;
  CHECK_INT(dn_ical_read(outlook_invite, sizeof outlook_invite - 1, &c), DN_OK);
  CHECK_STR(c.method, "REQUEST");
  CHECK_INT(c.n, 1);
  if (c.n != 1) { dn_ical_free(&c); return; }
  e = c.item[0];
  CHECK_INT(e->kind, DN_ITEM_EVENT);
  CHECK_STR(e->summary, "Budget review");
  CHECK_STR(e->location, "Room 4");
  CHECK_STR(e->description, "Agenda:\n1. Budget, again\n2. Plans; more\n");
  CHECK_INT(e->start.kind, DN_CT_ZONED);
  /* the file's zone has Berlin's rules, so it is Berlin */
  CHECK(e->start.zone == dn_zone_find("Europe/Berlin"));
  CHECK_INT(dn_ct_time(&e->start, NULL), dn_time_make(2026, 11, 24, 9, 0, 0, 0));
  CHECK_INT(dn_ct_time(&e->end, NULL), dn_time_make(2026, 11, 24, 10, 30, 0, 0));
  CHECK_INT(e->seq, 2);
  CHECK_INT(e->status, DN_ST_CONFIRMED);
  CHECK_INT(e->busy, DN_BUSY_TENTATIVE);
  CHECK_INT(e->priority, 5);
  CHECK_INT(dn_item_importance(e), DN_IMP_NORMAL);
  CHECK_STR(e->org_addr, "ada@example.org");
  CHECK_STR(e->org_name, "Ada Lovelace");
  CHECK_INT(e->natt, 3);
  if (e->natt == 3) {
    CHECK_STR(e->att[0].addr, "bob@example.com");
    CHECK_STR(e->att[0].name, "Bob Smith");
    CHECK(e->att[0].rsvp && e->att[0].role == DN_ROLE_REQ && e->att[0].partstat == DN_PS_NEEDS_ACTION);
    CHECK_STR(e->att[1].name, "Carol, the Second");
    CHECK_INT(e->att[1].role, DN_ROLE_OPT);
    CHECK(e->att[2].resource && e->att[2].role == DN_ROLE_NON);
  }
  CHECK(dn_item_attendee(e, "BOB@example.com") == &e->att[0]);
  CHECK_INT(e->nalarm, 1);
  if (e->nalarm) CHECK_INT(e->alarm[0].offset, -900);
  CHECK(e->extra && strstr(e->extra, "X-MICROSOFT-CDO-INTENDEDSTATUS:BUSY") && strstr(e->extra, "X-MICROSOFT-DISALLOW-COUNTER"));
  /* written again and read back: the same */
  dn_buf_init(&out);
  CHECK_INT(dn_ical_write(c.item, c.n, "REQUEST", NULL, &out), DN_OK);
  CHECK(strstr(out.p, "TZID:Europe/Berlin\r\n") != NULL);
  CHECK(strstr(out.p, "DTSTART;TZID=Europe/Berlin:20261124T100000\r\n") != NULL);
  CHECK(strstr(out.p, "ATTENDEE;CN=\"Carol, the Second\";ROLE=OPT-PARTICIPANT;") != NULL);
  CHECK(strstr(out.p, "X-MICROSOFT-CDO-INTENDEDSTATUS:BUSY\r\n") != NULL);
  CHECK(strstr(out.p, "TRIGGER:-PT15M\r\n") != NULL);
  {
    DnIcal d;
    CHECK_INT(dn_ical_read(out.p, out.n, &d), DN_OK);
    CHECK_INT(d.n, 1);
    if (d.n == 1) {
      CHECK_STR(d.item[0]->description, e->description);
      CHECK_INT(dn_ct_time(&d.item[0]->start, NULL), dn_ct_time(&e->start, NULL));
      CHECK_INT(d.item[0]->natt, 3);
      CHECK_INT(d.item[0]->busy, DN_BUSY_TENTATIVE);
      CHECK_STR(d.item[0]->uid, e->uid);
    }
    dn_ical_free(&d);
  }
  dn_buf_free(&out);
  dn_ical_free(&c);
}

TEST(ical_kinds)
{
  static const char t[] =
    "BEGIN:VCALENDAR\nVERSION:2.0\nX-WR-CALNAME:Home\n"
    /* all day, two days, Google style */
    "BEGIN:VEVENT\nUID:a1\nDTSTART;VALUE=DATE:20261224\nDTEND;VALUE=DATE:20261226\nSUMMARY:Holidays\nCATEGORIES:Family,Holiday\nCATEGORIES:Red\nEND:VEVENT\n"
    /* floating, with a DURATION */
    "BEGIN:VEVENT\nUID:a2\nDTSTART:20261120T070000\nDURATION:PT45M\nSUMMARY:Run\nCLASS:PRIVATE\nTRANSP:TRANSPARENT\nEND:VEVENT\n"
    /* a zone nobody defined: the built-in one */
    "BEGIN:VEVENT\nUID:a3\nDTSTART;TZID=America/New_York:20261120T090000\nDTEND;TZID=America/New_York:20261120T100000\n"
    "RRULE:FREQ=WEEKLY;BYDAY=FR;UNTIL=20261231T235959Z\nEXDATE;TZID=America/New_York:20261127T090000,20261204T090000\n"
    "RDATE;TZID=America/New_York:20261201T090000\nSUMMARY:Standup\nEND:VEVENT\n"
    /* an exception to a3 */
    "BEGIN:VEVENT\nUID:a3\nRECURRENCE-ID;TZID=America/New_York:20261211T090000\nDTSTART;TZID=America/New_York:20261211T110000\n"
    "DTEND;TZID=America/New_York:20261211T120000\nSUMMARY:Standup (later)\nEND:VEVENT\n"
    /* a zone nobody knows: floating */
    "BEGIN:VEVENT\nUID:a4\nDTSTART;TZID=Somewhere/Else:20261120T090000\nSUMMARY:?\nEND:VEVENT\n"
    "BEGIN:VTODO\nUID:t1\nDTSTART;VALUE=DATE:20261118\nDUE;VALUE=DATE:20261120\nSUMMARY:Send report\nPRIORITY:1\n"
    "STATUS:IN-PROCESS\nPERCENT-COMPLETE:40\nX-DISPATCH-MESSAGE:mid:<abc@example.org>\nBEGIN:VALARM\nACTION:DISPLAY\n"
    "TRIGGER;VALUE=DATE-TIME:20261119T080000Z\nDESCRIPTION:Report!\nEND:VALARM\nEND:VTODO\n"
    "BEGIN:VJOURNAL\nUID:j1\nDTSTART:20261118T120000Z\nSUMMARY:Call with Bob\nDESCRIPTION:Talked.\nX-DISPATCH-ACTIVITY:Phone call\nEND:VJOURNAL\n"
    "BEGIN:VFREEBUSY\nUID:f1\nDTSTART:20261118T000000Z\nDTEND:20261119T000000Z\n"
    "FREEBUSY;FBTYPE=BUSY:20261118T090000Z/20261118T100000Z,20261118T130000Z/PT30M\nFREEBUSY;FBTYPE=BUSY-TENTATIVE:20261118T150000Z/PT1H\nEND:VFREEBUSY\n"
    "BEGIN:VEVENT\nSUMMARY:no start\nEND:VEVENT\n"
    "BEGIN:X-THING\nX:1\nEND:X-THING\n"
    "END:VCALENDAR\n";
  DnIcal c;
  DnItem *e;
  DnBuf out;
  CHECK_INT(dn_ical_read(t, sizeof t - 1, &c), DN_OK);
  CHECK_STR(c.name, "Home");
  CHECK_INT(c.n, 9);
  CHECK_INT(c.skipped, 1);
  if (c.n != 9) { dn_ical_free(&c); return; }
  e = c.item[0];
  CHECK(dn_item_all_day(e));
  CHECK_INT(e->end.w.day - e->start.w.day, 2);
  CHECK_INT(e->ncat, 3);
  CHECK(dn_item_has_cat(e, "holiday") && dn_item_has_cat(e, "Red"));
  e = c.item[1];
  CHECK_INT(e->start.kind, DN_CT_FLOAT);
  CHECK_INT(dn_wall_diff(e->end.w, e->start.w), 45 * 60);
  CHECK_INT(e->cls, DN_CLASS_PRIVATE);
  CHECK_INT(e->busy, DN_BUSY_FREE);
  /* floating: 07:00 wherever it is looked at */
  CHECK_INT(dn_ct_time(&e->start, dn_zone_find("Asia/Tokyo")), dn_time_make(2026, 11, 20, 7, 0, 0, 9 * 60));
  e = c.item[2];
  CHECK(e->start.zone == dn_zone_find("America/New_York"));
  CHECK(e->rrule && e->rrule->freq == DN_FREQ_WEEKLY && e->rrule->until_utc);
  CHECK_INT(e->nexdate, 2);
  CHECK_INT(e->nrdate, 1);
  e = c.item[3];
  CHECK_INT(e->rid.kind, DN_CT_ZONED);
  CHECK_STR(e->uid, "a3");
  e = c.item[4];
  CHECK_INT(e->start.kind, DN_CT_FLOAT);
  e = c.item[5];
  CHECK_INT(e->kind, DN_ITEM_TODO);
  CHECK_INT(e->end.w.day, dn_days_from_civil(2026, 11, 20));
  CHECK_INT(dn_item_importance(e), DN_IMP_HIGH);
  CHECK_INT(e->status, DN_ST_IN_PROCESS);
  CHECK_INT(e->percent, 40);
  CHECK_STR(e->msgid, "abc@example.org");
  CHECK(e->nalarm == 1 && e->alarm[0].at == dn_time_make(2026, 11, 19, 8, 0, 0, 0));
  e = c.item[6];
  CHECK_INT(e->kind, DN_ITEM_JOURNAL);
  CHECK_STR(e->activity, "Phone call");
  e = c.item[7];
  CHECK_INT(e->kind, DN_ITEM_FREEBUSY);
  CHECK_INT(e->nfb, 3);
  if (e->nfb == 3) {
    CHECK_INT(e->fb[1].end - e->fb[1].start, 1800);
    CHECK_INT(e->fb[2].type, DN_BUSY_TENTATIVE);
  }
  e = c.item[8];
  CHECK_STR(e->summary, "no start");
  /* round trip of the lot */
  dn_buf_init(&out);
  CHECK_INT(dn_ical_write(c.item, c.n, NULL, "Home", &out), DN_OK);
  CHECK(strstr(out.p, "DTSTART;VALUE=DATE:20261224\r\n") && strstr(out.p, "CATEGORIES:Family,Holiday,Red\r\n"));
  CHECK(strstr(out.p, "RRULE:FREQ=WEEKLY;UNTIL=20261231T235959Z;BYDAY=FR\r\n") != NULL);
  CHECK(strstr(out.p, "EXDATE;TZID=America/New_York:20261204T090000\r\n") != NULL);
  CHECK(strstr(out.p, "X-DISPATCH-MESSAGE:mid:abc@example.org\r\n") != NULL);
  CHECK(strstr(out.p, "FREEBUSY;FBTYPE=BUSY:20261118T130000Z/20261118T133000Z\r\n") != NULL);
  CHECK(strstr(out.p, "TRIGGER;VALUE=DATE-TIME:20261119T080000Z\r\n") != NULL);
  {
    DnIcal d;
    int i, same = 1;
    CHECK_INT(dn_ical_read(out.p, out.n, &d), DN_OK);
    CHECK_INT(d.n, c.n);
    for (i = 0; i < d.n && i < c.n; i++) {
      DnItem *a = c.item[i], *b = d.item[i];
      if (a->kind != b->kind || dn_ct_time(&a->start, NULL) != dn_ct_time(&b->start, NULL) || dn_ct_time(&a->end, NULL) != dn_ct_time(&b->end, NULL)
          || a->start.kind != b->start.kind || a->nexdate != b->nexdate || a->ncat != b->ncat || a->nfb != b->nfb || (!a->rrule) != (!b->rrule)) { same = 0; printf("   item %d differs\n", i); }
    }
    CHECK(same);
    dn_ical_free(&d);
  }
  dn_buf_free(&out);
  /* a copy is a deep one */
  {
    DnItem *d = dn_item_dup(c.item[2]);
    CHECK(d && d->summary != c.item[2]->summary && !strcmp(d->summary, "Standup") && d->rrule != c.item[2]->rrule && d->nexdate == 2);
    dn_item_free(d);
  }
  dn_ical_free(&c);
}

TEST(ical_zones)
{
  /* a zone a file defines its own way: kept as defined (and written back with its name) */
  static const char t[] =
    "BEGIN:VCALENDAR\nBEGIN:VTIMEZONE\nTZID:Custom Zone\nBEGIN:STANDARD\nDTSTART:20000101T000000\nTZOFFSETFROM:+0330\nTZOFFSETTO:+0330\nEND:STANDARD\nEND:VTIMEZONE\n"
    "BEGIN:VTIMEZONE\nTZID:Old US\nBEGIN:DAYLIGHT\nDTSTART:19870405T020000\nTZOFFSETFROM:-0500\nTZOFFSETTO:-0400\nRRULE:FREQ=YEARLY;BYMONTH=4;BYDAY=1SU;UNTIL=20060402T070000Z\nEND:DAYLIGHT\n"
    "BEGIN:STANDARD\nDTSTART:19671029T020000\nTZOFFSETFROM:-0400\nTZOFFSETTO:-0500\nRRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU;UNTIL=20061029T060000Z\nEND:STANDARD\n"
    "BEGIN:DAYLIGHT\nDTSTART:20070311T020000\nTZOFFSETFROM:-0500\nTZOFFSETTO:-0400\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\nEND:DAYLIGHT\n"
    "BEGIN:STANDARD\nDTSTART:20071104T020000\nTZOFFSETFROM:-0400\nTZOFFSETTO:-0500\nRRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=1SU\nEND:STANDARD\nEND:VTIMEZONE\n"
    "BEGIN:VTIMEZONE\nTZID:Europe/Dublin\nBEGIN:STANDARD\nDTSTART:19701025T020000\nTZOFFSETFROM:+0100\nTZOFFSETTO:+0000\nRRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU\nEND:STANDARD\n"
    "BEGIN:DAYLIGHT\nDTSTART:19700329T010000\nTZOFFSETFROM:+0000\nTZOFFSETTO:+0100\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU\nEND:DAYLIGHT\nEND:VTIMEZONE\n"
    "BEGIN:VEVENT\nUID:z1\nDTSTART;TZID=Custom Zone:20261120T090000\nSUMMARY:a\nEND:VEVENT\n"
    "BEGIN:VEVENT\nUID:z2\nDTSTART;TZID=Old US:20260710T090000\nSUMMARY:b\nEND:VEVENT\n"
    "BEGIN:VEVENT\nUID:z3\nDTSTART;TZID=Europe/Dublin:20260710T090000\nSUMMARY:c\nEND:VEVENT\n"
    "END:VCALENDAR\n";
  DnIcal c;
  DnBuf out;
  CHECK_INT(dn_ical_read(t, sizeof t - 1, &c), DN_OK);
  CHECK_INT(c.n, 3);
  if (c.n != 3) { dn_ical_free(&c); return; }
  CHECK(c.item[0]->start.zone && !strcmp(c.item[0]->start.zone->name, "Custom Zone") && c.item[0]->start.zone->std == 210);
  CHECK_INT(dn_ct_time(&c.item[0]->start, NULL), dn_time_make(2026, 11, 20, 5, 30, 0, 0));
  /* the latest rules (2007 on) are taken: it is New York's, so it's New York's zone under its own name */
  CHECK(c.item[1]->start.zone && c.item[1]->start.zone->std == -300 && c.item[1]->start.zone->dst == -240 && c.item[1]->start.zone->to_dst.month == 3);
  CHECK_INT(dn_ct_time(&c.item[1]->start, NULL), dn_time_make(2026, 7, 10, 13, 0, 0, 0));
  CHECK(c.item[2]->start.zone == dn_zone_find("Europe/Dublin"));
  CHECK_INT(dn_ct_time(&c.item[2]->start, NULL), dn_time_make(2026, 7, 10, 8, 0, 0, 0));
  dn_buf_init(&out);
  dn_ical_write(c.item, c.n, NULL, NULL, &out);
  CHECK(strstr(out.p, "TZID:Custom Zone\r\nBEGIN:STANDARD\r\nDTSTART:19700101T000000\r\nTZOFFSETFROM:+0330\r\nTZOFFSETTO:+0330\r\n") != NULL);
  CHECK(strstr(out.p, "RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\r\n") != NULL);
  {
    DnIcal d;
    CHECK_INT(dn_ical_read(out.p, out.n, &d), DN_OK);
    CHECK(d.n == 3 && dn_ct_time(&d.item[0]->start, NULL) == dn_ct_time(&c.item[0]->start, NULL) && dn_ct_time(&d.item[1]->start, NULL) == dn_ct_time(&c.item[1]->start, NULL));
    dn_ical_free(&d);
  }
  dn_buf_free(&out);
  dn_ical_free(&c);
}

TEST(ical_hostile)
{
  DnBuf b;
  DnIcal c;
  int i;
  dn_buf_init(&b);
  /* nesting far too deep, and a bare VEVENT outside any VCALENDAR */
  for (i = 0; i < 50; i++) dn_buf_adds(&b, "BEGIN:VCALENDAR\n");
  dn_buf_adds(&b, "BEGIN:VEVENT\nUID:x\nDTSTART:20261118T100000Z\nEND:VEVENT\n");
  CHECK_INT(dn_ical_read(b.p, b.n, &c), DN_OK);
  dn_ical_free(&c);
  dn_buf_clear(&b);
  dn_buf_adds(&b, "BEGIN:VEVENT\nUID:bare\nDTSTART:20261118T100000Z\nDTEND:20261118T090000Z\nRRULE:FREQ=SECONDLY;BYMONTH=2;BYMONTHDAY=30\nATTENDEE:\nORGANIZER\n");
  for (i = 0; i < 3000; i++) dn_buf_adds(&b, "EXDATE:20261118T100000Z,junk,20261118\n");
  dn_buf_adds(&b, "TRIGGER:x\nSEQUENCE:-5\nPRIORITY:99\nPERCENT-COMPLETE:500\nEND:VEVENT\n");
  CHECK_INT(dn_ical_read(b.p, b.n, &c), DN_OK);
  CHECK_INT(c.n, 1);
  if (c.n) {
    CHECK_INT(c.item[0]->nexdate, 2000);
    CHECK_INT(c.item[0]->seq, 0);
    CHECK_INT(c.item[0]->priority, 0);
    CHECK_INT(c.item[0]->percent, 100);
    /* an end before the start is the start */
    CHECK(dn_ct_time(&c.item[0]->end, NULL) == dn_ct_time(&c.item[0]->start, NULL));
  }
  dn_ical_free(&c);
  /* only junk */
  CHECK_INT(dn_ical_read("\0\0\0:::;;;\n\n", 11, &c), DN_OK);
  CHECK_INT(c.n, 0);
  dn_ical_free(&c);
  CHECK_INT(dn_ical_read("", 0, &c), DN_OK);
  dn_ical_free(&c);
  dn_buf_free(&b);
}

static void ical_tests(void)
{
  RUN(ical_lines);
  RUN(ical_outlook_invitation);
  RUN(ical_kinds);
  RUN(ical_zones);
  RUN(ical_hostile);
}
