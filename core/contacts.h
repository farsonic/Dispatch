/*
 * contacts.h - People: address books in the store's drawer, contacts and contact lists (groups),
 * favourites, search, duplicates merged, a sender added from a message, and the index of who is
 * mailed most that compose's address completion (and Check Names) uses.
 *
 * On disk: each address book is one vCard 3.0 file, "ab<id>.vcf" (written whole: ab<id>.new, the
 * one before kept as ab<id>.old), with a "[addressbook <id>]" section in store.txt (name,
 * readonly); the completion index is "people.txt", one line per address: count, last used, address,
 * name (tab-separated). Why vCard files: as for calendars (calendar.h), a few thousand contacts
 * read in one go, kept in memory for completion and search, in a form other programs read.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_CONTACTS_H
#define DN_CONTACTS_H

#include "vcard.h"
#include "store.h"
#include "compose.h"

typedef struct DnBook {
  u32 id;
  char *name;
  int readonly;
  DnContact **c; int n, cap;
  u32 nextid;
  int dirty;
} DnBook;

/* who has been mailed, how often, how lately (from what was sent) */
typedef struct DnAddrSeen { char *addr, *name; u32 count; DnTime last; } DnAddrSeen;
#define DN_ADDRIDX_MAX 2000

typedef struct DnPeople {
  DnStore *store;
  DnBook **book; int nbook;
  DnAddrSeen *seen; int nseen, capseen;
  int seen_dirty;
} DnPeople;

/* every [addressbook N] of the store (one "Contacts" made if there is none) and people.txt */
int  dn_people_open(DnStore *s, DnPeople *p);
int  dn_people_save(DnPeople *p);
void dn_people_close(DnPeople *p);              /* saves, frees */
DnBook *dn_book_add(DnPeople *p, const char *name);
int  dn_book_remove(DnPeople *p, u32 id);
DnBook *dn_book_get(const DnPeople *p, u32 id);
DnBook *dn_book_default(const DnPeople *p);

/* contacts: dn_contact_put takes c (freed if it fails), gives it an id, a UID if none, REV */
int  dn_contact_put(DnPeople *p, DnBook *b, DnContact *c, DnTime now, u32 *id);
DnContact *dn_contact_get(const DnBook *b, u32 id);
int  dn_contact_changed(DnPeople *p, DnBook *b, DnContact *c, DnTime now);
int  dn_contact_delete(DnPeople *p, DnBook *b, u32 id);
/* the contact (not a group) with that address, in any book (*in, may be NULL) */
DnContact *dn_people_by_addr(const DnPeople *p, const char *addr, DnBook **in);
DnContact *dn_people_by_uid(const DnPeople *p, const char *uid, DnBook **in);
/* Add Sender to Contacts: the contact with that address, else a new one with the name split */
int  dn_people_add_sender(DnPeople *p, DnBook *b, const char *name, const char *addr, DnTime now, DnContact **out);

/* ---- groups (contact lists) */
DnContact *dn_group_new(DnPeople *p, DnBook *b, const char *name, DnTime now);
/* a contact (by its UID) or a bare address as a member */
int  dn_group_add_contact(DnContact *g, const DnContact *member);
int  dn_group_add_address(DnContact *g, const char *name, const char *addr);
int  dn_group_remove_member(DnContact *g, int i);
/* the addresses a group stands for, groups inside it expanded (each once, a loop stopped) */
int  dn_group_expand(const DnPeople *p, const DnContact *g, DnAddrList *out);

/* ---- finding */
typedef struct DnPeopleHit { DnBook *book; DnContact *c; } DnPeopleHit;
/* every word of q in a contact's names, addresses, phones, company, notes or categories (case and
   accents ignored); sorted by File As */
int  dn_people_search(const DnPeople *p, const char *q, DnPeopleHit **out, int *n);
int  dn_people_favorites(const DnPeople *p, DnPeopleHit **out, int *n);
/* Merge Duplicates: pairs (a[i], b[i]) of contacts in book bk with an address in common or the same
   name; dn_contact_merge puts what drop has that keep lacks into keep and deletes drop */
int  dn_people_duplicates(const DnBook *bk, int **a, int **b, int *n);
int  dn_contact_merge(DnPeople *p, DnBook *bk, u32 keep, u32 drop, DnTime now);

/* ---- .vcf in and out. Import: a card with the UID of one there replaces it; *added, *updated */
int  dn_book_import(DnPeople *p, DnBook *b, const char *vcf, size_t n, DnTime now, int *added, int *updated);
int  dn_book_export(const DnBook *b, int version, DnBuf *out);

/* ---- address completion (compose's To/Cc/Bcc, Check Names) */
void dn_people_note_sent(DnPeople *p, const char *name, const char *addr, DnTime when);
void dn_people_note_compose(DnPeople *p, const DnCompose *c, DnTime when);   /* its To, Cc and Bcc */
/* the recipients (To, Cc, Bcc read from each message's header) of a folder's messages (Sent
   Items) counted, for a first index */
int  dn_people_scan_sent(DnPeople *p, DnStore *s, DnFolder *f);
typedef struct DnSuggest {
  char *name, *addr;          /* addr "" for a contact list (expand it with dn_group_expand) */
  DnContact *c;               /* the contact or list, if it is one */
  long score;
} DnSuggest;
typedef struct DnSuggestList { DnSuggest *v; int n; } DnSuggestList;
void dn_suggest_free(DnSuggestList *l);
/* what someone typing prefix may mean: a word of a name, the start of an address or of its
   parts, case and accents ignored; most mailed, most lately, favourites and contacts first; at most max */
int  dn_people_complete(const DnPeople *p, const char *prefix, int max, DnTime now, DnSuggestList *out);
/* Check Names: text ("Ada", "ada@example.org", "Team", "Ada Lovelace <ada@example.org>") as
   addresses appended to out (a list expanded); DN_OK if it was one person or list,
   DN_ENOTFOUND if no one, DN_EINVAL if several fit (the suggestions say who) */
int  dn_people_resolve(const DnPeople *p, const char *text, DnTime now, DnAddrList *out);

#endif
