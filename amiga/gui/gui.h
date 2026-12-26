/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Interfaces between the Amiga modules of the GUI. */
#ifndef GUI_H
#define GUI_H

#include <exec/types.h>
#include <intuition/intuition.h>
#include "logic.h"

/* windows.c: what can be recorded on the default public screen */
#define MAX_WINDOWS 64
enum { SCREEN_ENTRY, AREA_ENTRY, FIRST_WINDOW };       /* places in the list; the area only if there is one */
struct Entry {
    struct Window *window;      /* only compared; NULL for the screen and the area */
    BOOL is_area;
    WORD width, height;
    char title[160];            /* longer than the pattern that make_command() makes */
};
/* The screen comes first, then the place for the area, which stays empty. Returns the number
 * of entries, 0 without a screen. */
int  windows_read(struct Entry *list);
/* Brings it to the front, makes it active and reads its title again. FALSE if it has been
 * closed. */
BOOL windows_front(struct Entry *e);

/* area.c: the user draws an area of the default public screen with the mouse */
extern ULONG area_signal;       /* signal mask: call area_poll(). 0 while it is closed */
enum { AREA_NOTHING, AREA_DONE, AREA_CANCELLED };
/* Takes a picture of the screen: our own windows must be gone. Shows the old area if its
 * width is not 0. FALSE: not enough memory. */
BOOL area_open(const struct Area *old);
int  area_poll(struct Area *a);         /* changes a only with AREA_DONE */
void area_close(void);                  /* harmless when it is not open */

/* engine.c: runs one of our programs in a process of its own */
enum Program { RECORDER, VIDEO_MAKER };
extern ULONG engine_signal;     /* signal mask: call engine_poll() */
struct EngineEnd {
    LONG rc;                    /* of the program, or -1: it could not be started */
    LONG error;                 /* then the IoErr() code */
};
BOOL engine_open(void);
void engine_close(void);        /* not while it runs */
const char *engine_find(enum Program p);        /* its path, or NULL */
/* The arguments must stay until it ends. */
BOOL engine_start(enum Program p, const char *program, const char *arguments);
/* Of VIDEO_MAKER: percent done, and how many seconds are left or PROGRESS_UNKNOWN. */
ULONG engine_progress(ULONG *left);
void engine_stop(void);         /* like CTRL-C; harmless when nothing runs */
BOOL engine_poll(struct EngineEnd *end);        /* TRUE once, when it has ended */
void engine_output(char *buf, LONG size);       /* what it printed; deletes the file */

/* player.c: shows a recording in a window of its own, see pview.h */
extern ULONG player_signal;     /* signal mask, 0 while it is closed */
/* FALSE: it does not work, and the user knows. The screen is the one of the main window. */
BOOL player_open(const char *file, struct Screen *screen);
void player_close(void);        /* harmless when it is not open */
/* Goes on with it. Call it after every event; TRUE: again as soon as possible, without waiting. */
BOOL player_poll(void);

/* open.c */
BOOL open_drawer(const char *dir);      /* FALSE: there is nothing that can show it */

/* control.c */
#define TITLE "ScreenTape"
extern const char version[];            /* the $VER string */
void tell(enum Text format, const char *arg);           /* a requester with one button */

#endif
