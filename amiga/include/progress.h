/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* How far screentape-mp4 is. The window has this public port; the program finds it and writes
 * the numbers there. No messages are sent, so neither of them ever waits for the other. */
#ifndef PROGRESS_H
#define PROGRESS_H

#include <exec/ports.h>

#define PROGRESS_PORT    "SCREENTAPE.PROGRESS"
#define PROGRESS_UNKNOWN 0xFFFFFFFFUL

struct Progress {
    struct MsgPort port;
    struct Task *worker;                /* only this one may write; NULL: nobody */
    volatile ULONG percent;
    volatile ULONG left;                /* seconds, or PROGRESS_UNKNOWN */
};

#endif
