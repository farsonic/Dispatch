/*
 * imap.h - Dispatch's IMAP client (IMAP4rev1, RFC 3501, with IMAP4rev2's differences where a
 * server offers only that, RFC 9051) and the sync of an IMAP account with the store.
 *
 * A DnImap is one account's session: one connection, a queue of tasks (sync everything, sync a
 * folder, bring a message's body down, part of a message, IDLE, log out), run as state machines
 * by dn_imap_step. Called with timeout 0 from the MUI loop it never blocks (DN_EAGAIN: call again
 * when the socket is ready or a timer fires); with a timeout > 0 (a network process) it waits up
 * to that long for each read or write.
 *
 * What it speaks: CAPABILITY, STARTTLS (required when the account says starttls: no fall back),
 * LOGIN and AUTHENTICATE PLAIN/LOGIN/XOAUTH2 (SASL-IR when offered; the token is the caller's),
 * ENABLE QRESYNC, LIST/LSUB with RFC 6154 special-use folders (Sent, Drafts, Trash, Junk,
 * Archive, All) or names when there are none, folder names in modified UTF-7, SELECT with
 * CONDSTORE/QRESYNC, UIDVALIDITY, UID FETCH (sizes and dates first, small messages whole, big
 * ones headers and BODYSTRUCTURE only: MF_PARTIAL; bodies and parts on demand, parts partially
 * <offset.length>), UID SEARCH (and ESEARCH), UID STORE, UID COPY/MOVE (COPYUID), APPEND
 * (APPENDUID, LITERAL+/LITERAL-), EXPUNGE/UID EXPUNGE, IDLE, CREATE/RENAME/DELETE, LOGOUT;
 * Gmail's X-GM-LABELS become categories. Literals and every response are bounded
 * (core/imapresp.h).
 *
 * The sync, folder by folder: changes made here first (the folder's journal, below), then the
 * server's: UIDVALIDITY checked (a new one drops the folder's copies and fetches again), flags
 * changed since the last MODSEQ (CONDSTORE) or all flags, messages gone (QRESYNC's VANISHED, a
 * full flag fetch, or UID SEARCH ALL when the counts differ), then new messages. State is kept
 * in the folder's kv: server.name, imap.uidvalidity, imap.uidnext, imap.modseq, imap.lastuid
 * (the highest UID taken or passed over), imap.pending (the journal).
 *
 * The journal: the interface changes IMAP messages through dn_imap_set_flags, dn_imap_delete,
 * dn_imap_move, dn_imap_copy and dn_imap_append_later. They change the store at once and note
 * what the server must be told ("F uid set clear", "D uid", "M uid folder newid", "C uid folder
 * newid", "A id" lines in imap.pending), so the change survives a crash or a session without a
 * network; the next sync of the folder sends it. Folders: dn_imap_folder_rename/delete note
 * renames and deletions in the account's imap.pending; a new folder without a server.name is
 * made on the server at the next sync.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_IMAP_H
#define DN_IMAP_H

#include "store.h"
#include "auth.h"
#include "imapresp.h"

/* capabilities */
enum {
  IC_REV1 = 1 << 0, IC_REV2 = 1 << 1, IC_STARTTLS = 1 << 2, IC_LOGINDISABLED = 1 << 3,
  IC_AUTH_PLAIN = 1 << 4, IC_AUTH_LOGIN = 1 << 5, IC_AUTH_XOAUTH2 = 1 << 6, IC_SASL_IR = 1 << 7,
  IC_LITERALPLUS = 1 << 8, IC_LITERALMINUS = 1 << 9, IC_IDLE = 1 << 10, IC_UIDPLUS = 1 << 11,
  IC_MOVE = 1 << 12, IC_CONDSTORE = 1 << 13, IC_QRESYNC = 1 << 14, IC_SPECIAL_USE = 1 << 15,
  IC_ENABLE = 1 << 16, IC_GMAIL = 1 << 17, IC_ESEARCH = 1 << 18, IC_LIST_EXTENDED = 1 << 19
};
u32 dn_imap_caps_parse(const DnIResp *r, const DnIVal *list, int from);   /* the IC_ bits of atoms */

/* the marks kept the same on both sides, and IMAP's names for them */
#define DN_IMAP_SYNCED (MF_READ | MF_ANSWERED | MF_FLAGGED | MF_DRAFT | MF_DELETED | MF_FORWARDED | MF_JUNK)
int dn_imap_flags_write(u32 flags, DnBuf *out);          /* "\Seen \Flagged $Forwarded" */
u32 dn_imap_flags_read(const DnIResp *r, const DnIVal *list);

