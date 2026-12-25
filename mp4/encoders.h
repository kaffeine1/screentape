/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The two encoders, each with only what is needed here. */
#ifndef ENCODERS_H
#define ENCODERS_H

#include "recording.h"

/* h264.c: H.264 with minih264 */
struct H264;
struct H264 *h264_open(uint32_t width, uint32_t height);        /* even; NULL: no memory */
/* Takes the touched parts of p over and clears touched. Returns how many macroblocks really are
 * different now. */
uint32_t h264_take(struct H264 *h, struct Picture *p);
/* Encodes what was taken since the last time. The data, NAL units after 00 00 00 01, is valid
 * until the next call. 0: error. */
uint32_t h264_encode(struct H264 *h, int key, const uint8_t **data);
void h264_close(struct H264 *h);

/* aac.c: AAC-LC with vo-aacenc */
#define AAC_FRAME 1024          /* samples */
#define AAC_DELAY 1600          /* the first sample comes out after so many */
#define AAC_MAX   2048          /* bytes of a frame */
struct Aac;
struct Aac *aac_open(uint32_t rate, uint32_t channels);         /* NULL: no memory */
/* AAC_FRAME samples; out has room for AAC_MAX. Returns the size, 0: error. */
uint32_t aac_encode(struct Aac *a, int16_t *pcm, uint8_t *out);
void aac_close(struct Aac *a);

#endif
