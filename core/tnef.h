/*
 * tnef.h - Outlook's TNEF (winmail.dat, application/ms-tnef): the files inside it, so a message
 * Outlook sent in its "Rich Text" form shows its real attachments. Read as hostile: bounded (the
 * data itself, 256 files, names of 255 bytes), every length checked against what is there, the
 * checksums of the attributes Dispatch uses checked. Only the attachments are taken (their
 * titles, attAttachTitle, or the long name of their MAPI properties, and their data); the rest
 * (the message's own MAPI properties, its RTF body) is passed over.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_TNEF_H
#define DN_TNEF_H

#include "dn.h"

#define DN_TNEF_MAX_FILES 256
typedef struct DnTnefFile { char *name; size_t off, n; } DnTnefFile;   /* data: d[off .. off+n) */

int  dn_tnef_sniff(const char *d, size_t n);        /* starts with TNEF's signature */
/* the files in d: DN_OK with *out (count of them; dn_tnef_free), DN_EFORMAT if it isn't TNEF */
int  dn_tnef_files(const char *d, size_t n, DnTnefFile **out, int *count);
void dn_tnef_free(DnTnefFile *f, int count);

#endif
