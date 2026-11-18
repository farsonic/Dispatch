/*
 * store.h - the mail store on disk: accounts, folders, categories and the messages themselves,
 * in a drawer of its own (PROGDIR:Mail by default).
 *
 *   store.txt        accounts, folders (with their counts), categories, rules and any other
 *                    settings, as text: "[account 1]" sections of key=value lines. Written whole
 *                    (to store.new, then renamed; store.old is the one before), read at the start.
 *   f<id>.mbx        a folder's messages, one after another, each as received, behind a 20-byte
 *                    record header ("DnM1", length, id, marks when it came, when it came).
 *                    Appended to; never rewritten except by compacting.
 *   f<id>.idx        the folder's index: per message one record (id, marks, categories, dates,
 *                    where it is in the .mbx, the conversation hashes, then sender, recipients,
 *                    subject, preview as strings). Read in one go when the folder is opened; marks
 *                    are changed in place (4 bytes written); a new message appends a record; a
 *                    moved or deleted one gets MF_GONE in its record.
 *
 * Why: AmigaOS file systems (OFS/FFS, also PFS and SFS to a lesser degree) are slow with
 * thousands of files in a drawer, and every file costs at least a block, so maildir's file per
 * message is out; plain mbox must be read through to list a folder and rewritten to change a
 * mark. One data file and one compact index per folder lists a folder of 10,000 messages from
 * one read of about 1.5 MB (about 150 bytes a message), with no parsing of mail, and keeps only
 * open folders in memory (16-32 MB machines). The index can always be made again from the data
 * file (the record headers carry the marks a message came with), so damage to it loses at most
 * marks changed later; after a crash, messages appended to the data file but not yet indexed are
 * indexed when the folder is next opened. Numbers are big-endian, so the files are the same on
 * the Amiga and the hosts the tests run on.
 *
 * DnMsg pointers into a folder stay valid until that folder gains or loses messages; keep ids.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_STORE_H
#define DN_STORE_H

#include "model.h"

#define DN_STORE_VERSION 1

/* a section of store.txt the store keeps for others: "[rule 3]", "[signature 1]" ... */
typedef struct DnSection { char *type; u32 id; DnKV kv; } DnSection;

typedef struct DnStore {
  char *dir;
  DnAccount **acc; int nacc;
  DnFolder **fold; int nfold;
  DnCategory cat[DN_MAX_CATS];
  DnSection *sec; int nsec;
  DnKV kv;                    /* the store's own settings ([store]) */
  u32 next_account, next_folder;
  int dirty;                  /* store.txt needs writing */
} DnStore;

/* open (making it if need be) the store in drawer dir */
int  dn_store_open(const char *dir, DnStore **out);
int  dn_store_save(DnStore *s);                 /* writes store.txt (only if dirty, unless force) */
int  dn_store_save_force(DnStore *s);
void dn_store_close(DnStore *s);                /* saves if dirty, frees everything */
int  dn_store_folder_count(const DnStore *s);
char *dn_store_path(const DnStore *s, const char *name);   /* dir + name: new string */
/* for tests: 1 makes opening an existing .mbx/.idx to change it fail (as under vamos, or on AmigaOS
   while another program has the file open); appends and mark changes then fail with DN_EIO */
void dn_store_test_update_fails(int on);

/* ---- accounts. A new account gets the standard folders (Inbox, Drafts, Sent Items, Deleted
   Items, Junk Email, Archive, Outbox; English names: the front end shows them by kind) */
DnAccount *dn_account_add(DnStore *s, int kind, const char *name, const char *address);
DnAccount *dn_account_get(const DnStore *s, u32 id);
int  dn_account_remove(DnStore *s, u32 id);     /* with its folders and their files */
void dn_store_touch(DnStore *s);                /* settings were changed: store.txt needs writing */

/* ---- folders */
DnFolder *dn_folder_add(DnStore *s, u32 account, u32 parent, const char *name, int kind);
DnFolder *dn_folder_get(const DnStore *s, u32 id);
DnFolder *dn_folder_of_kind(const DnStore *s, u32 account, int kind);
DnFolder *dn_folder_find(const DnStore *s, u32 account, u32 parent, const char *name);
int  dn_folder_rename(DnStore *s, DnFolder *f, const char *name);
int  dn_folder_move(DnStore *s, DnFolder *f, u32 parent);   /* DN_EINVAL if parent is inside f */
int  dn_folder_delete(DnStore *s, DnFolder *f);              /* f and its subfolders, files too */
int  dn_folder_load(DnStore *s, DnFolder *f);                /* read its index (no-op if loaded) */
void dn_folder_unload(DnStore *s, DnFolder *f);
int  dn_folder_compact(DnStore *s, DnFolder *f);             /* rewrite its files without what is gone */
int  dn_folder_rebuild(DnStore *s, DnFolder *f);             /* make the index again from the data file */

/* ---- messages (the folder is loaded as needed) */
DnMsg *dn_msg_get(DnFolder *f, u32 id);                       /* NULL if not there (or not loaded) */
/* raw is a whole message (RFC 5322); flags MF_ as it comes (MF_READ ...); received 0: unknown */
int  dn_msg_add(DnStore *s, DnFolder *f, const char *raw, size_t n, u32 flags, DnTime received, u32 *id);
/* the same with more of its state given: tmpl's flags, cats, due, snooze, uid, received and srvid
   (a POP3 UIDL ...) are kept; the rest comes from the message */
int  dn_msg_add_ex(DnStore *s, DnFolder *f, const char *raw, size_t n, const DnMsg *tmpl, u32 *id);
int  dn_msg_read(DnStore *s, DnFolder *f, u32 id, DnBuf *raw);    /* its bytes, appended to raw */
int  dn_msg_set_flags(DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear);
int  dn_msg_set_importance(DnStore *s, DnFolder *f, u32 id, int imp);
int  dn_msg_set_cats(DnStore *s, DnFolder *f, u32 id, u32 cats);
int  dn_msg_set_due(DnStore *s, DnFolder *f, u32 id, DnTime due);
int  dn_msg_set_snooze(DnStore *s, DnFolder *f, u32 id, DnTime until);
int  dn_msg_set_uid(DnStore *s, DnFolder *f, u32 id, u32 uid);
int  dn_msg_move(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid);
int  dn_msg_copy(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid);
int  dn_msg_delete(DnStore *s, DnFolder *f, u32 id);          /* for good */
/* a new version of a message (a draft saved again, a message whose body came down): same marks */
int  dn_msg_replace(DnStore *s, DnFolder *f, u32 id, const char *raw, size_t n, u32 *newid);

/* ---- categories: index 0..DN_MAX_CATS-1. A new store has Outlook's six colour categories */
int  dn_cat_add(DnStore *s, const char *name, u32 rgb);       /* its index, or an error */
int  dn_cat_find(const DnStore *s, const char *name);         /* -1 if none (case ignored) */
int  dn_cat_rename(DnStore *s, int i, const char *name);
int  dn_cat_remove(DnStore *s, int i);                        /* also off every message (folders are read) */

/* ---- other sections of store.txt */
DnSection *dn_section_get(DnStore *s, const char *type, u32 id);
DnSection *dn_section_add(DnStore *s, const char *type, u32 id);   /* id 0: the next free one */
int  dn_section_remove(DnStore *s, const char *type, u32 id);
void dn_sections_clear(DnStore *s, const char *type);          /* all of one type (rules before writing them again) */

#endif
