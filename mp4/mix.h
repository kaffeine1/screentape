/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* From the recorded sound blocks to one track that fits the pictures. This is
 * host/screentape/mix.py step by step, where the reasons are explained; tests/test_mp4.py checks
 * that both give the same samples. */
#ifndef MIX_H
#define MIX_H

#include "recording.h"

/* Blocks that follow each other without a gap. */
struct Segment {
    double   start;             /* seconds */
    double   speed;             /* true samples a second / freq */
    uint32_t freq, length;      /* samples in all */
    uint32_t first, last;       /* blocks */
    uint32_t last_reused;       /* last block with reused, or NONE */
    uint32_t begin, end;        /* where it is in the track; set by mixer_open() */
    uint8_t  waits;             /* starts with a block linked to one we do not know */
};

struct Voice;

struct Mixer {
    struct Recording *r;
    struct Segment *segs;       /* in the order of begin after mixer_open() */
    uint32_t seg_count, next;   /* next: the first one that has not begun */
    uint32_t rate, channels;    /* of the track; channels 0: there is no sound */
    uint32_t total, at;         /* samples */
    struct Voice *voices;       /* the ones that are heard now */
    int32_t *sum;
    int32_t  loud;              /* 0, or the largest value: it is too loud and must be reduced */
    uint8_t  quick;             /* set before mixer_open(): do not look for it, cut what is too loud */
};

/* Bytes of one sample with all channels, 0 if the AHI type is not known. */
uint32_t sample_size(uint32_t type);

double     time_of(const struct Segment *s, uint32_t samples);
/* Finds out what follows what. Sets r->duration if the recording was cut off. */
enum Error segments_make(struct Mixer *m, struct Recording *r);
/* Chooses rate and channels and gets ready to read. rate 0: as good as the recording needs. */
enum Error mixer_open(struct Mixer *m, uint32_t rate, uint32_t channels);
#define MIX_PIECE 1024
/* The next n samples, at most MIX_PIECE; after the end of the track they are silent. */
enum Error mixer_read(struct Mixer *m, int16_t *out, uint32_t n);
void mixer_seek(struct Mixer *m, uint32_t at);  /* the sample that mixer_read() gives next */
void mixer_close(struct Mixer *m);

#endif
