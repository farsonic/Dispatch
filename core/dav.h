/*
 * dav.h - CalDAV (RFC 4791) and CardDAV (RFC 6352): an account's calendars, task lists and
 * address books kept in step with its server, over core/net.h (TLS always: https only), stepped
 * like the mail protocols (protothreads, core/pt.h) so Send/Receive runs it from the MUI loop.
 *
 * Finding the server (RFC 6764 section 5-6): from the address the user typed (dav.url: a host or an
 * https:// address), /.well-known/caldav (carddav) first when no path was given, then the path
 * given, then "/"; redirects followed (https only, at most 5); then current-user-principal, its
 * calendar-home-set (addressbook-home-set), and Depth 1 on the home for the collections (their
 * names, colours, ctag, sync-token, components, whether we may write). The homes found are kept
 * (dav.calhome, dav.cardhome) so later syncs start from the home's listing.
 *
 * Keeping in step, per collection: what changed here is sent first (PUT with If-Match: the etag we
 * had, or If-None-Match: * for a new item; DELETE with If-Match), so a change made on the server
 * meanwhile is refused (412) and the server's copy then replaces ours (counted as a conflict); then
 * what changed there: the sync-collection REPORT (RFC 6578) with the token we had, else (no token,
 * or the server refused it) a Depth 1 PROPFIND of the etags; skipped when the ctag and token are as
 * before and nothing was sent; then calendar-multiget (addressbook-multiget) of what changed, 30 at
 * a time. A resource is one UID: an event with its exceptions, a to-do, a contact.
 *
 * The password (Basic, RFC 7617) goes only over TLS, only in answer to a 401 offering Basic, and
 * only to the host the user typed or one of the same site (the same last two labels, three for
 * co.uk-like names) as it or the account's mail servers; never to Google's or Microsoft's hosts
 * (they want OAuth). After MailCraft's crates/dav (discovery.rs, href.rs: the rules for where a
 * password may go, addresses held to their origin; see Licenses.txt).
 *
 * In the store: the account's dav.url, dav.user (else the IMAP user, else the address), dav.cal and
 * dav.card (0: not synced), dav.shared (more calendar addresses, one a line: Open Shared Calendar),
 * dav.calhome, dav.cardhome; a [dav N] section per collection (account, kind cal/book, url, local:
 * the [calendar] or [addressbook] id, ctag, token, write, name) and dav<N>.txt, a line per
 * resource: href, etag, UID, the hash of our copy when it was last in step (tab-separated).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_DAV_H
#define DN_DAV_H

#include "net.h"
#include "auth.h"
#include "calendar.h"
#include "contacts.h"

/* ---- addresses */
typedef struct DnUrl { char host[256]; u16 port; char path[1024]; } DnUrl;
/* "https://host[:port][/path]" or "host[/path]"; DN_EINVAL for other schemes (http:// too), user
   info, a bad host or port; the path normalised (dot segments, percent escapes) */
int  dn_url_parse(const char *s, DnUrl *u);
/* an href (absolute, //host, /path or relative) against base; DN_EINVAL if it can't be one */
int  dn_url_resolve(const DnUrl *base, const char *href, DnUrl *out);
void dn_url_format(const DnUrl *u, char *out, size_t cap);   /* https://host[:port]/path */
int  dn_url_same_origin(const DnUrl *a, const DnUrl *b);
/* may the password for an account whose typed host is typed (and mail servers mail[0..n)) go to host? */
int  dn_dav_password_ok(const char *host, const char *typed, const char *const *mail, int nmail);

/* ---- a multistatus answer read (for the engine and the tests) */
typedef struct DnDavProps {
  char href[1100];
  int status;                 /* the response's own status (sync-collection's 404), else 0 */
  int ok;                     /* a propstat with 200 came */
  char etag[260], ctag[260], token[600], name[256], color[16], principal[1100], home[1100];
  int coll, cal, book;        /* resourcetype: collection, calendar, addressbook */
  int comps, vevent, vtodo;   /* supported-calendar-component-set given; which */
  int privs, write;           /* current-user-privilege-set given; write (or all, write-content, bind) in it */
  char *data; size_t ndata;   /* calendar-data or address-data */
} DnDavProps;
/* DN_OK with *out (n of them; free with dn_dav_props_free) and the multistatus's sync-token */
int  dn_dav_multistatus(const char *s, size_t n, DnDavProps **out, int *count, char *token, size_t tokcap);
void dn_dav_props_free(DnDavProps *p, int n);

/* ---- one request and its answer (what a test's fake server sees) */
typedef struct DnDavReq {
  char method[16];
  DnUrl url;
  char depth[8];              /* "" none */
  const char *ctype;          /* the body's Content-Type */
  char if_match[264];         /* "" none */
  int if_none_match;          /* If-None-Match: * */
  int auth;                   /* the password went with it */
  DnBuf body;
} DnDavReq;
typedef struct DnDavResp {
  int status;
  char etag[260], location[1100], dav[300];
  int basic;                  /* WWW-Authenticate offered Basic */
  int close;                  /* Connection: close */
  DnBuf body;
} DnDavResp;

typedef struct DnDavOpts {
  int verify;                 /* certificates checked (1 unless the user said not to) */
  const char *ca_file;        /* (tests) */
  DnTime (*now)(void);
  int rediscover;             /* look for the homes again even if known */
  /* (tests) answers each request instead of the network: DN_OK with rs filled, or an error */
  int (*fake)(void *ctx, const DnDavReq *rq, DnDavResp *rs);
  void *fake_ctx;
} DnDavOpts;

typedef struct DnDavCounts { int collections, down, up, removed, conflicts, errors, requests; } DnDavCounts;

typedef struct DnDav DnDav;
int  dn_dav_configured(const DnAccount *a);          /* has dav.url and calendars or contacts to sync */
/* a session for account's calendars (cals) and address books (ppl, NULL: not synced); auth->pass
   is used only as the rules above allow */
int  dn_dav_new(DnStore *s, u32 account, DnCalSet *cals, DnPeople *ppl, DnNet *net, const DnAuth *auth, const DnDavOpts *o, DnDav **out);
int  dn_dav_step(DnDav *d, int timeout_ms);          /* DN_EAGAIN, DN_OK (all done; see counts), or an error */
const char *dn_dav_error(const DnDav *d);            /* English: the first thing that went wrong */
const char *dn_dav_progress(const DnDav *d, u32 *done, u32 *total);   /* the collection being synced */
void dn_dav_counts(const DnDav *d, DnDavCounts *c);
void dn_dav_free(DnDav *d);
/* the [dav N] section a local calendar (book 0) or address book (book 1) is kept in step through, or NULL */
DnSection *dn_dav_section_of(DnStore *s, int book, u32 local);
/* forget an account's collections (its [dav] sections and state files; the local copies stay as
   ordinary calendars and address books) */
void dn_dav_forget(DnStore *s, u32 account);

#endif
