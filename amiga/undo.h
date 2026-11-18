/*
 * undo.h - Undo and Redo for what is done to messages in the main window: marks (read, flags,
 * pinned, importance), categories, follow-up dates, moves (Delete to Deleted Items, Archive, Junk,
 * Move to Folder). Each command is one step of one or more changes. A message moved gets a new id
 * in its new folder; the step keeps it, so Undo moves it back and Redo moves it again. Deleting for
 * good is not undoable (the interface asks first). Portable C99: tests/uitest.c tests it.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DISPATCH_UNDO_H
#define DISPATCH_UNDO_H

#include "../core/store.h"

enum { UN_FLAGS, UN_CATS, UN_DUE, UN_MOVE };
typedef struct UnChange { int kind; u32 folder, id, before, after; u32 to, toid; } UnChange;
typedef struct UnStep { UnChange *c; int n; char what[48]; } UnStep;
#define UN_STEPS 32
typedef struct UnStack { UnStep s[UN_STEPS]; int n, done; int open; } UnStack;

void un_init(UnStack *u);
void un_free(UnStack *u);
/* a step begins (what: the command's English name, for Undo's menu label); the changes below join it */
void un_begin(UnStack *u, const char *what);
void un_end(UnStack *u);
/* the changes, made here through the store and remembered */
int  un_set_flags(UnStack *u, DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear);
int  un_set_cats(UnStack *u, DnStore *s, DnFolder *f, u32 id, u32 cats);
int  un_set_due(UnStack *u, DnStore *s, DnFolder *f, u32 id, DnTime due);
int  un_move(UnStack *u, DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid);
int  un_can_undo(const UnStack *u);
int  un_can_redo(const UnStack *u);
const char *un_undo_what(const UnStack *u);
int  un_undo(UnStack *u, DnStore *s);       /* DN_OK, or an error from the store (the step is then dropped) */
int  un_redo(UnStack *u, DnStore *s);
void un_forget_folder(UnStack *u, u32 folder);   /* a folder deleted: steps touching it dropped */
/* how marks change and messages move: dn_msg_set_flags and dn_msg_move unless the interface gives
   its own (the IMAP journal's dn_imap_set_flags and dn_imap_move, so the server follows) */
typedef int (*UnFlagsFn)(DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear);
typedef int (*UnMoveFn)(DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid);
void un_set_ops(UnFlagsFn flags, UnMoveFn move);

#endif
