/* Reads a window of the Workbench screen and keeps the rows that changed. */
#include <exec/memory.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <string.h>
#include "btsrec.h"

#define CYBRMATTR_ISCYBERGFX 0x80000008UL
#define RECTFMT_RGB          0

ULONG cgx_ReadPixelArray(APTR dst, ULONG dx, ULONG dy, ULONG mod, struct RastPort *rp,
                         ULONG sx, ULONG sy, ULONG w, ULONG h, ULONG fmt);
ULONG cgx_GetCyberMapAttr(struct BitMap *bm, ULONG attr);

struct Library *CyberGfxBase;
struct ring video_ring;

/* The part of the window that is on the screen. */
static BOOL find_window(struct Video *v, const char *title)
{
    struct Window *w;
    LONG x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    ULONG lock = LockIBase(0);

    for (w = v->screen->FirstWindow; w; w = w->NextWindow)
        if (w->Title && !strcmp((const char *)w->Title, title)) {
            x0 = w->LeftEdge;
            y0 = w->TopEdge;
            x1 = x0 + w->Width;
            y1 = y0 + w->Height;
            break;
        }
    UnlockIBase(lock);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > v->screen->Width) x1 = v->screen->Width;
    if (y1 > v->screen->Height) y1 = v->screen->Height;
    if (x1 <= x0 || y1 <= y0)
        return FALSE;
    v->x = x0;
    v->y = y0;
    v->w = x1 - x0;
    v->h = y1 - y0;
    return TRUE;
}

const char *video_open(struct Video *v, const char *title, ULONG bytes)
{
    ULONG size;
    UBYTE *buf;

    CyberGfxBase = OpenLibrary((CONST_STRPTR)"cybergraphics.library", 40);
    if (!CyberGfxBase)
        return "needs cybergraphics.library 40";
    v->screen = LockPubScreen((CONST_STRPTR)"Workbench");
    if (!v->screen)
        return "no Workbench screen";
    if (!cgx_GetCyberMapAttr(v->screen->RastPort.BitMap, CYBRMATTR_ISCYBERGFX))
        return "the Workbench screen is not an RTG screen";
    if (!find_window(v, title))
        return "window not found on the Workbench screen";

    size = (ULONG)v->w * v->h * 3;
    v->frame_max = bts_frame_max(v->w, v->h);
    v->cur = AllocVec(size, MEMF_FAST);
    v->prev = AllocVec(size, MEMF_FAST | MEMF_CLEAR);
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

void video_frame(struct Video *v)
{
    ULONG t = clock_now(), n;
    UBYTE *p = ring_reserve(&video_ring, v->frame_max), *old;

    if (!p) {
        v->lost++;              /* prev stays, so the next frame has these changes too */
        return;
    }
    cgx_ReadPixelArray(v->cur, 0, 0, (ULONG)v->w * 3, &v->screen->RastPort,
                       v->x, v->y, v->w, v->h, RECTFMT_RGB);
    v->frames++;
    n = bts_frame(p, t, v->cur, v->prev, v->w, v->h);
    if (!n) {
        ring_cancel(&video_ring, p);
        return;
    }
    ring_shrink(&video_ring, p, n);
    ring_commit(p, BTS_VIDEO);
    old = v->prev;
    v->prev = v->cur;
    v->cur = old;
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
