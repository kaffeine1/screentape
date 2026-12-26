/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Pixels of a graphics card screen as packed RGB: cgx.s on AmigaOS 3, os4/cgx.c on AmigaOS 4. */
#ifndef CGX_H
#define CGX_H

#include <exec/types.h>
#include <graphics/rastport.h>

#ifdef __amigaos4__
#define CGX_LIBRARY "graphics.library"          /* it has all of this since V54 */
#define CGX_VERSION 54
#define CGX_NEEDED  "needs graphics.library 54"
void cgx_forget(void);          /* frees what reading keeps between two frames */
#else
#define CGX_LIBRARY "cybergraphics.library"
#define CGX_VERSION 40
#define CGX_NEEDED  "needs cybergraphics.library 40"
#define cgx_forget() ((void)0)
#endif

#define CYBRMATTR_DEPTH      0x80000007UL
#define CYBRMATTR_ISCYBERGFX 0x80000008UL
#define RECTFMT_RGB          0

ULONG cgx_ReadPixelArray(APTR dst, ULONG dx, ULONG dy, ULONG mod, struct RastPort *rp,
                         ULONG sx, ULONG sy, ULONG w, ULONG h, ULONG fmt);
ULONG cgx_WritePixelArray(APTR src, ULONG sx, ULONG sy, ULONG mod, struct RastPort *rp,
                          ULONG dx, ULONG dy, ULONG w, ULONG h, ULONG fmt);
ULONG cgx_GetCyberMapAttr(struct BitMap *bm, ULONG attr);

#endif
