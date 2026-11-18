/*
 * model.h - what Dispatch keeps: accounts, folders, messages as the message list shows them
 * (with their marks: read, flags, categories, importance, pinned ...), categories, and settings as
 * key/value pairs. store.h keeps them on disk; this file is the types and small helpers.
 *
 * A message in memory is a DnMsg: the summary a list needs (who, what, when, marks) and where its
 * raw bytes are in its folder's data file; the message itself (body, attachments) is read and
 * parsed only when it is opened (store.h dn_msg_read, mime.h). Text is UTF-8.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_MODEL_H
#define DN_MODEL_H

#include "dn.h"

/* ---- settings: an ordered list of key=value (both UTF-8). Accounts, folders and the store keep
   theirs in one; keys the core doesn't know are kept and written back, so a later version's
   settings survive an older one. See CLAUDE.md for the keys in use */
typedef struct DnKV { char **k, **v; int n; } DnKV;
const char *dn_kv_get(const DnKV *kv, const char *key);          /* NULL if not set */
long dn_kv_int(const DnKV *kv, const char *key, long def);
int  dn_kv_set(DnKV *kv, const char *key, const char *value);    /* NULL value removes it */
int  dn_kv_setint(DnKV *kv, const char *key, long value);
void dn_kv_free(DnKV *kv);

/* ---- message marks (DnMsg.flags) */
enum {
  MF_READ = 1 << 0,
  MF_ANSWERED = 1 << 1,       /* replied to */
  MF_FORWARDED = 1 << 2,
  MF_DRAFT = 1 << 3,
  MF_FLAGGED = 1 << 4,        /* flagged for follow-up */
  MF_COMPLETE = 1 << 5,       /* its flag marked complete */
  MF_PINNED = 1 << 6,
  MF_JUNK = 1 << 7,
  MF_ATTACH = 1 << 8,         /* has attachments (from its MIME structure) */
  MF_HTML = 1 << 9,           /* has an HTML body */
  MF_SIGNED = 1 << 10,        /* multipart/signed or S/MIME signed */
  MF_ENCRYPTED = 1 << 11,
  MF_RECEIPT = 1 << 12,       /* the sender asked for a read receipt */
  MF_PARTIAL = 1 << 13,       /* only its headers are here; the rest is on the server */
  MF_IGNORED = 1 << 14,       /* its conversation is ignored */
  MF_DELETED = 1 << 15,       /* marked deleted on the server (IMAP \Deleted), not yet expunged */
  MF_REMINDER = 1 << 16,      /* a reminder is set at its due time */
  MF_GONE = 1 << 23,          /* (store) its record no longer counts: moved, deleted or replaced */
  MF_IMP_SHIFT = 24,          /* importance in bits 24-25: DN_IMP_ */
  MF_IMP_MASK = 3 << 24
};
enum { DN_IMP_NORMAL = 0, DN_IMP_LOW = 1, DN_IMP_HIGH = 2 };
#define DN_MSG_IMP(m) ((int)(((m)->flags >> MF_IMP_SHIFT) & 3))

typedef struct DnMsg {
  u32 id;                     /* unique in its folder, increasing in the order messages came in */
  u32 uid;                    /* the server's id for it (IMAP UID), 0 if none */
  u32 flags;                  /* MF_ */
  u32 cats;                   /* categories: bit i is the store's category i */
  DnTime date;                /* Date: (when it was sent), else when it came */
  DnTime received;            /* when it came here */
  DnTime due;                 /* follow-up flag's due time, 0 none */
  DnTime snooze;              /* hidden until then, 0 not snoozed */
  u32 off, len;               /* its raw bytes in the folder's data file */
  DnHash msgid, parent, root; /* Message-ID, the one it answers, its thread's first (for conversations) */
  const char *from_name, *from_addr;
  const char *rcpt;           /* To and Cc as people read them: "Ada Lovelace <ada@example.org>, ..." */
  const char *subject;
  const char *preview;        /* its first words */
  const char *srvid;          /* a server's id that isn't a number (POP3 UIDL ...), "" if none */
  u32 rec;                    /* (store) where its index record is */
} DnMsg;

/* ---- folders */
enum { FK_CUSTOM, FK_INBOX, FK_DRAFTS, FK_SENT, FK_DELETED, FK_JUNK, FK_ARCHIVE, FK_OUTBOX, FK_SEARCH, FK_COUNT };
const char *dn_folder_kind_name(int kind);    /* "inbox", "drafts" ... as store.txt has them */
int  dn_folder_kind_id(const char *name);
const char *dn_folder_kind_title(int kind);   /* the English default name ("Sent Items"): the front end translates */
enum { DN_FF_FAVORITE = 1, DN_FF_EXPANDED = 2, DN_FF_NOSELECT = 4, DN_FF_NOSYNC = 8 };

typedef struct DnArena DnArena;               /* (store) where added messages' strings live */

typedef struct DnFolder {
  u32 id;
  u32 account;
  u32 parent;                 /* 0: at the top of its account */
  int kind;                   /* FK_ */
  char *name;
  u32 fflags;                 /* DN_FF_ */
  u32 total, unread;          /* kept in store.txt, so counts show before the folder is read */
  DnKV kv;                    /* the folder's other settings ("server.name", "imap.uidvalidity" ...) */
  /* while loaded (dn_folder_load) */
  int loaded;
  DnMsg *msg; int nmsg, cap;  /* in id order */
  u32 nextid;
  char *block;                /* the index file as read: strings point into it */
  DnArena *arena;
  u32 idxsize, datasize;      /* the files' sizes */
  u32 garbage;                /* bytes of data no longer used (what compacting would save) */
} DnFolder;

/* ---- accounts */
enum { DN_ACC_LOCAL, DN_ACC_IMAP, DN_ACC_POP3 };
typedef struct DnAccount {
  u32 id;
  int kind;                   /* DN_ACC_ */
  char *name;                 /* as the folder pane shows it */
  char *address;              /* the account's mail address */
  char *fullname;             /* the owner's name for From: */
  DnKV kv;                    /* servers, ports, user names, signature ...: see CLAUDE.md. Never passwords */
} DnAccount;

/* ---- categories (Outlook's colour categories) */
#define DN_MAX_CATS 32
typedef struct DnCategory { char *name; u32 rgb; } DnCategory;   /* name NULL: a free slot */

#endif
