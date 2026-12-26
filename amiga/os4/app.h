/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What view.c and pview.c of ReAction share. */
#ifndef APP_H
#define APP_H

/* Opens the guide at this page and does not wait. */
enum Page { PAGE_WINDOW, PAGE_PLAYER };
void show_help(enum Page p);

#endif
