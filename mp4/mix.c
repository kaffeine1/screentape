/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "bytes.h"
#include "mix.h"

/* Samples are kept with 4 more bits than the 16 of the result. */
#define EXTRA    4
#define FULL     (32768L << EXTRA)
#define HELD     2048           /* samples decoded at a time for one voice */
#define RAW      8192
#define MAX_GAIN 0x40000L       /* 4 times, 16.16: then nothing below can overflow */
#define MAX_FREQ 1000000UL      /* more is a damaged file */
#define VOICES   64             /* sounds at the same time; more are not heard */

struct Voice {
    struct Voice *next;
    struct Segment *s;
    uint32_t block, block_at;   /* and the number of its first sample in the segment */
    uint32_t held_at, held;     /* the samples in left and right */
    int32_t  left[HELD], right[HELD];
    uint8_t  raw[RAW];
};

static int32_t clamp_gain(long long g)
{
    return g > MAX_GAIN ? MAX_GAIN : g < -MAX_GAIN ? -MAX_GAIN : (int32_t)g;
}

/* Like AHI, but with a gain of 1 for both sides at the centre. */
static void gains(const struct Block *b, int32_t *left, int32_t *right)
{
    int32_t pos = b->position > 0x10000UL ? 0x10000L : (int32_t)b->position;

    *left = clamp_gain((long long)b->volume * (0x10000L - pos) / 0x8000);
    *right = clamp_gain((long long)b->volume * pos / 0x8000);
}

static inline int32_t times(int32_t x, int32_t gain)
{
    return (x * (gain >> 4) >> (12 - EXTRA)) + (x * (gain & 15) >> (16 - EXTRA));
}

/* n samples of a block into left and right. */
static void decode(const uint8_t *p, uint32_t n, const struct Block *b, int32_t *left, int32_t *right)
{
    int32_t gl, gr, x, y;
    uint32_t step = sample_size(b->type), other = b->type == 2 || b->type == 3 || b->type == 10 ? step / 2 : 0;

    gains(b, &gl, &gr);
    for (; n; n--, p += step) {
        if (b->type == 0 || b->type == 2) {
            x = (int8_t)p[0] * 256;
            y = (int8_t)p[other] * 256;
        } else {                        /* the upper half is enough for 32 bits */
            x = (int16_t)(p[0] << 8 | p[1]);
            y = (int16_t)(p[other] << 8 | p[other + 1]);
        }
        *left++ = times(x, gl);
        *right++ = times(y, gr);
    }
}

/* Decodes from this sample of the segment on. Goes only forward. */
static enum Error hold(struct Mixer *m, struct Voice *v, uint32_t from)
{
    struct Recording *r = m->r;
    uint32_t want = v->s->length - from, n, size;

    if (want > HELD)
        want = HELD;
    v->held_at = from;
    v->held = 0;
    while (v->held < want) {
        const struct Block *b = &r->blocks[v->block];
        uint32_t skip = from + v->held - v->block_at;

        if (skip >= b->played) {
            v->block_at += b->played;
            v->block = b->next;
            continue;
        }
        size = sample_size(b->type);
        n = b->played - skip;
        if (n > want - v->held)
            n = want - v->held;
        if (n > RAW / size)
            n = RAW / size;
        if (!read_at(r, b->at + skip * size, v->raw, n * size))
            return file_error ? E_FILE : E_DAMAGED;
        decode(v->raw, n, b, v->left + v->held, v->right + v->held);
        v->held += n;
    }
    return OK;
}

/* d * part / 65536, for d up to 23 bits. */
static inline int32_t share(int32_t d, uint32_t part)
{
    return (d * (int32_t)(part >> 8) + (d * (int32_t)(part & 255) >> 8)) >> 8;
}

