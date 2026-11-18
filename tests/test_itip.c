/* test_itip.c - invitations in mail: found, answered through compose, applied to the calendar.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "../core/itip.h"

static char *invite_mail(const char *ics, const char *method, size_t *n)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_buf_printf(&b, "From: Ada Lovelace <ada@example.org>\r\nTo: bob@example.com\r\nSubject: Budget review\r\nDate: Wed, 18 Nov 2026 10:00:00 +0100\r\n"
                "MIME-Version: 1.0\r\nContent-Type: multipart/alternative; boundary=\"b\"\r\n\r\n--b\r\nContent-Type: text/plain\r\n\r\nPlease come.\r\n"
                "--b\r\nContent-Type: text/calendar; charset=utf-8; method=%s\r\nContent-Transfer-Encoding: base64\r\n\r\n", method);
  dn_base64_encode(ics, strlen(ics), 76, "\r\n", &b);
  dn_buf_adds(&b, "\r\n--b--\r\n");
  *n = b.n;
  return dn_buf_take(&b);
}

TEST(itip_flow)
{
  DnStore *s;
  DnCalSet set;
  DnCal *cal;
  DnInvite inv;
  DnCompose c;
  DnBuf out;
  size_t n;
  char *mail = invite_mail(outlook_invite, "REQUEST", &n);
  const char *me[2];
  int what;
  me[0] = "bob@work.example.net";
  me[1] = "Bob@Example.com";
  CHECK_INT(dn_invite_read(mail, n, me, 2, &inv), DN_OK);
  CHECK_INT(inv.method, DN_ITIP_REQUEST);
  CHECK(inv.ev && !strcmp(inv.ev->summary, "Budget review"));
  CHECK_INT(inv.me, 0);
  /* into Bob's calendar: tentative until answered */
  CHECK_INT(dn_store_open(pim_fresh("itip1"), &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  cal = dn_cal_default(&set, DN_CAL_EVENTS);
  CHECK_INT(dn_itip_apply(&set, cal, &inv, me, 2, DN_PS_NEEDS_ACTION, NOW, &what), DN_OK);
  CHECK_INT(what, DN_ITIP_ADD);
  CHECK(cal->n == 1 && cal->item[0]->busy == DN_BUSY_TENTATIVE);
  /* accepted: the reply goes to Ada, the calendar has Bob's answer */
  dn_compose_init(&c);
  dn_compose_set(&c.from.addr, "bob@example.com");
  dn_compose_set(&c.from.name, "Bob Smith");
  CHECK_INT(dn_itip_reply_mail(&c, inv.ev, DN_PS_ACCEPTED, "See you there.", NULL, NULL, "Accepted: ", NOW, 60), DN_OK);
  CHECK(c.to.n == 1 && !strcmp(c.to.a[0].addr, "ada@example.org"));
  CHECK_STR(c.subject, "Accepted: Budget review");
  dn_buf_init(&out);
  CHECK_INT(dn_compose_build(&c, 0, &out), DN_OK);
  CHECK(strstr(out.p, "Content-Type: text/calendar; charset=UTF-8; method=REPLY") != NULL);
  /* sent the way any message is: through the Outbox */
  {
    DnAccount *acc = dn_account_add(s, DN_ACC_LOCAL, "Bob", "bob@example.com");
    u32 oid;
    DnFolder *ob = acc ? dn_folder_of_kind(s, acc->id, FK_OUTBOX) : NULL;
    DnBuf raw;
    DnInvite q;
    const char *ada1 = "ada@example.org";
    CHECK(ob != NULL);
    CHECK_INT(dn_itip_send(s, acc->id, &c, &oid), DN_OK);
    dn_buf_init(&raw);
    CHECK_INT(dn_msg_read(s, ob, oid, &raw), DN_OK);
    CHECK_INT(dn_invite_read(raw.p, raw.n, &ada1, 1, &q), DN_OK);
    CHECK(q.method == DN_ITIP_REPLY && q.ev && q.ev->natt == 1);
    dn_invite_free(&q);
    dn_buf_free(&raw);
  }
  {
    DnInvite rep;
    const char *ada[1];
    ada[0] = "ada@example.org";
    CHECK_INT(dn_invite_read(out.p, out.n, ada, 1, &rep), DN_OK);
    CHECK_INT(rep.method, DN_ITIP_REPLY);
    CHECK(rep.ev && rep.ev->natt == 1 && rep.ev->att[0].partstat == DN_PS_ACCEPTED && !strcmp(rep.ev->att[0].addr, "bob@example.com"));
    CHECK(rep.ev && !strcmp(rep.ev->uid, inv.ev->uid) && rep.ev->seq == 2);
    CHECK(rep.ev && rep.ev->extra && strstr(rep.ev->extra, "COMMENT:See you there."));
    CHECK_INT(rep.me, -1);
    /* the organizer's calendar: Ada's own copy gets Bob's answer */
    {
      DnStore *s2;
      DnCalSet set2;
      DnCal *c2;
      DnItem *mine;
      CHECK_INT(dn_store_open(pim_fresh("itip2"), &s2), DN_OK);
      CHECK_INT(dn_cals_open(s2, &set2), DN_OK);
      c2 = dn_cal_default(&set2, DN_CAL_EVENTS);
      mine = dn_item_dup(inv.ev);
      dn_cal_put(&set2, c2, mine, NOW, NULL);
      CHECK_INT(dn_itip_apply(&set2, c2, &rep, ada, 1, DN_PS_NEEDS_ACTION, NOW, &what), DN_OK);
      CHECK_INT(what, DN_ITIP_REPLY);
      CHECK(dn_item_attendee(mine, "bob@example.com")->partstat == DN_PS_ACCEPTED);
      CHECK(dn_item_attendee(mine, "carol@example.net")->partstat == DN_PS_NEEDS_ACTION);
      /* Ada cancels: the mail goes to everyone invited */
      {
        DnCompose cc;
        DnBuf cm;
        DnInvite can;
        dn_compose_init(&cc);
        dn_compose_set(&cc.from.addr, "ada@example.org");
        CHECK_INT(dn_itip_request_mail(&cc, mine, DN_ITIP_CANCEL, "Canceled: ", NULL, NOW, 60), DN_OK);
        CHECK_INT(cc.to.n, 3);
        CHECK(mine->seq == 3 && mine->status == DN_ST_CANCELLED);
        dn_buf_init(&cm);
        CHECK_INT(dn_compose_build(&cc, 0, &cm), DN_OK);
        CHECK_INT(dn_invite_read(cm.p, cm.n, me, 2, &can), DN_OK);
        CHECK_INT(can.method, DN_ITIP_CANCEL);
        /* and in Bob's calendar it is cancelled */
        CHECK_INT(dn_itip_apply(&set, cal, &can, me, 2, DN_PS_NEEDS_ACTION, NOW, &what), DN_OK);
        CHECK_INT(what, DN_ITIP_CANCEL);
        CHECK(cal->n == 1 && cal->item[0]->status == DN_ST_CANCELLED);
        /* the older invitation, sent again, changes nothing now */
        CHECK_INT(dn_itip_apply(&set, cal, &inv, me, 2, DN_PS_ACCEPTED, NOW, &what), DN_OK);
        CHECK_INT(what, DN_ITIP_NONE);
        dn_invite_free(&can);
        dn_buf_free(&cm);
        dn_compose_free(&cc);
      }
      dn_cals_close(&set2);
      dn_store_close(s2);
    }
    dn_invite_free(&rep);
  }
  dn_buf_free(&out);
  dn_compose_free(&c);
  /* Propose New Time: a COUNTER with the new times */
  {
    DnCalTime ns = dn_ct_utc(dn_time_make(2026, 11, 25, 9, 0, 0, 0)), ne = dn_ct_utc(dn_time_make(2026, 11, 25, 10, 0, 0, 0));
    DnBuf ics;
    DnIcal ic;
    dn_buf_init(&ics);
    CHECK_INT(dn_itip_reply(inv.ev, "bob@example.com", "Bob", DN_PS_TENTATIVE, NULL, &ns, &ne, NOW, &ics), DN_OK);
    CHECK_INT(dn_ical_read(ics.p, ics.n, &ic), DN_OK);
    CHECK(ic.method && !strcmp(ic.method, "COUNTER") && ic.n == 1 && dn_ct_time(&ic.item[0]->start, NULL) == dn_time_make(2026, 11, 25, 9, 0, 0, 0));
    CHECK(ic.n == 1 && ic.item[0]->att[0].partstat == DN_PS_TENTATIVE);
    dn_ical_free(&ic);
    dn_buf_free(&ics);
  }
  /* declining a new invitation leaves nothing in the calendar */
  {
    DnInvite again;
    CHECK_INT(dn_invite_read(mail, n, me, 2, &again), DN_OK);
    dn_item_set(&again.ev->uid, "another-uid@example.org");
    CHECK_INT(dn_itip_apply(&set, cal, &again, me, 2, DN_PS_DECLINED, NOW, &what), DN_OK);
    CHECK_INT(cal->n, 1);
    CHECK_INT(dn_itip_apply(&set, cal, &again, me, 2, DN_PS_ACCEPTED, NOW, &what), DN_OK);
    CHECK_INT(what, DN_ITIP_ADD);
    CHECK(cal->n == 2 && cal->item[1]->busy == DN_BUSY_BUSY);   /* accepted: busy, though the invitation says tentative */
    CHECK(dn_item_attendee(cal->item[1], "bob@example.com")->partstat == DN_PS_ACCEPTED);
    /* now declined: removed */
    CHECK_INT(dn_itip_apply(&set, cal, &again, me, 2, DN_PS_DECLINED, NOW, &what), DN_OK);
    CHECK(what == DN_ITIP_CANCEL && cal->n == 1);
    dn_invite_free(&again);
  }
  /* an .ics attachment counts too; a message without one has none */
  {
    DnBuf b;
    static const char plain[] = "Subject: hi\r\n\r\nno calendar\r\n";
    DnInvite x;
    dn_buf_init(&b);
    dn_buf_adds(&b, "Subject: x\r\nContent-Type: multipart/mixed; boundary=m\r\n\r\n--m\r\nContent-Type: text/plain\r\n\r\nhi\r\n--m\r\n"
                "Content-Type: application/octet-stream; name=\"meeting.ICS\"\r\nContent-Disposition: attachment\r\n\r\n");
    dn_buf_adds(&b, "BEGIN:VCALENDAR\r\nMETHOD:PUBLISH\r\nBEGIN:VEVENT\r\nUID:p1\r\nDTSTART:20261201T100000Z\r\nSUMMARY:Talk\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n--m--\r\n");
    CHECK_INT(dn_invite_read(b.p, b.n, me, 2, &x), DN_OK);
    CHECK(x.method == DN_ITIP_PUBLISH && x.ev && !strcmp(x.ev->summary, "Talk"));
    dn_invite_free(&x);
    CHECK_INT(dn_invite_read(plain, sizeof plain - 1, me, 2, &x), DN_ENOTFOUND);
    dn_buf_free(&b);
  }
  dn_invite_free(&inv);
  dn_free(mail);
  dn_cals_close(&set);
  dn_store_close(s);
}

static void itip_tests(void)
{
  RUN(itip_flow);
}
