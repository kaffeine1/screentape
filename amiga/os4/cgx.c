/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What cgx.s does on AmigaOS 3, with graphics.library 54. The format is always RECTFMT_RGB. */
#include <graphics/gfx.h>
#include <proto/graphics.h>
#include "cgx.h"

#define STRIP 30000             /* pixels read at once: 4 ms on a Sam460 */

static struct BitMap *copy;     /* in the memory of the card */
static ULONG copy_w, copy_h;

void cgx_forget(void)
{
    if (copy)
        FreeBitMap(copy);
    copy = NULL;
    copy_w = copy_h = 0;
}

static BOOL ready(struct BitMap *screen, ULONG w, ULONG h)
{
    if (w > copy_w || h > copy_h) {
        cgx_forget();
        copy_w = w;
        copy_h = h;
        copy = AllocBitMapTags(w, h, GetBitMapAttr(screen, BMA_DEPTH), BMATags_Friend, screen, TAG_DONE);
    }
    return copy != NULL;                /* also remembers that it did not work */
}

/* Reading the memory of the card is slow: a quarter of a second for 1920x1080 on a Sam460, and a blit to
 * normal memory is no faster. A copy inside the card takes 1 ms, so we read from one: then the whole
 * picture is of the same moment. */
ULONG cgx_ReadPixelArray(APTR dst, ULONG dx, ULONG dy, ULONG mod, struct RastPort *rp,
                         ULONG sx, ULONG sy, ULONG w, ULONG h, ULONG fmt)
{
    struct RastPort still;
    ULONG y, n, rows = 1 + STRIP / w;

    (void)fmt;
    /* Without a layer the coordinates are those of the bitmap: always so for a screen. */
    if (!rp->Layer && ready(rp->BitMap, w, h)) {
        BltBitMap(rp->BitMap, sx, sy, copy, 0, 0, w, h, 0xC0, 0xFF, NULL);
        InitRastPort(&still);
        still.BitMap = copy;
        rp = &still;
        sx = sy = 0;
    }
    for (y = 0; y < h; y += n) {
        n = h - y < rows ? h - y : rows;
        ReadPixelArray(rp, sx, sy + y, dst, dx, dy + y, mod, PIXF_R8G8B8, w, n);
    }
    return w * h;
}

ULONG cgx_WritePixelArray(APTR src, ULONG sx, ULONG sy, ULONG mod, struct RastPort *rp,
                          ULONG dx, ULONG dy, ULONG w, ULONG h, ULONG fmt)
{
    (void)fmt;
    WritePixelArray(src, sx, sy, mod, PIXF_R8G8B8, rp, dx, dy, w, h);
    return w * h;
}

ULONG cgx_GetCyberMapAttr(struct BitMap *bm, ULONG attr)
{
    return GetBitMapAttr(bm, attr == CYBRMATTR_ISCYBERGFX ? BMA_ISRTG : BMA_DEPTH);
}
