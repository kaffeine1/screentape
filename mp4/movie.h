/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* From a recording to an MP4 file. */
#ifndef MOVIE_H
#define MOVIE_H

#include "recording.h"

struct Summary {
    uint32_t pictures, seconds, bytes;
    int sound, complete;
};

/* If it fails, nothing is left of `to`. */
enum Error  movie_make(const char *from, const char *to, struct Summary *s);
/* NULL for OK; for E_FILE the system knows more, see file_error. */
const char *movie_error(enum Error e);

#endif
