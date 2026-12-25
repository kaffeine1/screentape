/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "mix.h"

#define GAP       0.05
#define WINDOW    10.0
#define MAX_DRIFT 0.02
#define LATE      16

/* ---- a table from two numbers to one ---- */

struct Slot { uint32_t a, b, value; uint8_t used; };
struct Table { struct Slot *slots; uint32_t size, count; };     /* size: power of two, or 0 */

static struct Slot *slot(const struct Table *t, uint32_t a, uint32_t b)
{
    /* requests are addresses: the low bits are always 0 */
    uint32_t i = (a >> 2) * 2654435761UL ^ b * 40503UL;

    for (i ^= i >> 15;; i++) {
        struct Slot *s = &t->slots[i & (t->size - 1)];
        if (!s->used || (s->a == a && s->b == b))
            return s;
    }
}

static uint32_t find(const struct Table *t, uint32_t a, uint32_t b)
{
    struct Slot *s = t->size ? slot(t, a, b) : NULL;

    return s && s->used ? s->value : NONE;
}

static int store(struct Table *t, uint32_t a, uint32_t b, uint32_t value)
{
    struct Slot *s;

    if (t->count * 2 >= t->size) {
        struct Table bigger = { 0, t->size ? t->size * 2 : 64, 0 };
        uint32_t i;

        if (!(bigger.slots = mem_get(bigger.size * sizeof(struct Slot))))
            return 0;
        for (i = 0; i < t->size; i++)
            if (t->slots[i].used) {
                *slot(&bigger, t->slots[i].a, t->slots[i].b) = t->slots[i];
                bigger.count++;
            }
        mem_free(t->slots);
        *t = bigger;
    }
    s = slot(t, a, b);
    if (!s->used)
        t->count++;
    s->a = a;
    s->b = b;
    s->value = value;
    s->used = 1;
    return 1;
}

/* ---- the segments ---- */

uint32_t sample_size(uint32_t type)
{
    switch (type) {
    case 0: return 1;
    case 1: return 2;
    case 8: return 4;
    case 2: return 2;
    case 3: return 4;
    case 10: return 8;
    }
    return 0;
}

double time_of(const struct Segment *s, uint32_t samples)
{
    return s->start + samples / (s->freq * s->speed);
}

static double seconds(const struct Recording *r, uint32_t tick)
{
    return (double)tick / r->rate;
}

/* How much later than calculated the sound really is now. */
static double offset(const struct Recording *r, const struct Segment *s)
{
    double least = 0, late;
    uint32_t i = s->last_reused, n;

    for (n = 0; n < LATE && i != NONE; n++, i = r->blocks[i].end_before) {
        late = seconds(r, r->blocks[i].tick) - time_of(s, r->blocks[i].end_samples);
        if (!n || late < least)
            least = late;
    }
    return least;
}

/* The next block of the segment whose request had ended before, from i on. */
static uint32_t next_reused(const struct Recording *r, uint32_t i)
{
    while (i != NONE && !r->blocks[i].reused)
        i = r->blocks[i].next;
    return i;
}

/* The first block waited for one that is missing. The first reuses are all late by that time. */
static void wait_for_the_unknown(const struct Recording *r, struct Segment *s)
{
    uint32_t i = next_reused(r, s->first), n;
    double wait = 0, late;

    for (n = 0; n < 8 && i != NONE; n++, i = next_reused(r, r->blocks[i].next)) {
        late = seconds(r, r->blocks[i].tick) - time_of(s, r->blocks[i].end_samples);
        if (!n || late < wait)
            wait = late;
    }
    if (wait > 0 && wait < (double)s->length / s->freq)
        s->start += wait;
}

/* A request comes back when its block has ended or a little later: the smallest delay is the
 * true one, and if it grows along the sound that is drift. */
static void measure_speed(const struct Recording *r, struct Segment *s)
{
    uint32_t i, head = 0, tail = 0;
    double begin, end, n, late, n0 = 0, late0 = 0, n1 = 0, late1 = 0, drift;

    if (s->last_reused == NONE)
        return;
    end = (double)r->blocks[s->last_reused].end_samples / s->freq;
    if (end < WINDOW)
        return;
    i = next_reused(r, s->first);
    begin = (double)r->blocks[i].end_samples / s->freq;
    for (; i != NONE; i = next_reused(r, r->blocks[i].next)) {
        n = (double)r->blocks[i].end_samples / s->freq;
        late = seconds(r, r->blocks[i].tick) - s->start - n;
        if (n <= begin + end / 4 && (!head || late < late0)) {
            head = 1;
            n0 = n;
            late0 = late;
        }
        if (n >= end - end / 4 && (!tail || late < late1)) {
            tail = 1;
            n1 = n;
            late1 = late;
        }
    }
    if (n1 - n0 < WINDOW / 2)
        return;
    drift = (late1 - late0) / (n1 - n0);
    if (drift < MAX_DRIFT && drift > -MAX_DRIFT)
        s->speed = 1 / (1 + drift);
}

