/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* BTS2 file format, writer side (docs/formato.md).
 * Portable: no Amiga includes, so the tests can run it on the Mac. */
#ifndef BTS2_H
#define BTS2_H

#include <stdint.h>

#define BTS_VERSION     2
#define BTS_HEADER_SIZE 32

#define BTS_AUDIO 0x41554449UL  /* 'AUDI' */
#define BTS_VIDEO 0x56494445UL  /* 'VIDE' */
#define BTS_DONE  0x444f4e45UL  /* 'DONE' */

#define BTS_AUDIO_HEAD 32       /* before the samples in an AUDI chunk */
#define BTS_DONE_SIZE  24

void bts_header(uint8_t *out, uint32_t w, uint32_t h, uint32_t eclock);

void bts_audio_head(uint8_t *out, uint32_t tick, uint32_t type, uint32_t freq,
                    uint32_t volume, uint32_t position, uint32_t link,
                    uint32_t request, uint32_t port);

/* Largest VIDE data for a picture of this size. */
uint32_t bts_frame_max(uint32_t w, uint32_t h);

/* Writes VIDE data: for every row that differs from prev, the part from the
 * first to the last changed pixel, packed if that is smaller. Returns its size, 0 if nothing changed. */
uint32_t bts_frame(uint8_t *out, uint32_t tick, const uint8_t *cur,
                   const uint8_t *prev, uint32_t w, uint32_t h);

/* A whole DONE chunk, with its 8 bytes of head. */
void bts_done(uint8_t out[8 + BTS_DONE_SIZE], uint32_t tick, uint32_t frames,
              uint32_t frames_lost, uint32_t blocks, uint32_t blocks_lost);

#endif
