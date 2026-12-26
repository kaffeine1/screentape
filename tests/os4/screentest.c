/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Which way of reading the screen is right and which is fast, on this AmigaOS 4 machine.
 * Keep the hands off the mouse while it runs (a few seconds, two windows open and close). */
#include <graphics/blitattr.h>
#include <graphics/control.h>
#include <graphics/gfx.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include "cgx.h"

#define ROUNDS 5
#define SIDE   200

static double seconds(void)
{
    struct timeval t;

    gettimeofday(&t, NULL);
    return t.tv_sec + t.tv_usec / 1e6;
}

static struct Window *patch_window(struct Screen *s, LONG x, LONG y, ULONG opaque, ULONG colour)
{
    struct Window *w = OpenWindowTags(NULL, WA_PubScreen, s, WA_Left, x, WA_Top, y, WA_Width, SIDE,
        WA_Height, SIDE, WA_Borderless, TRUE, WA_StayTop, TRUE, WA_Opaqueness, opaque,
        WA_OverrideOpaqueness, TRUE, WA_DropShadows, FALSE, TAG_DONE);

    if (w)
        RectFillColor(w->RPort, 0, 0, SIDE - 1, SIDE - 1, colour);
    return w;
}

static ULONG at(const UBYTE *p, LONG w, LONG x, LONG y)
{
    p += (y * w + x) * 3;
    return (ULONG)p[0] << 16 | p[1] << 8 | p[2];
}

/* The points of the picture that differ: 0 for a still picture means the methods agree. */
static ULONG differ(const UBYTE *a, const UBYTE *b, ULONG n)
{
    ULONG i, d = 0;

    for (i = 0; i < n; i++, a += 3, b += 3)
        d += a[0] != b[0] || a[1] != b[1] || a[2] != b[2];
    return d;
}

static void speed(const char *name, double t, ULONG bytes)
{
    printf("  %-44s %7.1f ms  %7.1f MB/s of screen\n", name, t * 1000 / ROUNDS, bytes / 1e6 * ROUNDS / t);
}

static void blit_speed(struct BitMap *screen, ULONG w, ULONG h, ULONG chunk, BOOL private, BOOL vram_first)
{
    ULONG bytes = w * h * GetBitMapAttr(screen, BMA_BYTESPERPIXEL), row = bytes / h, y, n, i;
    ULONG depth = GetBitMapAttr(screen, BMA_DEPTH), rows = chunk ? chunk / row : h;
    struct BitMap *b = private
        ? AllocBitMapTags(w, h, depth, BMATags_PixelFormat, GetBitMapAttr(screen, BMA_PIXELFORMAT),
                          BMATags_UserPrivate, TRUE, BMATags_Alignment, 64, TAG_DONE)
        : AllocBitMapTags(w, h, depth, BMATags_Friend, screen, TAG_DONE);
    struct BitMap *v = vram_first ? AllocBitMapTags(w, h, depth, BMATags_Friend, screen, TAG_DONE) : NULL;
    char name[60];
    double t = seconds();

    if (b && (v || !vram_first)) {
        for (i = 0; i < ROUNDS; i++) {
            if (v)
                BltBitMapTags(BLITA_Source, screen, BLITA_Dest, v, BLITA_Width, w, BLITA_Height, h, TAG_DONE);
            for (y = 0; y < h; y += n) {
                n = h - y < rows ? h - y : rows;
                BltBitMapTags(BLITA_Source, v ? v : screen, BLITA_Dest, b, BLITA_SrcY, y, BLITA_DestY, y,
                              BLITA_Width, w, BLITA_Height, n, TAG_DONE);
            }
            WaitBlit();
        }
        snprintf(name, sizeof(name), "blit%s to %s, %lu KB at once", v ? " in the card," : "",
                 private ? "private memory" : "a friend bitmap", (unsigned long)(chunk ? chunk : bytes) >> 10);
        speed(name, seconds() - t, bytes);
    }
    if (b) FreeBitMap(b);
    if (v) FreeBitMap(v);
}

