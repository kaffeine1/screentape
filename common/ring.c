/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "ring.h"
#include "bytes.h"

/* A chunk with this id fills the end of the buffer; it is never written. */
#define SKIP 0x534b4950UL
#define HEAD 8

#ifdef __amigaos__
#include <proto/exec.h>
#define LOCK()   Disable()
#define UNLOCK() Enable()
/* One CPU: a longword store cannot be seen half done or out of order. */
#define STORE_ID(p, v) (*(volatile uint32_t *)(p) = (v))
#define LOAD_ID(p)     (*(volatile uint32_t *)(p))
#else
void ring_test_lock(void);      /* given by the test */
void ring_test_unlock(void);
#define LOCK()   ring_test_lock()
#define UNLOCK() ring_test_unlock()
#define STORE_ID(p, v) __atomic_store_n((uint32_t *)(p), __builtin_bswap32(v), __ATOMIC_RELEASE)
#define LOAD_ID(p)     __builtin_bswap32(__atomic_load_n((uint32_t *)(p), __ATOMIC_ACQUIRE))
#endif

void ring_init(struct ring *r, uint8_t *buf, uint32_t cap)
{
    r->buf = buf;
    r->cap = cap & ~(uint32_t)7;
    r->head = r->tail = r->used = r->lost = r->peak = 0;
}

uint8_t *ring_reserve(struct ring *r, uint32_t len)
{
    uint32_t n = ALIGN8(len) + HEAD, room, gap;
    uint8_t *p = 0;

    LOCK();
    room = r->cap - r->used;
    /* len > cap first: for huge values n has wrapped around */
    if (len <= r->cap && n <= room) {
        gap = r->cap - r->tail;
        if (n > gap) {
            if (n <= room - gap) {
                put32(r->buf + r->tail + 4, gap - HEAD);
                STORE_ID(r->buf + r->tail, SKIP);
                r->used += gap;
                r->tail = 0;
                p = r->buf;
            }
        } else
            p = r->buf + r->tail;
    }
    if (p) {
        STORE_ID(p, 0);
        put32(p + 4, len);
        r->used += n;
        r->tail += n;
        if (r->tail == r->cap)
            r->tail = 0;
        if (r->used > r->peak)
            r->peak = r->used;
        p += HEAD;
    } else
        r->lost++;
    UNLOCK();
    return p;
}

void ring_commit(uint8_t *data, uint32_t id)
{
    STORE_ID(data - HEAD, id);
}

static void set_tail(struct ring *r, uint32_t tail)
{
    uint32_t old = r->tail ? r->tail : r->cap;

    r->used -= old - tail;
    r->tail = tail == r->cap ? 0 : tail;
}

void ring_shrink(struct ring *r, uint8_t *data, uint32_t len)
{
    put32(data - 4, len);
    LOCK();
    set_tail(r, (uint32_t)(data - r->buf) + ALIGN8(len));
    UNLOCK();
}

void ring_cancel(struct ring *r, uint8_t *data)
{
    LOCK();
    set_tail(r, (uint32_t)(data - r->buf) - HEAD);
    UNLOCK();
}

uint32_t ring_peek(struct ring *r, uint8_t **run, uint32_t max)
{
    uint32_t used, n = 0, id, size;
    uint8_t *p;

    LOCK();
    used = r->used;
    UNLOCK();
    if (used && LOAD_ID(r->buf + r->head) == SKIP) {
        n = r->cap - r->head;
        ring_release(r, n);
        used -= n;
        n = 0;
    }
    p = r->buf + r->head;
    while (n < used && r->head + n < r->cap) {
        id = LOAD_ID(p + n);
        if (!id || id == SKIP)
            break;
        size = ALIGN8(get32(p + n + 4)) + HEAD;
        if (n && n + size > max)
            break;
        n += size;
    }
    *run = p;
    return n;
}

void ring_release(struct ring *r, uint32_t n)
{
    LOCK();
    r->head += n;
    if (r->head == r->cap)
        r->head = 0;
    r->used -= n;
    /* An empty ring starts over, or a chunk larger than half of it might fit neither
     * after nor before this place. Here and not in ring_reserve(): only the consumer
     * may move head. */
    if (!r->used)
        r->head = r->tail = 0;
    UNLOCK();
}
