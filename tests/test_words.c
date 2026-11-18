/* test_words.c - (round 4) the word index (core/words.c): built from a folder's messages, a query's
 * keys letting through only what can match, newer messages always let through, brought up to date.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "../core/words.h"

TEST(word_index)
{
  DnStore *s = NULL;
  DnAccount *a;
  DnFolder *f;
  DnQuery *q = NULL;
  u8 *mask = NULL;
  u32 upto = 0, ids[4];
  int added = -1, i;
  static const char *const body[] = { "The weather is fine.", "The budget figures for December.", "Lunch on Friday?" };
  CHECK_INT(dn_store_open(pim_fresh("words1"), &s), DN_OK);
  if (!s) return;
  a = dn_account_add(s, DN_ACC_LOCAL, "Here", "");
  f = dn_folder_of_kind(s, a->id, FK_INBOX);
  dn_folder_load(s, f);
  dn_wix_remove(s, f);
  for (i = 0; i < 3; i++) {
    char raw[300];
    snprintf(raw, sizeof raw, "From: Bob <bob@example.org>\r\nTo: ada@example.com\r\nSubject: Note %d\r\n\r\n%s\r\n", i, body[i]);
    CHECK_INT(dn_msg_add(s, f, raw, strlen(raw), 0, 1795000000, &ids[i]), DN_OK);
  }
  CHECK_INT(dn_wix_update(s, f, &added), DN_OK);
  CHECK_INT(added, 3);
  dn_query_parse("budg", &q);
  CHECK_INT(dn_wix_filter(s, f, q, &mask, &upto), DN_OK);
  CHECK(mask && !mask[ids[0]] && mask[ids[1]] && !mask[ids[2]]);
  dn_free(mask); mask = NULL; dn_query_free(q); q = NULL;
  dn_query_parse("subject:note weather", &q);                  /* two terms: both must be there */
  CHECK_INT(dn_wix_filter(s, f, q, &mask, &upto), DN_OK);
  CHECK(mask && mask[ids[0]] && !mask[ids[1]] && !mask[ids[2]]);
  dn_free(mask); mask = NULL; dn_query_free(q); q = NULL;
  dn_query_parse("-budget", &q);                               /* nothing the index can say */
  CHECK_INT(dn_wix_filter(s, f, q, &mask, &upto), DN_ENOTFOUND);
  dn_query_free(q); q = NULL;
  {
    const char *raw = "From: Carol <carol@example.net>\r\nSubject: Budget again\r\n\r\nMore.\r\n";
    CHECK_INT(dn_msg_add(s, f, raw, strlen(raw), 0, 1795000000, &ids[3]), DN_OK);
  }
  dn_query_parse("budget", &q);
  CHECK_INT(dn_wix_filter(s, f, q, &mask, &upto), DN_OK);
  CHECK(mask && mask[ids[3]] && ids[3] > upto);                 /* not indexed yet: let through */
  dn_free(mask); mask = NULL;
  CHECK_INT(dn_wix_update(s, f, &added), DN_OK);
  CHECK_INT(added, 1);
  CHECK_INT(dn_wix_filter(s, f, q, &mask, &upto), DN_OK);
  CHECK(mask && mask[ids[1]] && mask[ids[3]] && !mask[ids[0]] && upto >= ids[3]);
  dn_free(mask);
  dn_query_free(q);
  dn_wix_remove(s, f);
  dn_store_close(s);
}

static void words_tests(void)
{
  RUN(word_index);
}
