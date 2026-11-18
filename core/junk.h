/*
 * junk.h - Junk E-mail Options' two lists, Safe Senders and Blocked Senders (ported from MailCraft's
 * crates/model/src/junk.rs, MIT OR Apache-2.0), and the sorting of mail as it arrives.
 *
 * Each entry is an address (ada@example.org) or a domain (@example.org; "example.org" and
 * "*@example.org" are read as that too), kept in lower case, one a line, in the store's settings
 * (junk.safe, junk.blocked). An address matches that sender only; a domain matches mail from that
 * domain only, not its subdomains, as classic Outlook's lists do. A sender on both lists is safe,
 * and adding an entry to one list takes it off the other. The owner's own addresses are never
 * blocked. Mail from a blocked sender goes to the account's Junk Email as it arrives (Send/Receive,
 * dn_junk_sort), and Junk E-mail Options can sort the Inbox's mail again (after = 0).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_JUNK_H
#define DN_JUNK_H

#include "store.h"

#define DN_JUNK_MAX 1000            /* entries a list keeps at most */
enum { DN_JUNK_NONE, DN_JUNK_SAFE, DN_JUNK_BLOCKED };

/* an entry as it is kept, from what was typed: DN_OK, or DN_EINVAL when it is neither an address nor a domain */
int  dn_junk_entry(const char *text, char *out, size_t cap);
/* which list a sender's address is on, by its address or its domain (SAFE when on both) */
int  dn_junk_verdict(const DnStore *s, const char *addr);
/* the address is one of the store's accounts' */
int  dn_junk_own(const DnStore *s, const char *addr);
/* text added to list (SAFE or BLOCKED), taken off the other one. DN_OK (also when it was there),
   DN_EINVAL (not an entry, or one of the owner's own addresses for BLOCKED), DN_ELIMIT (full) */
int  dn_junk_add(DnStore *s, int list, const char *text);
int  dn_junk_remove(DnStore *s, int list, const char *text);    /* DN_OK, DN_ENOTFOUND */
int  dn_junk_count(const DnStore *s, int list);
/* the messages of folder f with ids above after, from blocked senders (and not safe ones), moved to
   the account's Junk Email (through the IMAP journal for a server's folder). How many in *moved */
int  dn_junk_sort(DnStore *s, DnFolder *f, u32 after, int *moved);

#endif
