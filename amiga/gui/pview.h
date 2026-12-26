/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The window of the player: player.c decides, the pview.c of each toolkit shows. The window has a frame
 * for the picture, buttons to play, pause and stop, a slider and the time. It goes away with the main
 * window when that is hidden, and must be back when view_hidden() is false again and pview_poll() has
 * been called: an open player without a window is closed. */
#ifndef PVIEW_H
#define PVIEW_H

#include <exec/types.h>
#include <graphics/rastport.h>
#include <intuition/screens.h>

/* ---- pview.c, called by player.c ---- */

/* Signal mask: call player_poll(). 0 if the events come with those of the main window, and while there
 * is no window. */
extern ULONG pview_signal;

/* Makes the window, not open yet, for a picture of this size. The slider goes from 0 to `steps`, at
 * least 1. The title must stay until pview_close(). FALSE: no memory; pview_close() is not needed, but
 * harmless. */
BOOL pview_create(const char *title, ULONG width, ULONG height, ULONG steps);
BOOL pview_open(void);          /* on the screen of the main window, near it; the slider gets the keys */
void pview_close(void);         /* and frees everything; harmless when there is nothing */
BOOL pview_visible(void);       /* the window is open */
void pview_poll(void);          /* takes the events that wait and gives them to player_note() */
void pview_show(void);          /* calls player_draw() for what has changed, before it returns.
                                 * Nothing while there is no open window. */
/* These two also before pview_open(). */
void pview_slider(ULONG value); /* without a note; often the same value again */
void pview_time(const char *s); /* "0:05 / 1:20", at most "000:00 / 000:00"; it is copied */

/* ---- player.c, called by pview.c ---- */

/* These three are allowed at any time, also inside a method of the toolkit: they never call pview.c. */

enum Note { NOTE_PLAY = 1, NOTE_PAUSE, NOTE_STOP, NOTE_TOGGLE, NOTE_SLIDER, NOTE_CLOSE };
/* The user pressed a button, the space bar (NOTE_TOGGLE) or the close gadget, or moved the slider to
 * `value`. player_poll() does the rest. */
void player_note(enum Note note, ULONG value);
/* The window opens on this screen: each time, before the first player_draw(). NULL: it does not. */
void player_on_screen(struct Screen *screen);
/* Draws the picture with its corner at x, y, or only what has changed. */
void player_draw(struct RastPort *rp, WORD x, WORD y, BOOL all);

#endif
