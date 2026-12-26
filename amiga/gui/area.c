/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The user draws an area with the mouse. A window without borders covers the whole screen
 * and shows a copy of it: so nothing of ours stays on the screen, and no other program is
 * blocked while the user thinks. */
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/layers.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/layers.h>
#include <stdio.h>
#include <string.h>
#include "gui.h"

#define COPY   0xC0             /* minterm */
#define KEY_ESC 27
#define LINE   2                /* a dark and a light line, one of them is always visible */
#define MARGIN 4

#ifdef __amigaos4__             /* not see-through, whatever the user likes for windows, and above the docks */
#define COVER WA_StayTop, TRUE, WA_Opaqueness, 255, WA_OverrideOpaqueness, TRUE, WA_DropShadows, FALSE,
#else
#define COVER
#endif

ULONG area_signal;

static struct Window *win;
static struct BitMap *copy;     /* the screen as it was */
static struct DrawInfo *dri;
static struct Area frame;       /* what is drawn, width 0: nothing */
static WORD x0, y0;             /* where the button went down */
static BOOL dragging;
static WORD bar_top, bar_height;

static void restore(WORD x, WORD y, WORD w, WORD h)
{
    BltBitMapRastPort(copy, x, y, win->RPort, x, y, w, h, COPY);
}

static void erase_frame(void)
{
    const struct Area *a = &frame;

    if (!a->width)
        return;
    if (a->width <= 2 * LINE || a->height <= 2 * LINE)
        restore(a->left, a->top, a->width, a->height);
    else {
        restore(a->left, a->top, a->width, LINE);
        restore(a->left, a->top + a->height - LINE, a->width, LINE);
        restore(a->left, a->top, LINE, a->height);
        restore(a->left + a->width - LINE, a->top, LINE, a->height);
    }
}

static void box(WORD pen, WORD x1, WORD y1, WORD x2, WORD y2)
{
    if (x2 < x1 || y2 < y1)
        return;
    SetAPen(win->RPort, dri->dri_Pens[pen]);
    Move(win->RPort, x1, y1);
    Draw(win->RPort, x2, y1);
    Draw(win->RPort, x2, y2);
    Draw(win->RPort, x1, y2);
    Draw(win->RPort, x1, y1);
}

static void draw_frame(void)
{
    WORD right = frame.left + frame.width - 1, bottom = frame.top + frame.height - 1;

    if (!frame.width)
        return;
    box(SHADOWPEN, frame.left, frame.top, right, bottom);
    box(SHINEPEN, frame.left + 1, frame.top + 1, right - 1, bottom - 1);
}

/* A line of text like the title of the screen. */
static void draw_bar(void)
{
    struct RastPort *rp = win->RPort;
    struct TextExtent extent;
    char size[40];
    const char *s = text(T_DRAG);
    WORD text_top = bar_top + (bar_height - rp->TxHeight) / 2, text_end = text_top + rp->TxHeight;
    ULONG n;

    if (dragging) {
        sprintf(size, "%ld x %ld", (long)frame.width, (long)frame.height);
        s = size;
    }
    n = TextFit(rp, (CONST_STRPTR)s, strlen(s), &extent, NULL, 1, win->Width - 2 * MARGIN, bar_height);
    SetABPenDrMd(rp, dri->dri_Pens[BARDETAILPEN], dri->dri_Pens[BARBLOCKPEN], JAM2);
    Move(rp, MARGIN, text_top + rp->TxBaseline);
    Text(rp, (CONST_STRPTR)s, n);
    /* what is left of a longer text, and the space around this one */
    SetAPen(rp, dri->dri_Pens[BARBLOCKPEN]);
    RectFill(rp, rp->cp_x, bar_top, win->Width - 1, bar_top + bar_height - 1);
    RectFill(rp, 0, bar_top, MARGIN - 1, bar_top + bar_height - 1);
    RectFill(rp, 0, bar_top, win->Width - 1, text_top - 1);
    RectFill(rp, 0, text_end, win->Width - 1, bar_top + bar_height - 1);
}

/* It goes to the bottom when the pointer is at the top. */
static void place_bar(void)
{
    WORD top = win->MouseY < bar_height ? win->Height - bar_height : 0;

    if (top != bar_top) {
        restore(0, bar_top, win->Width, bar_height);
        bar_top = top;
        draw_frame();
    }
}

static void set_frame(const struct Area *a)
{
    erase_frame();
    if (a)
        frame = *a;
    else
        frame.width = 0;
    draw_frame();
}

