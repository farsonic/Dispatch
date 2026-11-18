/* undo.c - see undo.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "undo.h"

static UnFlagsFn op_flags = dn_msg_set_flags;
static UnMoveFn op_move = dn_msg_move;
void un_set_ops(UnFlagsFn flags, UnMoveFn move) { op_flags = flags ? flags : dn_msg_set_flags; op_move = move ? move : dn_msg_move; }
void un_init(UnStack *u) { memset(u, 0, sizeof *u); }
static void drop(UnStep *s) { dn_free(s->c); memset(s, 0, sizeof *s); }
void un_free(UnStack *u) { int i; for (i = 0; i < u->n; i++) drop(&u->s[i]); memset(u, 0, sizeof *u); }
void un_begin(UnStack *u, const char *what)
{
  int i;
  for (i = u->done; i < u->n; i++) drop(&u->s[i]);     /* what was undone can't be redone any more */
  u->n = u->done;
  if (u->n == UN_STEPS) { drop(&u->s[0]); memmove(&u->s[0], &u->s[1], (UN_STEPS - 1) * sizeof u->s[0]); memset(&u->s[UN_STEPS - 1], 0, sizeof u->s[0]); u->n--; u->done--; }
  dn_strlcpy(u->s[u->n].what, what ? what : "", sizeof u->s[u->n].what);
  u->open = 1;
}
void un_end(UnStack *u)
{
  if (!u->open) return;
  u->open = 0;
  if (u->s[u->n].n) { u->n++; u->done = u->n; } else drop(&u->s[u->n]);
}
static int record(UnStack *u, const UnChange *c)
{
  UnStep *s;
  UnChange *n;
  if (!u->open) return DN_OK;
  s = &u->s[u->n];
  if (!(n = (UnChange *)dn_realloc(s->c, (size_t)(s->n + 1) * sizeof *n))) return DN_ENOMEM;
  s->c = n;
  s->c[s->n++] = *c;
  return DN_OK;
}
int un_set_flags(UnStack *u, DnStore *s, DnFolder *f, u32 id, u32 set, u32 clear)
{
  DnMsg *m = dn_msg_get(f, id);
  UnChange c;
  int r;
  if (!m) return DN_ENOTFOUND;
  memset(&c, 0, sizeof c);
  c.kind = UN_FLAGS; c.folder = f->id; c.id = id; c.before = m->flags;
  if ((r = op_flags(s, f, id, set, clear))) return r;
  c.after = dn_msg_get(f, id)->flags;
  return c.after != c.before ? record(u, &c) : DN_OK;
}
int un_set_cats(UnStack *u, DnStore *s, DnFolder *f, u32 id, u32 cats)
{
  DnMsg *m = dn_msg_get(f, id);
  UnChange c;
  int r;
  if (!m) return DN_ENOTFOUND;
  memset(&c, 0, sizeof c);
  c.kind = UN_CATS; c.folder = f->id; c.id = id; c.before = m->cats; c.after = cats;
  if ((r = dn_msg_set_cats(s, f, id, cats))) return r;
  return c.after != c.before ? record(u, &c) : DN_OK;
}
int un_set_due(UnStack *u, DnStore *s, DnFolder *f, u32 id, DnTime due)
{
  DnMsg *m = dn_msg_get(f, id);
  UnChange c;
  int r;
  if (!m) return DN_ENOTFOUND;
  memset(&c, 0, sizeof c);
  c.kind = UN_DUE; c.folder = f->id; c.id = id; c.before = m->due; c.after = due;
  if ((r = dn_msg_set_due(s, f, id, due))) return r;
  return c.after != c.before ? record(u, &c) : DN_OK;
}
int un_move(UnStack *u, DnStore *s, DnFolder *from, u32 id, DnFolder *to, u32 *newid)
{
  UnChange c;
  u32 nid = 0;
  int r;
  memset(&c, 0, sizeof c);
  c.kind = UN_MOVE; c.folder = from->id; c.id = id; c.to = to->id;
  if ((r = op_move(s, from, id, to, &nid))) return r;
  c.toid = nid;
  if (newid) *newid = nid;
  return record(u, &c);
}
int un_can_undo(const UnStack *u) { return u->done > 0; }
int un_can_redo(const UnStack *u) { return u->done < u->n; }
const char *un_undo_what(const UnStack *u) { return u->done > 0 ? u->s[u->done - 1].what : ""; }
/* one change applied back (back = 1) or again */
static int apply(DnStore *s, UnChange *c, int back)
{
  DnFolder *f;
  u32 v = back ? c->before : c->after;
  if (c->kind == UN_MOVE) {
    DnFolder *a = dn_folder_get(s, back ? c->to : c->folder), *b = dn_folder_get(s, back ? c->folder : c->to);
    u32 nid = 0;
    int r;
    if (!a || !b) return DN_ENOTFOUND;
    if ((r = dn_folder_load(s, a)) || (r = dn_folder_load(s, b))) return r;
    if ((r = op_move(s, a, back ? c->toid : c->id, b, &nid))) return r;
    if (back) c->id = nid; else c->toid = nid;
    return DN_OK;
  }
  if (!(f = dn_folder_get(s, c->folder))) return DN_ENOTFOUND;
  {
    int r = dn_folder_load(s, f);
    if (r) return r;
  }
  if (c->kind == UN_FLAGS) return op_flags(s, f, c->id, v, ~v & ~(u32)MF_GONE);
  if (c->kind == UN_CATS) return dn_msg_set_cats(s, f, c->id, v);
  return dn_msg_set_due(s, f, c->id, v);
}
int un_undo(UnStack *u, DnStore *s)
{
  UnStep *st;
  int i, r = DN_OK;
  if (!un_can_undo(u)) return DN_EINVAL;
  st = &u->s[u->done - 1];
  for (i = st->n - 1; i >= 0; i--) { int e = apply(s, &st->c[i], 1); if (e && !r) r = e; }
  u->done--;
  return r;
}
int un_redo(UnStack *u, DnStore *s)
{
  UnStep *st;
  int i, r = DN_OK;
  if (!un_can_redo(u)) return DN_EINVAL;
  st = &u->s[u->done];
  for (i = 0; i < st->n; i++) { int e = apply(s, &st->c[i], 0); if (e && !r) r = e; }
  u->done++;
  return r;
}
void un_forget_folder(UnStack *u, u32 folder)
{
  int i, k;
  for (i = 0; i < u->n; i++) {
    for (k = 0; k < u->s[i].n; k++) if (u->s[i].c[k].folder == folder || (u->s[i].c[k].kind == UN_MOVE && u->s[i].c[k].to == folder)) break;
    if (k < u->s[i].n) {
      /* that step and everything after it */
      int j;
      for (j = i; j < u->n; j++) drop(&u->s[j]);
      u->n = i; if (u->done > i) u->done = i;
      return;
    }
  }
}
