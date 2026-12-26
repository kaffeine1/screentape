/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The main window, as control.c sees it. Each toolkit has a view.c that does this: the look, the keys,
 * the help and the menu are its own business, what they mean is not. Only control.c calls it;
 * the player needs view_hidden() and view_screen().
 *
 * The texts are those of the catalogue, with its marks: \33b is bold, \33n is normal again, \n a new
 * line. Everything is copied before a function returns. */
#ifndef VIEW_H
#define VIEW_H

#include <exec/types.h>
#include <intuition/screens.h>
#include "logic.h"

#define PATH_SIZE 256
#define NAME_SIZE 27            /* with .dat it fits into the 30 of old filesystems */
#define NO_ENTRY  (-1)
#define STATUS_SIZE 4000        /* of the longest text for view_status(), with the 0 */
#define GAUGE_SIZE  120         /* the same for view_gauge() */

/* What can be greyed out, up to G_VIDEO in the order in which this is done. */
enum Widget {
    G_LIST, G_DRAW,
    G_DRAWER, G_NAME,                   /* strings; G_DRAWER with its button for the requester */
    G_QUALITY, G_LENGTH, G_STOP_KEY,    /* choices: T_LIGHT..., T_UNTIL_STOP..., stop_keys */
    G_VIDEO,                            /* a check mark, set at the start */
    G_RECORD, G_STOP, G_PLAY, G_OPEN,
    G_MENU_PLAY, G_MENU_VIDEO,          /* items of the menu */
    G_NONE
};

/* What the user did. */
enum Event {
    EV_NONE,
    EV_RECORD, EV_STOP, EV_DRAW, EV_PLAY, EV_OPEN,      /* the buttons */
    EV_SELECT,          /* another line is active, or none, by the user, view_list_end() or
                         * view_list_select(); once too often does no harm */
    EV_CHOSEN,          /* a double click or Return in the list, Return in the name */
    EV_KEY,             /* another stop key */
    EV_PLAY_FILE, EV_VIDEO, EV_ABOUT,                   /* the menu */
    EV_CLOSE,           /* the close gadget, Quit in the menu, or somebody else wants us to end */
    EV_AGAIN,           /* the program was started a second time */
    EV_SHOWN,           /* the window was hidden and is back, by the user or by view_show() */
    EV_VIEW             /* from here on the view has its own, which it does not return */
};

/* Opens the window, with the settings of the last time. `drawer` is where recordings go if there are
 * none; stop_keys ends with NULL and must stay. FALSE: it did not work. If the toolkit is missing the
 * user has been told. view_close() is needed in any case. */
BOOL view_open(const char *drawer, const char *const *stop_keys);
void view_close(void);
void view_save_settings(void);  /* the strings and the choices, but not the name, for the next time */

/* The next event, or EV_NONE; never waits. *sigs: at the call the signals that have arrived, or 0;
 * afterwards those to wait for, or 0: call it again before waiting, there may be more. */
enum Event view_event(ULONG *sigs);

const char *view_string(enum Widget g);         /* never NULL; good until the gadget changes */
void view_set_string(enum Widget g, const char *s);
ULONG view_choice(enum Widget g);               /* from 0; G_VIDEO: 0 or 1 */
void view_enable(enum Widget g, BOOL on);
/* It gets the keys. G_NONE: no gadget, then the cursor keys go to the list. */
void view_focus(enum Widget g);
BOOL view_has_focus(enum Widget g);

void view_status(const char *s);                /* the message; from its first line */
/* The bar in place of the button Record, or the button again. Nothing else moves. */
void view_busy(BOOL on);
/* What the bar says, and how full it is. In this text %% is one %, and there is no other %. */
void view_gauge(const char *s, ULONG value, ULONG max);

/* The list: a title, which can be cut, and at the right the size. Changes are made between begin and
 * end; the lines that are not named stay as they are, and the list does not scroll. */
void view_list_begin(void);
void view_list_remove(int i);
void view_list_set(int i, const char *title, const char *size);
void view_list_insert(int i, const char *title, const char *size);
void view_list_end(int active);                 /* makes this line the active one; NO_ENTRY: none */
void view_list_select(int i);                   /* the same without other changes */
int  view_list_active(void);                    /* or NO_ENTRY */

void view_hide(void);           /* the windows go, an icon stays */
void view_show(void);           /* back, and in front of everything, also if they were not hidden */
BOOL view_hidden(void);
BOOL view_force_quit(void);     /* with EV_CLOSE: no question may be asked */
struct Screen *view_screen(void);       /* of the open window; NULL: there is no open window */
/* FALSE: a bad moment to change gadgets just because time has passed. Leave it for the next time. */
BOOL view_calm(void);

/* A requester. In `buttons` | separates them, _ is before the key and * before the one for Return.
 * 1 for the first, 2 for the second..., 0 for the last one. Returns when it is answered. */
LONG view_ask(const char *buttons, const char *s);
/* The window About, with the logo beside the text. It may return before the user has closed it. */
void view_about(const char *s);
/* The user chooses a recording, at first in the drawer of G_DRAWER; meanwhile the windows sleep.
 * `result` has PATH_SIZE bytes. FALSE: nothing chosen. */
BOOL view_ask_file(char *result, const char *pattern);
/* The requester of G_DRAWER is open while everything else goes on. FALSE if the view waits for it. */
BOOL view_requester_open(void);

#endif
