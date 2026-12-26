/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "play.h"

#define LONGEST 43200.0         /* seconds, as in movie.c */
#define FOREVER 0xFFFFFFFFUL
#define CHUNKS  8               /* of sound to pass over before looking at the clock */
#define LARGEST 0x10000000UL    /* pixels: 768 MB, and no product below overflows */

enum Error play_open(struct Play *w, const char *name)
{
    struct Picture *p = &w->p;
    uint32_t mbs;
    double step;
    enum Error e;

    memset(w, 0, sizeof(*w));
    if ((e = recording_open(&w->r, name)) || (e = segments_make(&w->m, &w->r)))
        return e;
    if (w->r.duration > LONGEST)
        return E_DAMAGED;
    if (!w->r.updates && !w->r.frames)
        return E_NO_PICTURES;
    w->length = (uint32_t)(w->r.duration * 1000 + 0.5);
    /* The same rule as in movie.c. */
    step = w->r.frames ? w->r.duration / w->r.frames : 0;
    if (!w->r.complete && step > 0.05)
        step = 0.05;
    w->half = (uint32_t)(step / 2 * w->r.rate);
    p->width = w->r.width;
    p->height = w->r.height;
    p->mb_width = (p->width + 15) >> 4;
    p->mb_height = (p->height + 15) >> 4;
    p->stride = p->mb_width * 16;
    mbs = p->mb_width * p->mb_height;
    if (mbs > LARGEST / 256)
        return E_SIZE;
    if (!(p->rgb = mem_get(mbs * 768)) || !(p->touched = mem_get(mbs)))
        return E_MEMORY;
    memset(p->touched, 1, mbs);
    w->m.quick = 1;
    if ((e = mixer_open(&w->m, 0, 0)))
        return e;
    if (!w->m.total)
        w->m.channels = 0;
    return reader_open(&w->v, &w->r);
}

void play_close(struct Play *w)
{
    reader_close(&w->v);
    mixer_close(&w->m);
    recording_close(&w->r);
    mem_free(w->p.rgb);
    mem_free(w->p.touched);
    memset(w, 0, sizeof(*w));
}

/* ---- the pictures ---- */

static uint32_t to_ticks(const struct Play *w, uint32_t time)
{
    unsigned long long t = (unsigned long long)time * w->r.rate / 1000 + w->half;

    return t > FOREVER ? FOREVER : (uint32_t)t;
}

/* *more: it has not found the next one yet. */
static enum Error peek(struct Play *w, int *more)
{
    int found = 1;
    enum Error e = OK;

    if (!w->peeked && w->v.left && !(e = reader_peek(&w->v, &w->next, CHUNKS, &found)))
        w->peeked = (uint8_t)found;
    *more = !found;
    return e;
}

enum Error play_next(struct Play *w, uint32_t *time)
{
    enum Error e;
    int more;

    do
        e = peek(w, &more);
    while (!e && more);
    *time = FOREVER;
    if (!e && w->peeked) {
        uint32_t t = w->next > w->half ? w->next - w->half : 0;

        /* rounded up, so that it is due at this time */
        *time = (uint32_t)(((unsigned long long)t * 1000 + w->r.rate - 1) / w->r.rate);
    }
    return e;
}

enum Error play_to(struct Play *w, uint32_t time, uint32_t budget, int *more)
{
    uint32_t until = to_ticks(w, time), begin = milliseconds();
    enum Error e;

    if (w->drawn > until) {
        memset(w->p.rgb, 0, w->p.stride * w->p.mb_height * 16 * 3);
        memset(w->p.touched, 1, w->p.mb_width * w->p.mb_height);
        reader_rewind(&w->v);
        w->drawn = 0;
        w->peeked = 0;
    }
    for (;;) {
        if ((e = peek(w, more)))
            return e;
        if (!*more && (!w->peeked || w->next > until))
            return OK;
        if (milliseconds() - begin >= budget) {
            *more = 1;
            return OK;
        }
        if (*more)
            continue;
        w->peeked = 0;
        if ((e = reader_next(&w->v, &w->p, &w->drawn)))
            return e;
    }
}

void play_shown(struct Play *w)
{
    memset(w->p.touched, 0, w->p.mb_width * w->p.mb_height);
}

/* ---- the sound ---- */

void play_sound_seek(struct Play *w, uint32_t time)
{
    mixer_seek(&w->m, (uint32_t)((unsigned long long)time * w->m.rate / 1000));
}

enum Error play_sound(struct Play *w, int16_t *out, uint32_t n)
{
    enum Error e = OK;
    uint32_t piece, from = w->m.at;

    for (; n && !e; n -= piece, out += piece * w->m.channels) {
        piece = n < MIX_PIECE ? n : MIX_PIECE;
        e = mixer_read(&w->m, out, piece);
    }
    if (e)
        mixer_seek(&w->m, from);        /* all or nothing */
    return e;
}

/* ---- smaller pictures ---- */

uint32_t play_scale(const struct Play *w, uint32_t width, uint32_t height)
{
    uint32_t s = 1;

    while (s < 16 && (w->p.width / s > width || w->p.height / s > height))
        s *= 2;
    return s;
}

/* Every pixel is the average of a square: thin lines and small text stay visible. */
void play_shrink(const struct Play *w, uint32_t mb_x, uint32_t mb_y, uint32_t count, uint32_t scale,
                 uint8_t *out, uint32_t stride)
{
    uint32_t row = w->p.stride * 3, step = scale * 3, shift, half = scale * scale / 2, x, y, i, k;
    const uint8_t *in = w->p.rgb + (mb_y * w->p.stride + mb_x) * 16 * 3;

    for (shift = 0; (1UL << shift) < scale * scale; shift++)
        ;
    for (y = 0; y < 16; y += scale, in += row * scale, out += stride) {
        const uint8_t *p = in;
        uint8_t *o = out;

        if (scale == 2) {
            const uint8_t *q = in + row;

            for (x = count * 8; x; x--, p += 6, q += 6) {
                *o++ = (uint8_t)((p[0] + p[3] + q[0] + q[3] + 2) >> 2);
                *o++ = (uint8_t)((p[1] + p[4] + q[1] + q[4] + 2) >> 2);
                *o++ = (uint8_t)((p[2] + p[5] + q[2] + q[5] + 2) >> 2);
            }
            continue;
        }
        for (x = count * 16 / scale; x; x--, p += step) {
            uint32_t r = half, g = half, b = half;

            for (k = 0; k < scale; k++) {
                const uint8_t *q = p + k * row;

                for (i = 0; i < scale; i++, q += 3) {
                    r += q[0];
                    g += q[1];
                    b += q[2];
                }
            }
            *o++ = (uint8_t)(r >> shift);
            *o++ = (uint8_t)(g >> shift);
            *o++ = (uint8_t)(b >> shift);
        }
    }
}
