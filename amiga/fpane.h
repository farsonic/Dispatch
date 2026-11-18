/*
 * fpane.h - the folder pane as rows, without drawing: Favorites (the folders marked DN_FF_FAVORITE)
 * at the top, then each account with its folders as a tree (standard folders first in Outlook's
 * order, the others by name; a folder's subfolders while it is expanded), with the depth for the
 * indent and the unread count (Drafts show their total, as Outlook does). The MUI class
 * (fpanemui.c) draws the rows that show. Portable C99: tests/uitest.c tests it.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_FPANE_H
#define DISPATCH_FPANE_H

#include "../core/store.h"

enum { FP_FAVHEAD, FP_FAV, FP_ACCOUNT, FP_FOLDER };
typedef struct FpRow {
  int kind;                  /* FP_ */
  u32 id;                    /* the folder's (FP_FAV, FP_FOLDER) or the account's (FP_ACCOUNT) */
  int depth;                 /* indent steps */
  int kids;                  /* it has subfolders (or rows under it): the triangle */
  int open;                  /* and they show */
} FpRow;

typedef struct FpView {
  FpRow *row; int nrow, cap;
  int fav_closed;            /* Favorites folded away */
  u32 closed_acc[16]; int nclosed;   /* accounts folded away */
  int rowh;
} FpView;

void fp_init(FpView *v);
void fp_free(FpView *v);
int  fp_build(FpView *v, const DnStore *s);           /* DN_OK or DN_ENOMEM */
int  fp_toggle(FpView *v, DnStore *s, int r);         /* open or close row r's subrows: 1 if it had any */
int  fp_row_of_folder(const FpView *v, u32 folder);   /* the first row showing it (in the account tree before Favorites), -1 */
int  fp_row_at(const FpView *v, long y);
/* the folder's name as the pane shows it: a standard folder still called by its English default
   name is shown by its kind's title in the interface language (tr()); others as named. Latin-1 into buf */
const char *fp_folder_title(const DnFolder *f, char *buf, int cap);
/* the count shown: unread, or for Drafts and Outbox the messages in it; 0 none */
u32  fp_count(const DnFolder *f);
/* "Inbox" > "Projects" > "2026": the folder's path as shown, for Move to Folder's list */
const char *fp_folder_path(const DnStore *s, const DnFolder *f, char *buf, int cap);
/* every folder of every account in pane order (for the Move/Copy lists): ids into out, how many */
int  fp_all_folders(const DnStore *s, u32 *out, int max);

#endif
