/*
 * words.h - (round 4) a word index per folder, so a search that looks into bodies reads only the
 * messages that can match: for every word (folded as the search folds them) of a message's sender,
 * recipients, subject, text and attachment names, the hashes of its first three and first four
 * letters with the message's id. A query's terms that must be there (not negated, a first word of
 * three letters or more) give the hashes to look up; what the index lets through is still checked
 * by reading it (hashes collide, prefixes are short), so the index only ever saves work. Messages
 * newer than the index are always read; the index is brought up to date by the search itself.
 *
 * File: w<folder id>.wix in the store's drawer ("DnW1", the highest id indexed, the count, then
 * (hash, id) pairs sorted, big-endian), written whole like the pim files. MailCraft keeps
 * <file>.words for the same purpose.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_WORDS_H
#define DN_WORDS_H

#include "store.h"
#include "search.h"

#define DN_WIX_MAX_PAIRS 4000000L

/* a message's searchable text (its body's text, its attachments' names, one a line) */
int  dn_msg_text(DnStore *s, DnFolder *f, u32 id, DnBuf *text, DnBuf *attnames);
/* the folder's index brought up to date (its newer messages read); *added how many came in */
int  dn_wix_update(DnStore *s, DnFolder *f, int *added);
/* which of the folder's messages may match q: mask[id] (ids 0..nextid) 1 may, 0 can't; ids above
   *upto aren't in the index (may). DN_ENOTFOUND: no index, or q has nothing to look up */
int  dn_wix_filter(DnStore *s, DnFolder *f, const DnQuery *q, u8 **mask, u32 *upto);
void dn_wix_remove(DnStore *s, DnFolder *f);

#endif
