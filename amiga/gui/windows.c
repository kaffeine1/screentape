/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <string.h>
#include "gui.h"

static void read_entry(struct Entry *e, struct Window *w)
{
    memset(e, 0, sizeof(*e));           /* control.c compares them */
    e->window = w;
    e->width = w->Width;
    e->height = w->Height;
    if (w->Title)
        strncpy(e->title, (const char *)w->Title, sizeof(e->title) - 1);
}

int windows_read(struct Entry *list)
{
    struct Screen *s = LockPubScreen(NULL);
    struct Task *me = FindTask(NULL);
    struct Window *w;
    ULONG lock;
    int n = FIRST_WINDOW;

    if (!s)
        return 0;
    memset(list, 0, sizeof(*list) * MAX_WINDOWS);
    list[SCREEN_ENTRY].width = s->Width;
    list[SCREEN_ENTRY].height = s->Height;
    lock = LockIBase(0);
    Forbid();                   /* the titles belong to other programs */
    for (w = s->FirstWindow; w && n < MAX_WINDOWS; w = w->NextWindow) {
        if (!w->Title || !*w->Title || (w->UserPort && w->UserPort->mp_SigTask == me))
            continue;
        read_entry(&list[n++], w);
    }
    Permit();
    UnlockIBase(lock);
    UnlockPubScreen(NULL, s);
    return n;
}

BOOL windows_front(struct Entry *e)
{
    struct Screen *s = LockPubScreen(NULL);
    struct Window *w;
    ULONG lock;

    if (!s)
        return FALSE;
    lock = LockIBase(0);
    for (w = s->FirstWindow; w && w != e->window; w = w->NextWindow)
        ;
    Forbid();                   /* between the two locks nobody can close it */
    UnlockIBase(lock);
    if (w) {
        read_entry(e, w);
        WindowToFront(w);
        ActivateWindow(w);
    }
    Permit();
    UnlockPubScreen(NULL, s);
    return w != NULL;
}
