/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Reads a recording, BTS1 or BTS2 (docs/formato.md). The same rules as host/screentape/parse.py. */
#ifndef RECORDING_H
#define RECORDING_H

#include <stdint.h>
#include "io.h"

/* Why something did not work; the texts are in movie.c. */
enum Error {
    OK, E_FILE, E_MEMORY, E_NOT_RECORDING, E_VERSION, E_DAMAGED, E_NO_PICTURES, E_STOPPED, E_TOO_BIG,
    E_SIZE, E_SAME, E_ENCODER
};

#define NONE 0xFFFFFFFFUL       /* no block, no segment */

/* One block of sound, and what segments.c finds out about it. */
struct Block {
    uint32_t tick;              /* when it was sent */
    uint32_t type, freq;        /* AHI */
    int32_t  volume;            /* 16.16 */
    uint32_t position;          /* 16.16, 0x8000 = centre */
    uint32_t link, request;     /* 0: none, or not known (BTS1) */
    uint32_t at, bytes;         /* the samples in the file */
    uint32_t played;            /* samples that are heard */
    uint32_t next;              /* block that follows in the same sound */
    uint32_t reused;            /* 1: its request had ended after end_samples of this sound */
    uint32_t end_samples, end_before;           /* end_before: previous block with reused */
};

struct Recording {
    struct File *file;
    uint32_t size, pos;         /* of the file */
    uint32_t version, width, height;
    uint32_t rate;              /* ticks a second */
    int      complete;          /* 0: it was cut off */
    double   duration;          /* seconds */
    uint32_t frames;            /* taken, also those without a change */
    uint32_t updates;           /* changes of the picture in the file */
    uint32_t last_update;       /* tick */
    uint32_t video_at;          /* first of them */
    struct Block *blocks;
    uint32_t block_count, block_room;
};

/* duration is set only if complete; otherwise segments_make() does it. */
enum Error recording_open(struct Recording *r, const char *name);
void       recording_close(struct Recording *r);
/* All n bytes from this place, or 0. */
int        read_at(struct Recording *r, uint32_t at, void *buf, uint32_t n);

/* The picture, 3 bytes a pixel, and which macroblocks (16x16) an update may have changed. */
struct Picture {
    uint32_t width, height;     /* of the recording */
    uint32_t stride;            /* pixels in a row of rgb */
    uint32_t mb_width, mb_height;
    uint8_t *rgb, *touched;     /* touched: one byte for each macroblock */
};

/* Goes through the updates in order. */
struct Reader {
    struct Recording *r;
    uint32_t at;                /* of the next chunk */
    uint32_t left;              /* updates that are still to come */
    uint8_t *buf;
    uint32_t buf_at, buf_fill;
};
enum Error reader_open(struct Reader *v, struct Recording *r);
/* When the next one was taken, without drawing it. Like reader_next(), only while left is not 0.
 * Passes over `most` chunks of sound; *found is 0 if there are more: then call it again. */
enum Error reader_peek(struct Reader *v, uint32_t *tick, uint32_t most, int *found);
/* Draws the next one. Call it only while left is not 0. */
enum Error reader_next(struct Reader *v, struct Picture *p, uint32_t *tick);
void       reader_rewind(struct Reader *v);     /* the first one is the next again */
void       reader_close(struct Reader *v);

#endif
