/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "bts2.h"
#include "bytes.h"
#include <string.h>

void bts_header(uint8_t *out, uint32_t w, uint32_t h, uint32_t eclock)
{
    out = put32(out, 0x42545332UL);     /* 'BTS2' */
    out = put32(out, BTS_VERSION);
    out = put32(out, w);
    out = put32(out, h);
    out = put32(out, eclock);
    memset(out, 0, 12);
}

void bts_audio_head(uint8_t *out, uint32_t tick, uint32_t type, uint32_t freq,
                    uint32_t volume, uint32_t position, uint32_t link,
                    uint32_t request, uint32_t port)
{
    out = put32(out, tick);
    out = put32(out, type);
    out = put32(out, freq);
    out = put32(out, volume);
    out = put32(out, position);
    out = put32(out, link);
    out = put32(out, request);
    put32(out, port);
}

uint32_t bts_frame_max(uint32_t w, uint32_t h)
{
    return 8 + h * (8 + ALIGN4(w * 3));
}

/* Whole pixels, packed like PackBits: a byte c, then
 *   c < 128:  c + 1 different pixels
 *   c >= 128: one pixel, repeated c - 126 times (2 to 129)
 * Returns the packed size, or 0 if it would not be smaller than n * 3. */
static uint32_t pack(uint8_t *out, const uint8_t *px, uint32_t n)
{
    const uint8_t *end = px + n * 3;
    uint8_t *p = out, *limit = out + n * 3, *lit = 0;

#define SAME(a, b) ((a)[0] == (b)[0] && (a)[1] == (b)[1] && (a)[2] == (b)[2])
    while (px < end) {
        const uint8_t *q = px + 3;
        while (q < end && SAME(q, px) && q - px < 129 * 3)
            q += 3;
        if (limit - p <= 4)             /* room for one control byte and pixel */
            return 0;
        if (q - px > 3) {
            *p++ = (uint8_t)((q - px) / 3 + 126);
            lit = 0;
        } else if (lit && *lit < 127)
            ++*lit;
        else {
            lit = p;
            *p++ = 0;
        }
        *p++ = px[0];
        *p++ = px[1];
        *p++ = px[2];
        px = q;
    }
    return (uint32_t)(p - out);
#undef SAME
}

uint32_t bts_frame(uint8_t *out, uint32_t tick, const uint8_t *cur,
                   const uint8_t *prev, uint32_t w, uint32_t h)
{
    uint32_t row = w * 3, y, changed = 0;
    uint8_t *p = out + 8;

    for (y = 0; y < h; y++, cur += row, prev += row) {
        uint32_t a = 0, b = row, n, packed;
        if (!memcmp(cur, prev, row))
            continue;
        while (cur[a] == prev[a])
            a++;
        while (cur[b - 1] == prev[b - 1])
            b--;
        a /= 3;                         /* bytes to whole pixels */
        b = (b + 2) / 3;
        n = (b - a) * 3;
        p = put16(p, y);
        p = put16(p, a);
        p = put16(p, b - a);
        packed = pack(p + 2, cur + a * 3, b - a);
        p = put16(p, packed);
        if (packed)
            n = packed;
        else
            memcpy(p, cur + a * 3, n);
        for (p += n; n & 3; n++)
            *p++ = 0;
        changed++;
    }
    if (!changed)
        return 0;
    put32(put32(out, tick), changed);
    return (uint32_t)(p - out);
}

void bts_done(uint8_t out[8 + BTS_DONE_SIZE], uint32_t tick, uint32_t frames,
              uint32_t frames_lost, uint32_t blocks, uint32_t blocks_lost)
{
    out = put32(out, BTS_DONE);
    out = put32(out, BTS_DONE_SIZE);
    out = put32(out, tick);
    out = put32(out, frames);
    out = put32(out, frames_lost);
    out = put32(out, blocks);
    out = put32(out, blocks_lost);
    put32(out, 0);
}
