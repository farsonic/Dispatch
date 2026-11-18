/*
 * vcard.h - contacts as vCards: read in 2.1 (quoted-printable, CHARSET, bare types), 3.0 (RFC
 * 2426, Apple's group extensions) and 4.0 (RFC 6350: KIND, MEMBER, data: URIs, PREF), written as
 * 3.0 or 4.0. Several e-mail addresses, phones, postal addresses and web pages, each with its
 * types; the photo kept (its bytes, never fetched when it is a link); groups (contact lists) with
 * their members; what isn't modelled kept as text and written back.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_VCARD_H
#define DN_VCARD_H

#include "ical.h"

typedef struct DnLabeled {
  char *value;
  char *type;                 /* its types, lower case, comma-separated ("work,voice"); "pref" for the preferred one */
} DnLabeled;
typedef struct DnPostal {
  char *type;
  char *pobox, *ext, *street, *city, *region, *code, *country;
} DnPostal;

typedef struct DnContact {
  u32 id;                     /* in its address book (contacts.h) */
  char *uid;
  char *fn;                   /* the name as shown (FN) */
  char *family, *given, *middle, *prefix, *suffix;   /* N */
  char *nickname, *org, *dept, *title, *role;
  DnLabeled *email; int nemail;
  DnLabeled *tel; int ntel;
  DnPostal *adr; int nadr;
  DnLabeled *url; int nurl;
  DnLabeled *impp; int nimpp;
  int bday_y, bday_m, bday_d;          /* birthday; y 0 when the card gives no year; m 0: none */
  int anniv_y, anniv_m, anniv_d;
  char *note;
  char **cat; int ncat;
  int favorite;               /* X-DISPATCH-FAVORITE */
  int group;                  /* a contact list: KIND:group (4.0) or X-ADDRESSBOOKSERVER-KIND:group (3.0) */
  char **member; int nmember; /* its members: "mailto:a@example.org" or "urn:uuid:..." (a contact's UID) */
  char *photo; size_t nphoto; /* the picture's bytes */
  char *photo_type;           /* "image/jpeg" ... */
  char *photo_uri;            /* a picture given as a link (kept, not fetched) */
  DnTime rev;
  char *extra;                /* what isn't modelled, as content lines */
} DnContact;

#define DN_VCARD_PHOTO_MAX (1024L * 1024)
#define DN_CONTACTS_MAX 50000

DnContact *dn_contact_new(void);
void dn_contact_free(DnContact *c);
DnContact *dn_contact_dup(const DnContact *c);
int  dn_contact_set(char **field, const char *v);
int  dn_labeled_add(DnLabeled **arr, int *n, const char *value, const char *type);   /* once per value (case ignored) */
int  dn_contact_add_adr(DnContact *c, const DnPostal *a);
int  dn_contact_add_cat(DnContact *c, const char *name);
int  dn_contact_add_member(DnContact *c, const char *uri);
/* the name to show: FN, else given and family name, else the company, else the first address */
const char *dn_contact_name(const DnContact *c);
/* "Lovelace, Ada" for sorting (File As) into out */
int  dn_contact_file_as(const DnContact *c, DnBuf *out);
const char *dn_contact_email(const DnContact *c);      /* the preferred (else first) address, NULL if none */
int  dn_contact_has_email(const DnContact *c, const char *addr);
/* FN, N and the rest from a name as people write it ("Ada Lovelace", "Lovelace, Ada", "Dr. Ada K. Lovelace") */
int  dn_contact_set_name(DnContact *c, const char *name);

/* every VCARD of s into *out (an array of *n contacts; free each and the array) */
int  dn_vcard_read(const char *s, size_t n, DnContact ***out, int *count);
int  dn_vcard_write(const DnContact *c, int version, DnBuf *out);   /* version 3 or 4 */

#endif