typedef struct DnImapOpts {
  u32 whole_max;              /* messages up to this many bytes come down whole (0: 65536; account imap.whole) */
  int subscribed;             /* only subscribed folders (LSUB; account imap.subscribed) */
  int batch;                  /* UIDs per FETCH (0: 50) */
  const char *ca_file;        /* extra certificates to trust (tests) */
  DnTime (*now)(void);        /* the clock (sync.days, IDLE's renewal); NULL: neither */
} DnImapOpts;

typedef struct DnImap DnImap;

/* a session for account acc: nothing is sent until dn_imap_step. auth is kept by pointer */
int  dn_imap_new(DnStore *st, u32 account, DnNet *net, const DnAuth *auth, const DnImapOpts *o, DnImap **out);
void dn_imap_free(DnImap *im);                           /* closes the connection (queue LOGOUT first to be polite) */

enum {
  DN_IMAP_SYNC,               /* folders, then every folder that syncs (not DN_FF_NOSYNC / NOSELECT) */
  DN_IMAP_FOLDERS,            /* the folder list only */
  DN_IMAP_SYNC_FOLDER,        /* one folder (folder) */
  DN_IMAP_FETCH,              /* message msg of folder whole (it loses MF_PARTIAL; its id changes: dn_imap_last_id) */
  DN_IMAP_PART,               /* part section of a message, bytes off..off+len (len 0: all) into out */
  DN_IMAP_STRUCTURE,          /* a message's BODYSTRUCTURE into out (dn_imap_structure reads it) */
  DN_IMAP_IDLE,               /* wait in folder for news (IDLE; NOOP every few minutes without it); folder changes
                                 are synced as they come; ends when another task is queued */
  DN_IMAP_LOGOUT,
  DN_IMAP_SEARCH              /* (round 3) More Results on the Server: UID SEARCH TEXT in folder (dn_imap_queue_search);
                                 matches not here come down as headers (MF_PARTIAL), the newest DN_IMAP_SEARCH_MAX */
};
#define DN_IMAP_SEARCH_MAX 200
int  dn_imap_queue(DnImap *im, int task, u32 folder, u32 msg);
int  dn_imap_queue_structure(DnImap *im, u32 folder, u32 msg, DnBuf *out);
int  dn_imap_queue_part(DnImap *im, u32 folder, u32 msg, const char *section, u32 off, u32 len, DnBuf *out);
/* the words (UTF-8, at most 200 bytes) looked for on the server in folder's messages */
int  dn_imap_queue_search(DnImap *im, u32 folder, const char *words);
/* the last search's matches on the server, and how many of them came down (were not here) */
void dn_imap_search_result(const DnImap *im, u32 *matches, u32 *brought);
/* run: DN_EAGAIN while there is work (or IDLE goes on), DN_OK when the queue is empty, else the
   error that ended the session (dn_imap_error says it in English; queue again to reconnect) */
int  dn_imap_step(DnImap *im, int timeout_ms);
const char *dn_imap_error(const DnImap *im);
u32  dn_imap_caps(const DnImap *im);
int  dn_imap_idling(const DnImap *im);                    /* IDLE is on and nothing else to do */
/* what it is doing for a progress bar: "Inbox", messages done of total */
const char *dn_imap_progress(const DnImap *im, u32 *done, u32 *total);
u32  dn_imap_last_id(const DnImap *im);                   /* the new id of the message DN_IMAP_FETCH brought */
int  dn_imap_new_mail(DnImap *im);                        /* messages added since last asked (and cleared) */
u32  dn_imap_task_errors(const DnImap *im);               /* commands the server refused (NO) and passed over */

/* ---- the journal: change here, tell the server at the next sync */
int  dn_imap_set_flags(DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear);
int  dn_imap_delete(DnStore *s, DnFolder *f, u32 id);                     /* for good (expunged there) */
int  dn_imap_move(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid);
int  dn_imap_copy(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid);
int  dn_imap_append_later(DnStore *s, DnFolder *f, u32 id);              /* a message added here goes up too */
int  dn_imap_folder_rename(DnStore *s, DnFolder *f, const char *name);
int  dn_imap_folder_delete(DnStore *s, DnFolder *f);
int  dn_imap_folder_synced(const DnStore *s, const DnFolder *f);         /* f is an IMAP folder with a server name */

/* ---- BODYSTRUCTURE read into a flat list of leaf parts */
typedef struct DnIPart {
  char section[32];           /* "1", "2.1" ... (what DN_IMAP_PART takes) */
  char type[64];              /* "image/jpeg" (lower case) */
  char name[128];             /* the file name (filename= or name=), UTF-8 decoded, "" if none */
  u32 size;                   /* bytes as sent (encoded) */
  int attachment;             /* Content-Disposition attachment, or not text */
  char encoding[24];          /* "base64" ... */
} DnIPart;
int  dn_imap_structure(const char *text, size_t n, DnIPart *parts, int max, int *count);

#endif
