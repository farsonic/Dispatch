/*
 * pt.h - the way Dispatch's protocols (imap.c, smtp.c, pop3.c, http.c) are written as state
 * machines that the MUI loop can step with a zero timeout: a "protothread" (after Adam Dunkels'
 * protothreads, the idea only) is a function with a switch on a saved line number, so it can
 * return DN_EAGAIN in the middle of a dialogue and carry on there at the next call. Nothing kept
 * in local variables survives a return: state lives in the protocol's struct.
 *
 *   int step(S *s, int t) {
 *     int r;
 *     PT_BEGIN(s->lc);
 *     PT_CALL(s->lc, r, read_reply(s, t));    returns DN_EAGAIN until read_reply gives something else
 *     if (r) goto fail;
 *     PT_END(s->lc);
 *     return DN_OK;
 *   }
 *
 * One PT_CALL per source line (the line number is the label). C99, and vbcc takes it (a switch
 * whose case labels sit inside loops is ordinary C: Duff's device).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef DN_PT_H
#define DN_PT_H

#define PT_BEGIN(lc) switch (lc) { case 0:
#define PT_CALL(lc, r, expr) (lc) = __LINE__; /* fall through */ case __LINE__: if (((r) = (expr)) == DN_EAGAIN) return DN_EAGAIN
#define PT_END(lc) default: break; } (lc) = 0
/* leave early (done): the next call starts from the top */
#define PT_EXIT(lc) do { (lc) = 0; return DN_OK; } while (0)

#endif
