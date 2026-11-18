/*
 * picdt.c - a picture's bytes (PNG, JPEG, GIF, ILBM ...: whatever datatypes the system has) made
 * into a bitmap for a screen, at most maxw x maxh (made smaller with BitMapScale, its shape kept),
 * for the composer's pictures (editmui.c) and the reading pane's (readmui.c). The bytes go through a
 * file in T: (DTST_MEMORY is only V44's), which is deleted again. Only pictures that are part of a
 * message are shown: nothing is fetched. After Easel's amiga/dtload.c (the datatypes calls).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include <stdio.h>
#include <exec/types.h>
#include <dos/dos.h>
#include <graphics/gfx.h>
#include <graphics/scale.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>
#define DataTypesBase pic_DataTypesBase
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/datatypes.h>
#include <clib/alib_protos.h>
#include "picdt.h"

struct Library *pic_DataTypesBase;
static int serial;

int pic_image(struct Screen *scr, const void *data, unsigned long n, long maxw, long maxh, PicImg *out)
{
  char name[40];
  BPTR fh;
  Object *o;
  struct BitMap *bm = NULL;
  struct BitMapHeader *bmh = NULL;
  long w, h, dw, dh;
  int ok = 0;
  memset(out, 0, sizeof *out);
  if (!scr || !data || n < 8 || n > 8L * 1024 * 1024 || maxw < 8 || maxh < 8) return 0;
  if (!pic_DataTypesBase && !(pic_DataTypesBase = OpenLibrary((STRPTR)"datatypes.library", 39))) return 0;
  sprintf(name, "T:Dispatch-pic%d.tmp", ++serial & 0xFF);
  if (!(fh = Open((STRPTR)name, MODE_NEWFILE))) return 0;
  if (Write(fh, (APTR)data, (LONG)n) != (LONG)n) { Close(fh); DeleteFile((STRPTR)name); return 0; }
  Close(fh);
  o = NewDTObject((APTR)name, DTA_SourceType, DTST_FILE, DTA_GroupID, GID_PICTURE, PDTA_Screen, (ULONG)scr,
                  PDTA_Remap, TRUE, OBP_Precision, PRECISION_IMAGE, TAG_DONE);
  if (o) {
    struct gpLayout gl;
    memset(&gl, 0, sizeof gl);
    gl.MethodID = DTM_PROCLAYOUT;
    gl.gpl_Initial = 1;
    DoDTMethodA(o, NULL, NULL, (Msg)&gl);
    GetDTAttrs(o, PDTA_BitMapHeader, (ULONG)&bmh, PDTA_DestBitMap, (ULONG)&bm, TAG_DONE);
    if (!bm) GetDTAttrs(o, PDTA_BitMap, (ULONG)&bm, TAG_DONE);
    if (bm && bmh && bmh->bmh_Width > 0 && bmh->bmh_Height > 0) {
      w = bmh->bmh_Width; h = bmh->bmh_Height;
      dw = w; dh = h;
      if (dw > maxw) { dh = dh * maxw / dw; dw = maxw; }
      if (dh > maxh) { dw = dw * maxh / dh; dh = maxh; }
      if (dw < 1) dw = 1;
      if (dh < 1) dh = 1;
      out->bm = AllocBitMap((ULONG)dw, (ULONG)dh, GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH), BMF_CLEAR, scr->RastPort.BitMap);
      if (out->bm) {
        if (dw == w && dh == h) BltBitMap(bm, 0, 0, out->bm, 0, 0, (WORD)w, (WORD)h, 0xC0, 0xFF, NULL);
        else {
          struct BitScaleArgs a;
          memset(&a, 0, sizeof a);
          a.bsa_SrcWidth = (UWORD)w; a.bsa_SrcHeight = (UWORD)h;
          a.bsa_XSrcFactor = (UWORD)w; a.bsa_XDestFactor = (UWORD)dw;
          a.bsa_YSrcFactor = (UWORD)h; a.bsa_YDestFactor = (UWORD)dh;
          a.bsa_SrcBitMap = bm; a.bsa_DestBitMap = out->bm;
          BitMapScale(&a);
        }
        WaitBlit();
        out->w = dw; out->h = dh;
        ok = 1;
      }
    }
    DisposeDTObject(o);
  }
  DeleteFile((STRPTR)name);
  return ok;
}

void pic_image_free(PicImg *p)
{
  if (p->bm) { WaitBlit(); FreeBitMap(p->bm); }
  memset(p, 0, sizeof *p);
}

void pic_exit(void)
{
  if (pic_DataTypesBase) { CloseLibrary(pic_DataTypesBase); pic_DataTypesBase = NULL; }
}