/* When the request of every block was sent again, as a tick; NONE: never. Kept in played until
 * the block gets its turn. */
static int find_reuses(struct Recording *r)
{
    struct Table next = { 0, 0, 0 };
    uint32_t i;
    int ok = 1;

    for (i = r->block_count; ok && i--;) {
        struct Block *b = &r->blocks[i];

        b->played = NONE;
        if (b->request) {
            b->played = find(&next, b->request, 0);
            ok = store(&next, b->request, 0, b->tick);
        }
    }
    mem_free(next.slots);
    return ok;
}

static struct Segment *add_segment(struct Mixer *m, uint32_t *room)
{
    if (m->seg_count == *room) {
        uint32_t more = *room ? *room * 2 : 64;
        struct Segment *s = mem_get(more * sizeof(*s));

        if (!s)
            return NULL;
        if (m->segs)
            memcpy(s, m->segs, m->seg_count * sizeof(*s));
        mem_free(m->segs);
        m->segs = s;
        *room = more;
    }
    return &m->segs[m->seg_count++];
}

enum Error segments_make(struct Mixer *m, struct Recording *r)
{
    /* playing: request, or type and freq in BTS1, to the segment of its last block.
     * uses: segment and request to the samples at the end of that block. */
    struct Table playing = { 0, 0, 0 }, uses = { 0, 0, 0 };
    uint32_t i, room = 0;
    enum Error e = E_MEMORY;

    memset(m, 0, sizeof(*m));
    m->r = r;
    if (!find_reuses(r))
        goto out;
    for (i = 0; i < r->block_count; i++) {
        struct Block *b = &r->blocks[i];
        uint32_t reuse = b->played, size = sample_size(b->type), n, prev = NONE, id;
        struct Segment *s;
        double time = seconds(r, b->tick), prev_end = 0, left;

        b->next = b->end_before = NONE;
        b->played = 0;
        if (!(i & 255) && stopped()) {
            e = E_STOPPED;
            goto out;
        }
        if (!size || !b->freq)
            continue;
        n = b->bytes / size;
        if (b->link)
            prev = b->request ? find(&playing, b->link, 0) : find(&playing, b->type, b->freq);
        if (prev != NONE && b->request && find(&uses, b->link, prev) != m->segs[prev].length)
            prev = NONE;                /* does not follow the last block: one in between was lost */
        if (prev != NONE)
            prev_end = time_of(&m->segs[prev], m->segs[prev].length) + offset(r, &m->segs[prev]);
        if (prev != NONE && m->segs[prev].freq == b->freq && time <= prev_end + GAP) {
            uint32_t used = b->request ? find(&uses, b->request, prev) : NONE;

            id = prev;
            s = &m->segs[id];
            r->blocks[s->last].next = i;
            if (used != NONE) {
                b->reused = 1;
                b->end_samples = used;
                b->end_before = s->last_reused;
                s->last_reused = i;
            }
        } else {
            int follows = prev != NONE && prev_end > time;

            if (!(s = add_segment(m, &room)))
                goto out;
            id = m->seg_count - 1;
            s->start = follows ? prev_end : time;
            s->speed = 1;
            s->freq = b->freq;
            s->waits = b->request && b->link && !follows;
            s->first = i;
            s->last_reused = NONE;
        }
        s->last = i;
        if (reuse != NONE) {
            double again = seconds(r, reuse), late = offset(r, s);

            if (again < time_of(s, s->length + n) + late - GAP) {
                /* taken back long before the end: the program stopped the sound */
                left = (again - late - time_of(s, s->length)) * b->freq;
                n = left <= 0 ? 0 : left < n ? (uint32_t)left : n;
            }
        }
        b->played = n;
        s->length += n;
        if (b->request ? !store(&uses, b->request, id, s->length) || !store(&playing, b->request, 0, id)
                       : !store(&playing, b->type, b->freq, id))
            goto out;
    }
    if (!r->complete)
        r->duration = r->updates ? seconds(r, r->last_update) : 0;
    for (i = 0; i < m->seg_count; i++) {
        struct Segment *s = &m->segs[i];

        if (s->waits)
            wait_for_the_unknown(r, s);
        measure_speed(r, s);
        if (!r->complete && time_of(s, s->length) > r->duration)
            r->duration = time_of(s, s->length);
    }
    e = OK;
out:
    mem_free(playing.slots);
    mem_free(uses.slots);
    return e;
}
