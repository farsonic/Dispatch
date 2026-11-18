/*
 * summary.h - what a message list needs from a raw message: sender, recipients, subject, date,
 * the ids conversations are made from, importance, marks that come from its structure, and a
 * preview of its first words. Made once, when a message comes into the store.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_SUMMARY_H
#define DN_SUMMARY_H

#include "model.h"

#define DN_PREVIEW_MAX 120    /* bytes of preview kept (UTF-8, cut at a character) */

typedef struct DnSummary {
  char *from_name, *from_addr, *rcpt, *subject, *preview;
  char *msgid;                /* without <> ("" if none) */
  DnTime date;                /* 0 if it had none that could be read */
  int tzoff;
  DnHash id, parent, root;    /* hashes of Message-ID, In-Reply-To (else the last of References), the first of References */
  u32 flags;                  /* MF_ATTACH, MF_HTML, MF_SIGNED, MF_ENCRYPTED, MF_RECEIPT and the importance bits */
} DnSummary;

int  dn_summarize(const char *raw, size_t n, DnSummary *s);   /* DN_OK or DN_ENOMEM */
void dn_summary_free(DnSummary *s);
DnHash dn_id_hash(const char *msgid);       /* the hash of a Message-ID as dn_summarize makes it (case kept, <> off) */
/* a subject without its reply and forward prefixes ("RE: Fw: AW: Budget" -> "Budget"), for
   conversations and sorting by subject; a pointer into s */
const char *dn_subject_base(const char *s);

#endif
