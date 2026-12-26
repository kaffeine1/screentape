/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What cgx.s does on AmigaOS 3, with graphics.library 54. The format is always RECTFMT_RGB.
 *
 * Reading video memory with the CPU is very slow (tens of MB per second). A blit into a bitmap in
 * normal memory, in the format of the screen, is what the drivers can do with DMA; the change to
 * packed RGB is then done here. If anything is unusual, ReadPixelArray() does the whole work. */
#include <graphics/blitattr.h>
#include <graphics/gfx.h>
#include <proto/graphics.h>
#include "cgx.h"

#define CHUNK 0x40000UL         /* bytes in one blit: other programs can draw in between */

static struct BitMap *copy;     /* user private: it never moves */
static UBYTE *copy_base;
static ULONG copy_row, copy_w, copy_h, copy_format;

void cgx_forget(void)
{
    if (copy)
        FreeBitMap(copy);
    copy = NULL;
    copy_w = copy_h = 0;
}

static BOOL four_bytes(ULONG format)
{
    return format >= PIXF_A8R8G8B8 && format <= PIXF_B8G8R8A8;
}

static BOOL ready(struct BitMap *screen, ULONG w, ULONG h)
{
    ULONG format = GetBitMapAttr(screen, BMA_PIXELFORMAT), real = PIXF_NONE;
    APTR lock;

    if (!four_bytes(format))
        return FALSE;
    if (w <= copy_w && h <= copy_h && copy_format == format)
        return copy != NULL;            /* also remembers that it did not work */
    cgx_forget();
    copy_w = w;
    copy_h = h;
    copy_format = format;
    copy = AllocBitMapTags(w, h, GetBitMapAttr(screen, BMA_DEPTH), BMATags_PixelFormat, format,
                           BMATags_UserPrivate, TRUE, BMATags_Alignment, 64, TAG_DONE);
    if (!copy)
        return FALSE;
    copy_base = NULL;
    lock = LockBitMapTags(copy, LBM_BaseAddress, &copy_base, LBM_BytesPerRow, &copy_row,
                          LBM_PixelFormat, &real, TAG_DONE);
    if (lock)
        UnlockBitMap(lock);
    if (lock && copy_base && real == format)
        return TRUE;
    FreeBitMap(copy);
    copy = NULL;
    return FALSE;
}

static BOOL fetch(struct BitMap *screen, ULONG x, ULONG y, ULONG w, ULONG h)
{
    ULONG rows = CHUNK / copy_row, at, n;

    if (!rows)
        rows = 1;
    for (at = 0; at < h; at += n) {
        n = h - at < rows ? h - at : rows;
        if (BltBitMapTags(BLITA_Source, screen, BLITA_Dest, copy, BLITA_SrcX, x, BLITA_SrcY, y + at,
                          BLITA_DestY, at, BLITA_Width, w, BLITA_Height, n, TAG_DONE) != -1)
            return FALSE;
    }
    WaitBlit();
    return TRUE;
}

/* first: the byte of a pixel where the colours begin; back: blue comes first */
static void to_rgb(UBYTE *d, const UBYTE *s, ULONG n, int first, BOOL back)
{
    int r = first + (back ? 2 : 0), b = first + (back ? 0 : 2);

    for (; n--; s += 4, d += 3) {
        d[0] = s[r];
        d[1] = s[first + 1];
        d[2] = s[b];
    }
}

ULONG cgx_ReadPixelArray(APTR dst, ULONG dx, ULONG dy, ULONG mod, struct RastPort *rp,
                         ULONG sx, ULONG sy, ULONG w, ULONG h, ULONG fmt)
{
    UBYTE *d = (UBYTE *)dst + dy * mod + dx * 3;
    ULONG y;

    (void)fmt;
    /* Without a layer the coordinates are those of the bitmap: always so for a screen. */
    if (rp->Layer || !ready(rp->BitMap, w, h) || !fetch(rp->BitMap, sx, sy, w, h)) {
        ReadPixelArray(rp, sx, sy, dst, dx, dy, mod, PIXF_R8G8B8, w, h);
        return w * h;
    }
    for (y = 0; y < h; y++, d += mod)
        to_rgb(d, copy_base + y * copy_row, w,
               copy_format == PIXF_A8R8G8B8 || copy_format == PIXF_A8B8G8R8,
               copy_format == PIXF_A8B8G8R8 || copy_format == PIXF_B8G8R8A8);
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