/* Adds n samples of a voice, the first one at number `at` of the track. */
static enum Error add_voice(struct Mixer *m, struct Voice *v, int32_t *out, uint32_t at, uint32_t n)
{
    struct Segment *s = v->s;
    double pos = ((double)at / m->rate - s->start) * s->freq * s->speed;
    double step = s->freq * s->speed / m->rate;
    uint32_t whole, part, step_whole = (uint32_t)step, more, k;
    uint32_t step_part = (uint32_t)((step - step_whole) * 4294967296.0);
    enum Error e;

    if (pos < 0)
        pos = 0;
    if (pos > s->length - 1)
        pos = s->length - 1;
    whole = (uint32_t)pos;
    part = (uint32_t)((pos - whole) * 4294967296.0);
    if (v->held && whole < v->held_at) {        /* rounding: hold() cannot go back */
        whole = v->held_at;
        part = 0;
    }
    for (; n; n--) {
        if (whole >= s->length - 1) {
            whole = s->length - 1;
            part = 0;
        }
        more = whole + 1 < s->length;
        if (whole < v->held_at || whole + more >= v->held_at + v->held)
            if ((e = hold(m, v, whole)))
                return e;
        k = whole - v->held_at;
        *out++ += v->left[k] + share(v->left[k + more] - v->left[k], part >> 16);
        if (m->channels == 2)
            *out++ += v->right[k] + share(v->right[k + more] - v->right[k], part >> 16);
        whole += step_whole;
        part += step_part;
        whole += part < step_part;
    }
    return OK;
}

/* The next n samples into sum. */
static enum Error mix(struct Mixer *m, uint32_t n)
{
    struct Voice **p = &m->voices, *v;
    uint32_t end, count = 0;
    enum Error e;

    memset(m->sum, 0, n * m->channels * sizeof(*m->sum));
    if (m->at >= m->total)
        return OK;
    if (n > m->total - m->at)
        n = m->total - m->at;
    end = m->at + n;
    for (v = m->voices; v; v = v->next)
        count++;
    for (; m->next < m->seg_count && m->segs[m->next].begin < end; m->next++) {
        if (count >= VOICES || (m->segs[m->next].end <= m->at && m->segs[m->next].begin < m->at))
            continue;                   /* the second: over already, after mixer_seek() */
        if (!(v = mem_get(sizeof(*v))))
            return E_MEMORY;
        v->s = &m->segs[m->next];
        v->block = v->s->first;
        v->next = m->voices;
        m->voices = v;
        count++;
    }
    while ((v = *p)) {
        uint32_t a = v->s->begin > m->at ? v->s->begin : m->at, b = v->s->end < end ? v->s->end : end;

        if (b > a && (e = add_voice(m, v, m->sum + (a - m->at) * m->channels, a, b - a)))
            return e;
        if (v->s->end <= end) {
            *p = v->next;
            mem_free(v);
        } else
            p = &v->next;
    }
    m->at = end;
    return OK;
}

static void rewind_mixer(struct Mixer *m)
{
    struct Voice *v;

    while ((v = m->voices)) {
        m->voices = v->next;
        mem_free(v);
    }
    m->at = m->next = 0;
}

/* By begin. Equal ones stay in order, so the result is the same with every compiler. */
static int sort(struct Mixer *m)
{
    uint32_t width, i, n = m->seg_count;

    for (width = 1; width < n; width *= 2) {
        struct Segment *to = mem_get(n * sizeof(*to)), *from = m->segs;

        if (!to)
            return 0;
        for (i = 0; i < n; i += width * 2) {
            uint32_t a = i, mid = n - i < width ? n : i + width, b = mid, k;
            uint32_t end = n - i < width * 2 ? n : i + width * 2;

            for (k = i; k < end; k++)
                to[k] = a < mid && (b == end || from[a].begin <= from[b].begin) ? from[a++] : from[b++];
        }
        m->segs = to;
        mem_free(from);
    }
    return 1;
}

/* The place in the track: rounded up, inside it. */
static uint32_t place(const struct Mixer *m, double time)
{
    double x = time * m->rate;
    uint32_t n;

    if (x <= 0)
        return 0;
    if (x >= m->total)
        return m->total;
    n = (uint32_t)x;
    return n + (n < x);
}

