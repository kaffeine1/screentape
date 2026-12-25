/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Reads a window, an area or a whole public screen, and keeps what changed. */
#include <exec/memory.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/layers.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <string.h>
#include "screentape.h"

#define CYBRMATTR_DEPTH      0x80000007UL
#define CYBRMATTR_ISCYBERGFX 0x80000008UL
#define RECTFMT_RGB          0

ULONG cgx_ReadPixelArray(APTR dst, ULONG dx, ULONG dy, ULONG mod, struct RastPort *rp,
                         ULONG sx, ULONG sy, ULONG w, ULONG h, ULONG fmt);
ULONG cgx_GetCyberMapAttr(struct BitMap *bm, ULONG attr);

struct Library *CyberGfxBase;
struct ring video_ring;

/* Finds the window by its title, the frontmost one first... */
static struct Window *find_window(struct Video *v, const char *pattern)
{
    static UBYTE parsed[256];
    struct Window *w, *found = NULL;
    struct Layer *l;

    if (ParsePatternNoCase((CONST_STRPTR)pattern, parsed, sizeof(parsed)) < 0)
        return NULL;
    /* This lock alone keeps the windows open: closing one removes its layer. Never
     * together with LockIBase(), Intuition takes the two in the other order. */
    LockLayerInfo(&v->screen->LayerInfo);
    Forbid();                   /* the titles belong to other programs */
    for (l = v->screen->LayerInfo.top_layer; l && !found; l = l->back)
        if ((w = l->Window) && w->Title && MatchPatternNoCase(parsed, w->Title))
            found = w;
    Permit();
    UnlockLayerInfo(&v->screen->LayerInfo);
    return found;
}

/* ...and where it is now. FALSE if it is gone. */
static BOOL locate(struct Video *v, LONG *w, LONG *h)
{
    struct Window *win;
    ULONG lock = LockIBase(0);

    for (win = v->screen->FirstWindow; win && win != v->window; win = win->NextWindow)
        ;
    if (win) {
        v->x = win->LeftEdge;
        v->y = win->TopEdge;
        *w = win->Width;
        *h = win->Height;
    }
    UnlockIBase(lock);
    return win != NULL;
}

const char *video_open(struct Video *v, const struct Source *src, ULONG bytes)
{
    LONG w, h;
    UBYTE *buf;

    CyberGfxBase = OpenLibrary((CONST_STRPTR)"cybergraphics.library", 40);
    if (!CyberGfxBase)
        return "needs cybergraphics.library 40";
    v->screen = LockPubScreen((CONST_STRPTR)src->pubscreen);
    if (!v->screen)
        return "no public screen with that name";
    if (!cgx_GetCyberMapAttr(v->screen->RastPort.BitMap, CYBRMATTR_ISCYBERGFX))
        return "this is not an RTG screen";
    /* With a palette ReadPixelArray() gives a wrong picture and no error. */
    if (cgx_GetCyberMapAttr(v->screen->RastPort.BitMap, CYBRMATTR_DEPTH) <= 8)
        return "needs a screen with more than 256 colours";
    if (src->window) {
        if (!(v->window = find_window(v, src->window)) || !locate(v, &w, &h))
            return "no window with that title on the screen";
    } else {
        v->x = src->left;
        v->y = src->top;
        if (v->x < 0 || v->y < 0 || src->width < 0 || src->height < 0
            || v->x >= v->screen->Width || v->y >= v->screen->Height)
            return "that area is not on the screen";
        w = v->screen->Width - v->x;
        h = v->screen->Height - v->y;
        if (src->width && src->width < w)
            w = src->width;
        if (src->height && src->height < h)
            h = src->height;
    }
    v->w = w;
    v->h = h;

    v->size = (ULONG)v->w * v->h * 3;
    v->frame_max = bts_frame_max(v->w, v->h);
    v->cur = AllocVec(v->size, MEMF_FAST);
    v->prev = AllocVec(v->size, MEMF_FAST | MEMF_CLEAR);
    /* Three whole frames at least, or a slow disk would cost frames at once. */
    if (bytes < v->frame_max * 3)
        bytes = v->frame_max * 3;
    while (!(buf = AllocVec(bytes, MEMF_FAST | MEMF_CLEAR)) && bytes / 2 > v->frame_max + 8)
        bytes /= 2;
    ring_init(&video_ring, buf, bytes);
    if (!buf || !v->cur || !v->prev)
        return "not enough fast memory";
    return NULL;
}

/* A moved window is followed. What is off the screen, or missing because the
 * window became smaller, is black. */
static BOOL grab(struct Video *v)
{
    LONG w = v->w, h = v->h, dx = 0, dy = 0;

    if (v->window && !locate(v, &w, &h))
        return FALSE;
    if (w > v->w) w = v->w;
    if (h > v->h) h = v->h;
    if (v->x < 0) dx = -v->x;
    if (v->y < 0) dy = -v->y;
    if (v->x + w > v->screen->Width) w = v->screen->Width - v->x;
    if (v->y + h > v->screen->Height) h = v->screen->Height - v->y;
    w -= dx;
    h -= dy;
    if (w < v->w || h < v->h)
        memset(v->cur, 0, v->size);
    if (w > 0 && h > 0)
        cgx_ReadPixelArray(v->cur, dx, dy, (ULONG)v->w * 3, &v->screen->RastPort,
                           v->x + dx, v->y + dy, w, h, RECTFMT_RGB);
    return TRUE;
}

BOOL video_frame(struct Video *v)
{
    ULONG t = clock_now(), n;
    UBYTE *p = ring_reserve(&video_ring, v->frame_max), *old;

    if (!p) {
        v->lost++;              /* prev stays, so the next frame has these changes too */
        return TRUE;
    }
    if (!grab(v)) {
        ring_cancel(&video_ring, p);
        return FALSE;
    }
    v->frames++;
    n = bts_frame(p, t, v->cur, v->prev, v->w, v->h);
    if (!n) {
        ring_cancel(&video_ring, p);
        return TRUE;
    }
    ring_shrink(&video_ring, p, n);
    ring_commit(p, BTS_VIDEO);
    old = v->prev;
    v->prev = v->cur;
    v->cur = old;
    return TRUE;
}

void video_close(struct Video *v)
{
    FreeVec(video_ring.buf);
    video_ring.buf = NULL;
    FreeVec(v->cur);
    FreeVec(v->prev);
    if (v->screen)
        UnlockPubScreen(NULL, v->screen);
    if (CyberGfxBase)
        CloseLibrary(CyberGfxBase);
    CyberGfxBase = NULL;
}
