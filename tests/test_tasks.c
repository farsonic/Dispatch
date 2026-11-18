/* test_tasks.c - to-dos (Follow Up dates, completing recurring ones, groups, filters, status
 * reports, flagged messages), notes and the journal. SPDX-License-Identifier: GPL-2.0-only */
#include "../core/tasks.h"

TEST(tasks_basics)
{
  DnStore *s;
  DnCalSet set;
  DnCal *tl;
  DnItem *t, *u, *w, *done;
  DnHit *h;
  int n;
  DnRRule r;
  DnBuf rep;
  long today = dn_days_from_civil(2026, 11, 18);     /* a Wednesday */
  CHECK_INT(dn_store_open(pim_fresh("tasks1"), &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  set.view = dn_zone_find("Europe/Berlin");
  tl = dn_cal_default(&set, DN_CAL_TASKS);
  t = dn_task_new(&set, NULL, "Write report", NOW);
  CHECK(t && tl->n == 1 && t->status == DN_ST_NEEDS_ACTION);
  /* Follow Up: Today, Tomorrow, This Week (due Friday, start Friday as today + 2), Next Week, No Date */
  dn_task_follow_up(&set, tl, t, DN_FOLLOW_TODAY, 0, 0, NOW, 1, 0);
  CHECK(t->start.w.day == today && t->end.w.day == today && t->end.kind == DN_CT_DATE);
  dn_task_follow_up(&set, tl, t, DN_FOLLOW_TOMORROW, 0, 0, NOW, 1, 0);
  CHECK(t->end.w.day == today + 1);
  dn_task_follow_up(&set, tl, t, DN_FOLLOW_THIS_WEEK, 0, 0, NOW, 1, 0);
  CHECK(t->end.w.day == today + 2 && t->start.w.day == today + 2);
  dn_task_follow_up(&set, tl, t, DN_FOLLOW_NEXT_WEEK, 0, 0, NOW, 1, 0);
  CHECK(t->start.w.day == today + 5 && t->end.w.day == today + 9);
  dn_task_follow_up(&set, tl, t, DN_FOLLOW_NO_DATE, 0, 0, NOW, 1, 0);
  CHECK(t->start.kind == DN_CT_NONE && t->end.kind == DN_CT_NONE);
  dn_task_follow_up(&set, tl, t, DN_FOLLOW_CUSTOM, today - 3, today - 1, NOW, 1, 0);
  CHECK_INT(dn_task_group(t, NOW, set.view, 1), DN_TG_OVERDUE);
  CHECK_STR(dn_task_group_label(DN_TG_OVERDUE), "Overdue");
  CHECK_INT(dn_task_due(t, set.view), dn_time_make(2026, 11, 17, 23, 59, 59, 60));
  u = dn_task_new(&set, NULL, "Buy milk", NOW);
  dn_item_set_importance(u, DN_IMP_HIGH);
  dn_task_follow_up(&set, tl, u, DN_FOLLOW_TODAY, 0, 0, NOW, 1, 0);
  w = dn_task_new(&set, NULL, "Someday", NOW);
  CHECK_INT(dn_task_group(w, NOW, set.view, 1), DN_TG_NODATE);
  CHECK_INT(dn_task_group(u, NOW, set.view, 1), DN_TG_TODAY);
  /* filters and order */
  CHECK_INT(dn_tasks_list(&set, NULL, DN_TF_ACTIVE, NOW, &h, &n), DN_OK);
  CHECK(n == 3 && h[0].item == t && h[1].item == u && h[2].item == w);
  dn_free(h);
  CHECK_INT(dn_tasks_list(&set, NULL, DN_TF_TODAY, NOW, &h, &n), DN_OK);
  CHECK_INT(n, 2);
  dn_free(h);
  CHECK_INT(dn_tasks_list(&set, NULL, DN_TF_HIGH, NOW, &h, &n), DN_OK);
  CHECK(n == 1 && h[0].item == u);
  dn_free(h);
  CHECK_INT(dn_tasks_list(&set, NULL, DN_TF_NODATE, NOW, &h, &n), DN_OK);
  CHECK(n == 1 && h[0].item == w);
  dn_free(h);
  /* complete and reopen */
  CHECK_INT(dn_task_complete(&set, tl, u, NOW, &done), DN_OK);
  CHECK(done == NULL && dn_task_done(u) && u->percent == 100 && u->completed == NOW);
  CHECK_INT(dn_task_group(u, NOW, set.view, 1), DN_TG_COMPLETED);
  CHECK_INT(dn_tasks_list(&set, NULL, DN_TF_COMPLETED, NOW, &h, &n), DN_OK);
  CHECK(n == 1 && h[0].item == u);
  dn_free(h);
  dn_buf_init(&rep);
  CHECK_INT(dn_task_status_report(u, set.view, &rep), DN_OK);
  CHECK(strstr(rep.p, "Subject: Buy milk\n") && strstr(rep.p, "Status: Completed\n") && strstr(rep.p, "% Complete: 100%\n") && strstr(rep.p, "Priority: High\n") && strstr(rep.p, "Due date: 2026-11-18\n"));
  dn_buf_free(&rep);
  dn_task_uncomplete(&set, tl, u, NOW);
  CHECK(!dn_task_done(u) && u->percent == 0);
  /* a weekly to-do, completed: a done copy, the series on to next week */
  dn_task_follow_up(&set, tl, w, DN_FOLLOW_TODAY, 0, 0, NOW, 1, 0);
  dn_rrule_parse("FREQ=WEEKLY;COUNT=3", &r);
  dn_item_set_rrule(w, &r);
  CHECK_INT(dn_task_complete(&set, tl, w, NOW, &done), DN_OK);
  CHECK(done && dn_task_done(done) && !done->rrule && strcmp(done->uid, w->uid));
  CHECK(!dn_task_done(w) && w->end.w.day == today + 7 && w->start.w.day == today + 7 && w->rrule->count == 2);
  dn_task_complete(&set, tl, w, NOW, NULL);
  CHECK(!dn_task_done(w) && w->end.w.day == today + 14 && w->rrule->count == 1);
  dn_task_complete(&set, tl, w, NOW, NULL);
  CHECK(dn_task_done(w));         /* the last one */
  CHECK_INT(tl->n, 6);
  /* written, read back */
  dn_cals_close(&set);
  dn_store_close(s);
  CHECK_INT(dn_store_open(pim_dir, &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  tl = dn_cal_default(&set, DN_CAL_TASKS);
  CHECK(tl && tl->n == 6);
  CHECK_INT(dn_tasks_list(&set, NULL, DN_TF_ALL, NOW, &h, &n), DN_OK);
  CHECK_INT(n, 6);
  dn_free(h);
  dn_cals_close(&set);
  dn_store_close(s);
}

TEST(tasks_messages_notes_journal)
{
  DnStore *s;
  DnCalSet set;
  DnAccount *a;
  DnFolder *in;
  DnItem *t, *t2, *n1, *n2, *j;
  DnHit *h;
  int n;
  u32 id;
  static const char m[] = "From: Ada <ada@example.org>\r\nTo: me@example.org\r\nSubject: Please review the budget\r\nMessage-ID: <budget-1@example.org>\r\n"
                          "Importance: high\r\nDate: Wed, 18 Nov 2026 08:00:00 +0000\r\n\r\nThanks!\r\n";
  CHECK_INT(dn_store_open(pim_fresh("tasks2"), &s), DN_OK);
  a = dn_account_add(s, DN_ACC_LOCAL, "Local", "me@example.org");
  in = dn_folder_of_kind(s, a->id, FK_INBOX);
  CHECK_INT(dn_msg_add(s, in, m, sizeof m - 1, 0, 0, &id), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  set.view = dn_zone_utc();
  /* Add to Tasks: a to-do, the message flagged with a due date */
  CHECK_INT(dn_task_from_message(&set, NULL, s, in, id, NOW, &t), DN_OK);
  CHECK(t && !strcmp(t->summary, "Please review the budget") && !strcmp(t->msgid, "budget-1@example.org"));
  CHECK(t && t->end.w.day == dn_days_from_civil(2026, 11, 18) && dn_item_importance(t) == DN_IMP_HIGH);
  CHECK(dn_msg_get(in, id)->flags & MF_FLAGGED);
  CHECK(dn_msg_get(in, id)->due != 0);
  /* again: the same to-do */
  CHECK_INT(dn_task_from_message(&set, NULL, s, in, id, NOW, &t2), DN_OK);
  CHECK(t2 == t && dn_cal_default(&set, DN_CAL_TASKS)->n == 1);
  CHECK(dn_task_for_message(&set, "budget-1@example.org", NULL) == t);
  CHECK_INT(dn_tasks_list(&set, NULL, DN_TF_FLAGGED, NOW, &h, &n), DN_OK);
  CHECK_INT(n, 1);
  dn_free(h);
  /* completed: so is the message's flag; even after the message moved */
  {
    DnFolder *arch = dn_folder_of_kind(s, a->id, FK_ARCHIVE), *f;
    u32 nid, got;
    CHECK_INT(dn_msg_move(s, in, id, arch, &nid), DN_OK);
    CHECK_INT(dn_task_message(s, t, &f, &got), DN_OK);
    CHECK(f == arch && got == nid);
    dn_task_complete(&set, dn_cal_default(&set, DN_CAL_TASKS), t, NOW, NULL);
    CHECK_INT(dn_task_sync_message(s, t), DN_OK);
    CHECK(dn_msg_get(arch, nid)->flags & MF_COMPLETE);
    dn_task_uncomplete(&set, dn_cal_default(&set, DN_CAL_TASKS), t, NOW);
    CHECK_INT(dn_task_sync_message(s, t), DN_OK);
    CHECK(!(dn_msg_get(arch, nid)->flags & MF_COMPLETE) && (dn_msg_get(arch, nid)->flags & MF_FLAGGED));
    dn_item_set(&t->msgid, "gone@example.org");
    CHECK_INT(dn_task_message(s, t, &f, &got), DN_ENOTFOUND);
  }
  /* notes */
  n1 = dn_note_new(&set, NULL, "Shopping\nmilk, eggs", NULL, NOW);
  n2 = dn_note_new(&set, NULL, "Call Bob", "blue", NOW + 60);
  CHECK(n1 && !strcmp(n1->summary, "Shopping") && !strcmp(n1->color, "yellow"));
  CHECK_INT(dn_notes_list(&set, &h, &n), DN_OK);
  CHECK(n == 2 && h[0].item == n2);
  dn_free(h);
  dn_note_set_text(&set, dn_cal_default(&set, DN_CAL_NOTES), n1, "Shopping list\nbread", NOW + 120);
  CHECK_INT(dn_notes_list(&set, &h, &n), DN_OK);
  CHECK(n == 2 && h[0].item == n1 && !strcmp(n1->summary, "Shopping list"));
  dn_free(h);
  {
    DnHit *hits;
    int nh;
    CHECK_INT(dn_cal_search(&set, 1u << DN_CAL_NOTES, "bread", &hits, &nh), DN_OK);
    CHECK(nh == 1 && hits[0].item == n1);
    dn_free(hits);
  }
  /* the journal */
  j = dn_journal_new(&set, NULL, "Call with Bob", "Phone call", dn_time_make(2026, 11, 17, 15, 0, 0, 0), 25, "Talked about the budget.", NOW);
  CHECK(j && j->end.kind == DN_CT_UTC);
  dn_journal_new(&set, NULL, "Meeting", "Meeting", dn_time_make(2026, 11, 16, 10, 0, 0, 0), 60, NULL, NOW);
  CHECK_INT(dn_journal_list(&set, dn_time_make(2026, 11, 1, 0, 0, 0, 0), dn_time_make(2026, 12, 1, 0, 0, 0, 0), &h, &n), DN_OK);
  CHECK(n == 2 && !strcmp(h[0].item->summary, "Meeting") && h[1].item == j);
  dn_free(h);
  dn_cals_close(&set);
  dn_store_close(s);
  CHECK_INT(dn_store_open(pim_dir, &s), DN_OK);
  CHECK_INT(dn_cals_open(s, &set), DN_OK);
  CHECK_INT(dn_journal_list(&set, 0, 0, &h, &n), DN_OK);
  CHECK(n == 2 && dn_ct_time(&h[1].item->end, NULL) - dn_ct_time(&h[1].item->start, NULL) == 25 * 60 && !strcmp(h[1].item->activity, "Phone call"));
  dn_free(h);
  CHECK_INT(dn_notes_list(&set, &h, &n), DN_OK);
  CHECK(n == 2 && !strcmp(h[0].item->color, "yellow") && !strcmp(h[1].item->color, "blue"));
  dn_free(h);
  dn_cals_close(&set);
  dn_store_close(s);
}

static void tasks_tests(void)
{
  RUN(tasks_basics);
  RUN(tasks_messages_notes_journal);
}
