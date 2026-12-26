/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Plays a recording: the same pictures and sound that go into the video, but nothing has to be
 * encoded and decoded, so that every Amiga that can record can show it too. This part needs no
 * Amiga; the window, the sound and the clock are in amiga/gui/player.c. */
#ifndef PLAY_H
#define PLAY_H

#include "mix.h"

struct Play {
    struct Recording r;
    struct Mixer m;             /* m.channels 0: there is no sound */
    struct Reader v;
    struct Picture p;           /* touched: what must be shown again; play_shown() clears it */
    uint32_t length;            /* milliseconds */
    uint32_t half;              /* ticks: a picture was there already before it was taken */
    uint32_t drawn;             /* tick of the last update in p */
    uint32_t next;              /* tick of the next one, valid if peeked */
    uint8_t  peeked;
};

/* On an error play_close() is still needed. */
enum Error play_open(struct Play *w, const char *name);
void play_close(struct Play *w);

/* Draws into p what the recording shows at this time; going back starts again from the first
 * picture. Stops after about `budget` milliseconds: then *more is 1 and it must be called again. */
enum Error play_to(struct Play *w, uint32_t time, uint32_t budget, int *more);
/* 0xFFFFFFFF: there is no other picture. Otherwise when it is due, in milliseconds. */
enum Error play_next(struct Play *w, uint32_t *time);
void play_shown(struct Play *w);

/* The sound from this time on. */
void play_sound_seek(struct Play *w, uint32_t time);
/* The next n samples, silent after the end. After an error the next ones are still the same. */
enum Error play_sound(struct Play *w, int16_t *out, uint32_t n);

/* The smallest of 1, 2, 4... with which the picture fits. */
uint32_t play_scale(const struct Play *w, uint32_t width, uint32_t height);
/* A row of `count` macroblocks made smaller, 3 bytes a pixel, 16 / scale lines of `stride` bytes.
 * scale: 2, 4, 8 or 16. */
void play_shrink(const struct Play *w, uint32_t mb_x, uint32_t mb_y, uint32_t count, uint32_t scale,
                 uint8_t *out, uint32_t stride);

#endif