/* Only the damaged part can be drawn here, so the bar must stay where it is. */
static void refresh(void)
{
    BeginRefresh(win);
    restore(0, 0, win->Width, win->Height);
    draw_frame();
    draw_bar();
    EndRefresh(win, TRUE);
}

BOOL area_open(const struct Area *old)
{
    struct Screen *s = LockPubScreen(NULL);

    if (!s)
        return FALSE;
    ScreenToFront(s);
    dri = GetScreenDrawInfo(s);
    copy = AllocBitMap(s->Width, s->Height, GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH), BMF_MINPLANES,
                       s->RastPort.BitMap);
    if (copy && dri) {
        BltBitMap(s->RastPort.BitMap, 0, 0, copy, 0, 0, s->Width, s->Height, COPY, 0xFF, NULL);
        WaitBlit();
        win = OpenWindowTags(NULL, WA_PubScreen, (ULONG)s, WA_Left, 0, WA_Top, 0,
                             WA_Width, s->Width, WA_Height, s->Height,
                             WA_Borderless, TRUE, WA_Activate, TRUE, WA_SimpleRefresh, TRUE,
                             WA_BackFill, (ULONG)LAYERS_NOBACKFILL, WA_RMBTrap, TRUE, WA_ReportMouse, TRUE,
                             COVER WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_VANILLAKEY
                                       | IDCMP_INACTIVEWINDOW | IDCMP_REFRESHWINDOW,
                             TAG_DONE);
    }
    if (!win) {
        if (dri)
            FreeScreenDrawInfo(s, dri);
        dri = NULL;
        FreeBitMap(copy);
        copy = NULL;
    }
    UnlockPubScreen(NULL, s);           /* now the window keeps it open */
    if (!win)
        return FALSE;

    area_signal = 1UL << win->UserPort->mp_SigBit;
    SetFont(win->RPort, dri->dri_Font);
    bar_height = win->RPort->TxHeight + 4;
    if (bar_height <= win->WScreen->BarHeight)          /* hide the title of the screen */
        bar_height = win->WScreen->BarHeight + 1;
    bar_top = 0;
    dragging = FALSE;
    frame = *old;
    restore(0, 0, win->Width, win->Height);
    draw_frame();
    place_bar();
    draw_bar();
    /* a screen larger than the display can be scrolled away from it */
    ScreenPosition(win->WScreen, SPOS_MAKEVISIBLE, 0, bar_top,
                   MARGIN + TextLength(win->RPort, (CONST_STRPTR)text(T_DRAG), strlen(text(T_DRAG))),
                   bar_top + bar_height - 1);
    return TRUE;
}

void area_close(void)
{
    struct Screen *s;

    if (!win)
        return;
    s = win->WScreen;
    WaitBlit();
    FreeScreenDrawInfo(s, dri);
    CloseWindow(win);
    FreeBitMap(copy);
    win = NULL;
    copy = NULL;
    dri = NULL;
    area_signal = 0;
}

int area_poll(struct Area *a)
{
    struct IntuiMessage *m;
    struct Area now;
    BOOL moved = FALSE;
    int end = AREA_NOTHING;

    while (win && end == AREA_NOTHING && (m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
        ULONG class = m->Class;
        UWORD code = m->Code;
        WORD x = m->MouseX, y = m->MouseY;

        ReplyMsg((struct Message *)m);
        switch (class) {
        case IDCMP_MOUSEMOVE:
            moved = TRUE;
            break;
        case IDCMP_MOUSEBUTTONS:
            if (code == SELECTDOWN) {
                x0 = x;
                y0 = y;
                dragging = moved = TRUE;
            } else if (code == SELECTUP && dragging) {
                dragging = FALSE;
                if (area_between(&now, x0, y0, x, y, win->Width, win->Height)) {
                    *a = now;
                    end = AREA_DONE;
                } else {                /* only a click */
                    set_frame(NULL);
                    moved = TRUE;
                }
            } else if (code == MENUDOWN)
                end = AREA_CANCELLED;
            break;
        case IDCMP_VANILLAKEY:
            if (code == KEY_ESC)
                end = AREA_CANCELLED;
            break;
        case IDCMP_INACTIVEWINDOW:      /* another window gets the end of the drag */
            if (dragging) {
                dragging = FALSE;
                set_frame(NULL);
                moved = TRUE;
            }
            break;
        case IDCMP_REFRESHWINDOW:
            refresh();
            moved = TRUE;
            break;
        }
    }
    if (moved && end == AREA_NOTHING) {         /* once for all the moves that were waiting */
        if (dragging) {
            area_between(&now, x0, y0, win->MouseX, win->MouseY, win->Width, win->Height);
            set_frame(&now);
        }
        place_bar();
        draw_bar();
    }
    return end;
}
