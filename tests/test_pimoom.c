/* test_pimoom.c - out of memory everywhere in the calendar, contacts and invitations: each
 * allocation fails in turn, and every one must fail cleanly (no crash, no leak: LeakSanitizer
 * checks at the end). SPDX-License-Identifier: GPL-2.0-only */

static void pim_oom_one(void)
{
  DnIcal c;
  DnContact **v;
  int n, i;
  DnBuf b;
  dn_buf_init(&b);
  if (dn_ical_read(outlook_invite, sizeof outlook_invite - 1, &c) == DN_OK) {
    if (dn_ical_write(c.item, c.n, "REQUEST", "x", &b) == DN_OK) {
      DnCalSet set;
      DnCal cal, *cp = &cal;
      DnInstList l;
      DnRRule r;
      memset(&set, 0, sizeof set);
      memset(&cal, 0, sizeof cal);
      cal.kind = DN_CAL_EVENTS;
      cal.visible = 1;
      set.cal = &cp;
      set.ncal = 1;
      set.view = dn_zone_find("Europe/Berlin");
      if (c.n && !dn_rrule_parse("FREQ=WEEKLY;BYDAY=MO,TU;COUNT=20", &r) && !dn_item_set_rrule(c.item[0], &r)) {
        DnItem *d = dn_item_dup(c.item[0]);
        if (d && dn_cal_put(&set, &cal, d, 1, NULL) == DN_OK) {
          if (dn_cal_instances(&set, NULL, 0, 0xFFFFFFFFu, &l) == DN_OK) {
            DnLayout lay;
            long days[42];
            int nd = dn_view_days(DN_VIEW_MONTH, dn_days_from_civil(2026, 12, 1), 1, 0, days);
            if (dn_layout_days(&l, days, 7, set.view, &lay) == DN_OK) dn_layout_free(&lay);
            if (dn_layout_month(&l, days, nd / 7, 3, &lay) == DN_OK) dn_layout_free(&lay);
            dn_insts_free(&l);
          }
          {
            DnReminderList rl;
            DnBusyList fb;
            DnHit *h;
            int nh;
            if (dn_cal_reminders(&set, 0, 0xFFFFFFF0u, &rl) == DN_OK) dn_reminders_free(&rl);
            if (dn_cal_freebusy(&set, 0, 0xFFFFFFF0u, NULL, 0, &fb) == DN_OK) dn_busy_free(&fb);
            if (dn_cal_search(&set, 1, "budget", &h, &nh) == DN_OK) dn_free(h);
          }
        }
        for (i = 0; i < cal.n; i++) dn_item_free(cal.item[i]);
        dn_free(cal.item);
      }
      {
        DnCompose cm;
        dn_compose_init(&cm);
        if (!dn_compose_set(&cm.from.addr, "bob@example.com") && c.n &&
            dn_itip_reply_mail(&cm, c.item[0], DN_PS_ACCEPTED, "ok", NULL, NULL, "Accepted: ", 1, 0) == DN_OK) {
          DnBuf mb;
          DnInvite inv;
          const char *me = "ada@example.org";
          dn_buf_init(&mb);
          if (dn_compose_build(&cm, 0, &mb) == DN_OK && dn_invite_read(mb.p, mb.n, &me, 1, &inv) == DN_OK) dn_invite_free(&inv);
          dn_buf_free(&mb);
        }
        dn_compose_free(&cm);
      }
    }
    dn_ical_free(&c);
  }
  dn_buf_clear(&b);
  if (dn_vcard_read(vcards, sizeof vcards - 1, &v, &n) == DN_OK) {
    for (i = 0; i < n; i++) {
      DnContact *d = dn_contact_dup(v[i]);
      dn_vcard_write(v[i], 4, &b);
      dn_contact_free(d);
      dn_contact_free(v[i]);
    }
    dn_free(v);
  }
  dn_buf_free(&b);
}

TEST(pim_out_of_memory)
{
  long k, total;
  dn_alloc_fail_after(-1);
  total = dn_alloc_count();
  pim_oom_one();
  total = dn_alloc_count() - total;
  CHECK(total > 200);
  printf("   (pim oom: %ld allocations a pass)\n", total);
  for (k = 0; k < total + 5; k++) {
    dn_alloc_fail_after(k);
    pim_oom_one();
  }
  dn_alloc_fail_after(-1);
  /* the people and calendars in the store */
  {
    DnStore *s;
    long before = dn_alloc_count();
    int clean = 1;
    if (dn_store_open(pim_fresh("pim_oom"), &s) == DN_OK) {
      DnPeople p;
      DnCalSet set;
      if (dn_people_open(s, &p) == DN_OK) { dn_book_import(&p, dn_book_default(&p), vcards, sizeof vcards - 1, 1, NULL, NULL); dn_people_close(&p); }
      if (dn_cals_open(s, &set) == DN_OK) { dn_cal_import(&set, dn_cal_default(&set, DN_CAL_EVENTS), outlook_invite, sizeof outlook_invite - 1, 1, NULL, NULL); dn_cals_close(&set); }
      dn_store_close(s);
    }
    total = dn_alloc_count() - before;
    printf("   (pim oom, store: %ld allocations)\n", total);
    for (k = 0; k < total + 5; k += 3) {
      DnPeople p;
      DnCalSet set;
      if (dn_store_open(pim_dir, &s) != DN_OK) { clean = 0; break; }
      dn_alloc_fail_after(k);
      if (dn_people_open(s, &p) == DN_OK) {
        DnSuggestList sl;
        if (dn_people_complete(&p, "a", 5, 1, &sl) == DN_OK) dn_suggest_free(&sl);
        dn_people_close(&p);
      }
      if (dn_cals_open(s, &set) == DN_OK) dn_cals_close(&set);
      dn_alloc_fail_after(-1);
      dn_store_close(s);
    }
    CHECK(clean);
  }
}

static void pimoom_tests(void)
{
  RUN(pim_out_of_memory);
}