int main(int argc, char **argv)
{
    struct Screen *s = LockPubScreen(argc > 1 ? argv[1] : NULL);
    struct Library *g = OpenLibrary("graphics.library", 0);
    struct Window *a, *b;
    struct BitMap *bm;
    ULONG comp = 0, format, w, h, bpp, i, value = 0;
    LONG x = 100, y = 100, mx, my;
    UBYTE *one, *two, *raw;
    double t;

    if (!s)
        return 20;
    bm = s->RastPort.BitMap;
    w = s->Width;
    h = s->Height;
    format = GetBitMapAttr(bm, BMA_PIXELFORMAT);
    bpp = GetBitMapAttr(bm, BMA_BYTESPERPIXEL);
    if (!GetScreenAttr(s, SA_Compositing, &comp, sizeof(comp)))
        comp = 2;
    printf("graphics %d.%d  screen %lux%lu  RTG %lu  depth %lu  format %lu  bytes %lu  compositing %lu  layer %p\n",
           g->lib_Version, g->lib_Revision, w, h, GetBitMapAttr(bm, BMA_ISRTG), GetBitMapAttr(bm, BMA_DEPTH),
           format, bpp, comp, s->RastPort.Layer);
    GraphicsControlTags(GCTRL_GetUseDMA, &value, TAG_DONE);
    printf("DMA preference (BOOL in the upper half) %08lx, screen and rastport bitmap the same: %d\n", value,
           s->ViewPort.RasInfo && s->ViewPort.RasInfo->BitMap == bm);
    CloseLibrary(g);
    one = AllocVecTags(w * h * 3, AVT_Type, MEMF_SHARED, AVT_Alignment, 64, TAG_DONE);
    two = AllocVecTags(w * h * 3, AVT_Type, MEMF_SHARED, AVT_Alignment, 64, TAG_DONE);
    raw = AllocVecTags(w * h * 4 + 64, AVT_Type, MEMF_SHARED, AVT_Alignment, 64, TAG_DONE);
    if (!one || !two || !raw || bpp < 2)
        goto end;

    /* 1. Is it what the user sees? Red opaque, half of it under blue at 50 %. */
    a = patch_window(s, x, y, 255, 0xFFFF0000);
    b = patch_window(s, x + SIDE / 2, y, 128, 0xFF0000FF);
    Delay(50);
    ReadPixelArray(&s->RastPort, 0, 0, one, 0, 0, w * 3, PIXF_R8G8B8, w, h);
    printf("only red %06lx (FF0000)  blue over red %06lx (800080 or so with compositing, 0000FF without)\n",
           at(one, w, x + 20, y + 100), at(one, w, x + SIDE / 2 + 20, y + 100));
    if (a) {
        ReadPixelArray(a->RPort, 0, 0, two, 0, 0, SIDE * 3, PIXF_R8G8B8, SIDE, SIDE);
        printf("through the window's rastport, the covered part: %06lx\n", at(two, SIDE, SIDE / 2 + 20, 100));
    }
    cgx_ReadPixelArray(two, 0, 0, w * 3, &s->RastPort, 0, 0, w, h, RECTFMT_RGB);
    printf("ReadPixelArray and the blit differ in %lu points (0, or a clock that moved)\n", differ(one, two, w * h));
    cgx_ReadPixelArray(two, 0, 0, w * 3, &s->RastPort, 0, 0, w, h, RECTFMT_RGB);
    cgx_ReadPixelArray(one, 0, 0, w * 3, &s->RastPort, 33, 17, 301, 211, RECTFMT_RGB);
    for (i = value = 0; i < 211; i++)
        value += differ(one + i * w * 3, two + ((i + 17) * w + 33) * 3, 301);
    printf("odd area: %lu points differ\n", value);
    if (b) CloseWindow(b);
    if (a) CloseWindow(a);

    /* 2. The pointer: a window of one colour under it. */
    mx = s->MouseX;
    my = s->MouseY;
    x = mx - SIDE / 2;
    y = my - SIDE / 2;
    a = patch_window(s, x < 0 ? 0 : x, y < 0 ? 0 : y, 255, 0xFF00FF00);
    Delay(50);
    if (a) {
        ULONG other = 0;

        for (i = 0; i < 2; i++) {
            if (i)
                cgx_ReadPixelArray(one, 0, 0, SIDE * 3, &s->RastPort, a->LeftEdge, a->TopEdge, SIDE, SIDE, 0);
            else
                ReadPixelArray(&s->RastPort, a->LeftEdge, a->TopEdge, one, 0, 0, SIDE * 3, PIXF_R8G8B8, SIDE, SIDE);
            for (other = 0, value = 0; value < SIDE * SIDE; value++)
                other += at(one, SIDE, value % SIDE, value / SIDE) != at(one, SIDE, 0, 0);
            printf("pointer, %s: %lu points are not the window's (0: it is a sprite of the card)\n",
                   i ? "blit" : "ReadPixelArray", other);
        }
        CloseWindow(a);
    }

    /* 3. How fast. */
    printf("whole screen, %d times:\n", ROUNDS);
#define TIME(name, call) for (t = seconds(), i = 0; i < ROUNDS; i++) call; speed(name, seconds() - t, w * h * bpp)
    TIME("ReadPixelArray, packed RGB", ReadPixelArray(&s->RastPort, 0, 0, one, 0, 0, w * 3, PIXF_R8G8B8, w, h));
    TIME("packed RGB, buffer not aligned", ReadPixelArray(&s->RastPort, 0, 0, raw + 4, 0, 0, w * 3, PIXF_R8G8B8, w, h));
    TIME("ReadPixelArray, format of the screen", ReadPixelArray(&s->RastPort, 0, 0, raw, 0, 0, w * bpp, format, w, h));
    TIME("the same, buffer not aligned", ReadPixelArray(&s->RastPort, 0, 0, raw + 4, 0, 0, w * bpp, format, w, h));
    blit_speed(bm, w, h, 0, TRUE, FALSE);
    blit_speed(bm, w, h, 0x40000, TRUE, FALSE);
    blit_speed(bm, w, h, 0x40000, TRUE, TRUE);
    blit_speed(bm, w, h, 0, FALSE, FALSE);
    TIME("cgx.c: copy in the card, then packed RGB", cgx_ReadPixelArray(one, 0, 0, w * 3, &s->RastPort, 0, 0, w, h, 0));
end:
    cgx_forget();
    FreeVec(one);
    FreeVec(two);
    FreeVec(raw);
    UnlockPubScreen(NULL, s);
    return 0;
}
