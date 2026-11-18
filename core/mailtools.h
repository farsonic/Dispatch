/*
 * mailtools.h - two things done to mail that is here: an attachment taken off a received message
 * (Attachments > Remove Attachment; the part goes with its delimiter, as Outlook's does, and the
 * message's other parts stay as they came, byte for byte), and the
 * whole mailbox written out as .mbox files (File > Save Mailbox As), one per folder, named by the
 * account and the folder's path.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_MAILTOOLS_H
#define DN_MAILTOOLS_H

#include "store.h"
#include "mime.h"

/* raw without part (an index of the DnMime parsed from raw: an attachment, not the message's top
   part) into out. DN_EINVAL for the top part */
int dn_mime_remove_part(const char *raw, size_t n, int part, DnBuf *out);

/* dir + name, as AmigaOS joins them ("RAM:" + "a" is "RAM:a", "Work:x" + "a" is "Work:x/a"); new string */
char *dn_path_join(const char *dir, const char *name);
/* the file name for folder f's .mbox: "Account - Parent - Name.mbox" in Latin-1 (the Amiga's file
   names), characters a file name can't hold made '_', cut to 100 bytes; into out */
void dn_folder_file_name(const DnStore *s, const DnFolder *f, char *out, size_t cap);
/* every folder of the store (search folders aside) written as an .mbox into the drawer dir;
   *folders and *messages say how many. Stops at the first file that can't be written */
int dn_mbox_export_all(DnStore *s, const char *dir, int *folders, int *messages);

#endif
