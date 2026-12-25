/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Ring buffer whose content is already in file format: a row of chunks
 *
 *     id, length, data padded to 8
 *
 * so the disk writer can write long pieces of it without copying.
 *
 * Any number of producers, also in different tasks: ring_reserve() makes room,
 * the producer fills the data at leisure, ring_commit() hands it over. Chunks
 * leave in the order of their reservation. One consumer. */
#ifndef RING_H
#define RING_H

#include <stdint.h>

struct ring {
    uint8_t *buf;
    uint32_t cap;               /* multiple of 8 */
    uint32_t head, tail, used;
    uint32_t lost;              /* reservations that did not fit */
    uint32_t peak;              /* highest used */
};

void ring_init(struct ring *r, uint8_t *buf, uint32_t cap);

/* Data area for a chunk of up to len bytes, or NULL if there is no room. */
uint8_t *ring_reserve(struct ring *r, uint32_t len);

/* data is what ring_reserve() returned; id must not be 0. */
void ring_commit(uint8_t *data, uint32_t id);

/* Makes the newest reservation smaller. Only when producer and consumer are the
 * same task, as for the video. */
void ring_shrink(struct ring *r, uint8_t *data, uint32_t len);

/* Takes the newest reservation back. Same condition. */
void ring_cancel(struct ring *r, uint8_t *data);

/* Longest run of finished chunks at the head, at most max bytes unless the
 * first chunk alone is longer. Returns its size, 0 if there is none. */
uint32_t ring_peek(struct ring *r, uint8_t **run, uint32_t max);

/* Frees what ring_peek() returned. */
void ring_release(struct ring *r, uint32_t n);

#endif
