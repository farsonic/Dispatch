/*
 * search.h - the search box's query language, as MailCraft has it:
 *
 *   budget from:ada has:attachment -draft after:2026-10-01 is:unread "exact phrase"
 *
 * Every term must match; '-' before a term excludes what it matches. A word matches the start of
 * a word, case and accents ignored ("meet" finds "Meeting", "gvozdar" finds "Gvozdar" with its
 * accents); several words (a "phrase", or a value like re-budget) must follow one another.
 * Keywords: from: to: cc: subject: body: attachment: (file names), category:, has:attachment,
 * is:unread|read|flagged|important|pinned, importance:high|normal|low, before: after: on: (the day
 * it was sent: YYYY-MM-DD, M/D/YYYY, D.M.YYYY, or M/D of this year; before and after leave the day
 * itself out), received: (the day it came: a day, a range "10/1/2026..10/22/2026", ">=", "<=",
 * ">" or "<" a day, or today, yesterday, "this week", "last week", "this month", "last month",
 * "this year"). from:/to:/cc: with a whole address match that address exactly (case ignored).
 * A keyword this list doesn't know, or a value it doesn't take, is text (so "10:30" and "re:"
 * are searched as words). At most 2,000 characters and 64 terms are read.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_SEARCH_H
#define DN_SEARCH_H

#include "model.h"
#include "store.h"

typedef struct DnQuery DnQuery;

/* what a match may need besides the message's summary */
typedef struct DnMatchEnv {
  const DnStore *store;       /* for category names; may be NULL */
  DnTime now;                 /* the moment the search is made (for received:today and M/D) */
  int tzoff;                  /* the local zone, minutes east of UTC */
  int week_start;             /* 0 Sunday, 1 Monday (Locale prefs) */
  const char *body;           /* the message's text, when the query wants it (dn_query_wants_body); else NULL: the preview is used */
  const char *attnames;       /* its attachments' names, one per line, or NULL */
} DnMatchEnv;

int  dn_query_parse(const char *q, DnQuery **out);   /* DN_OK or DN_ENOMEM; an empty query matches everything */
void dn_query_free(DnQuery *q);
int  dn_query_match(DnQuery *q, const DnMsg *m, const DnMatchEnv *env);
int  dn_query_wants_body(const DnQuery *q);          /* a term looks in bodies or attachment names */
int  dn_query_terms(const DnQuery *q);               /* how many terms were read */
/* (round 4, core/words.c) text folded and cut into words as the search sees them, one space between */
void dn_query_words(const char *s, size_t n, DnBuf *out);
/* the word index's keys a query needs: one for each term that must be there (not negated, words,
   a first word of 3 letters or more): the hash of its first 3 or 4 letters. How many (at most max) */
int  dn_query_index_keys(const DnQuery *q, u32 *keys, int max);
u32  dn_word_key(const char *word, size_t n);       /* a prefix's key (n is 3 or 4) */

#endif