/* The largest value of the whole track. */
static enum Error find_loudest(struct Mixer *m)
{
    int32_t top = 0;
    uint32_t i, n;
    enum Error e;

    while (m->at < m->total) {
        n = m->total - m->at < MIX_PIECE ? m->total - m->at : MIX_PIECE;
        if (stopped())
            return E_STOPPED;
        if ((e = mix(m, n)))
            return e;
        for (i = 0; i < n * m->channels; i++) {
            int32_t x = m->sum[i] < 0 ? -m->sum[i] : m->sum[i];
            if (x > top)
                top = x;
        }
    }
    rewind_mixer(m);
    m->loud = top > FULL ? top : 0;
    return OK;
}

enum Error mixer_open(struct Mixer *m, uint32_t rate, uint32_t channels)
{
    struct Recording *r = m->r;
    uint32_t i, k, freq = 0, end = 0;
    int sides = 1, loud = 0;
    double total;

    for (i = k = 0; i < m->seg_count; i++) {
        const struct Segment *s = &m->segs[i];
        uint32_t j;

        if (!s->length || s->freq > MAX_FREQ)
            continue;
        if (s->freq > freq)
            freq = s->freq;
        for (j = s->first; j != NONE; j = r->blocks[j].next) {
            const struct Block *b = &r->blocks[j];
            int32_t gl, gr;

            if (!b->played)
                continue;
            gains(b, &gl, &gr);
            if (gl != gr || b->type == 2 || b->type == 3 || b->type == 10)
                sides = 2;
            if (gl > 0x10000 || gr > 0x10000 || gl < -0x10000 || gr < -0x10000)
                loud = 1;
        }
        m->segs[k++] = *s;
    }
    m->seg_count = k;
    m->channels = 0;
    if (!k)
        return OK;
    /* Twice the rate of a poor sound, so that the interpolation does not dull it; nobody hears
     * more than 48000. */
    m->rate = rate ? rate : freq <= 11025 ? 22050 : freq <= 22050 ? 44100 : 48000;
    m->channels = channels ? channels : (uint32_t)sides;
    total = r->duration * m->rate;
    if (total > 4294000000.0)
        return E_DAMAGED;
    m->total = (uint32_t)(total + 0.5);
    for (i = 0; i < k; i++) {
        m->segs[i].begin = place(m, m->segs[i].start);
        m->segs[i].end = place(m, time_of(&m->segs[i], m->segs[i].length));
    }
    if (!sort(m))
        return E_MEMORY;
    /* Several programs at the same time can be too loud: once to find out, once to write. */
    for (i = 0; i < k; i++) {
        if (m->segs[i].begin < end)
            loud = 1;
        if (m->segs[i].end > end)
            end = m->segs[i].end;
    }
    if (!(m->sum = mem_get(MIX_PIECE * m->channels * sizeof(*m->sum))))
        return E_MEMORY;
    return loud && !m->quick ? find_loudest(m) : OK;
}

enum Error mixer_read(struct Mixer *m, int16_t *out, uint32_t n)
{
    enum Error e = mix(m, n);
    uint32_t i;

    if (e) {
        mixer_seek(m, m->at);           /* the voices are somewhere in between: they start again */
        return e;
    }
    for (i = 0; i < n * m->channels; i++) {
        int32_t x = m->sum[i];

        if (m->loud)
            x = (int32_t)((long long)x * FULL / m->loud);
        x = (x - (x >> 15) + (1 << (EXTRA - 1))) >> EXTRA;
        out[i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
    }
    return OK;
}

void mixer_seek(struct Mixer *m, uint32_t at)
{
    rewind_mixer(m);
    m->at = at < m->total ? at : m->total;
}

void mixer_close(struct Mixer *m)
{
    rewind_mixer(m);
    mem_free(m->segs);
    mem_free(m->sum);
    memset(m, 0, sizeof(*m));
}
