/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Several threads fill a small ring while another one empties it, as the
 * programs that play and screentape-rec do. Prints the first mistake, or nothing. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include "ring.h"
#include "bytes.h"

#define PRODUCERS 4
#define CHUNKS    100000

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
void ring_test_lock(void) { pthread_mutex_lock(&mutex); }
void ring_test_unlock(void) { pthread_mutex_unlock(&mutex); }

static struct ring ring;
static uint64_t mem[513];

static void *producer(void *arg)
{
    uint32_t id = (uint32_t)(size_t)arg, n, i, len, seed = id * 7919;
    uint8_t *p;

    for (n = 0; n < CHUNKS; n++) {
        seed = seed * 1103515245 + 12345;
        len = 4 + seed / 65536 % 300;
        while (!(p = ring_reserve(&ring, len)))
            sched_yield();
        put32(p, n);
        for (i = 4; i < len; i++)
            p[i] = (uint8_t)(id + n + i);
        ring_commit(p, id);
    }
    return 0;
}

int main(void)
{
    pthread_t t[PRODUCERS];
    uint32_t next[PRODUCERS + 1] = { 0 }, total = 0, n, at, len, id, i;
    uint8_t *run;

    ring_init(&ring, (uint8_t *)mem, 4096);
    mem[512] = 0x1234567812345678;
    for (i = 0; i < PRODUCERS; i++)
        pthread_create(&t[i], 0, producer, (void *)(size_t)(i + 1));
    while (total < PRODUCERS * CHUNKS) {
        if (!(n = ring_peek(&ring, &run, 1500))) {
            sched_yield();
            continue;
        }
        for (at = 0; at < n; at += 8 + ALIGN8(len), total++) {
            uint8_t *p = run + at + 8;
            id = get32(run + at);
            len = get32(run + at + 4);
            if (id < 1 || id > PRODUCERS || get32(p) != next[id]++)
                return printf("chunk %u: id %u out of order\n", total, id), 1;
            for (i = 4; i < len; i++)
                if (p[i] != (uint8_t)(id + next[id] - 1 + i))
                    return printf("chunk %u: wrong byte %u\n", total, i), 1;
        }
        if (at != n)
            return printf("run ends inside a chunk\n"), 1;
        ring_release(&ring, n);
    }
    for (i = 0; i < PRODUCERS; i++)
        pthread_join(t[i], 0);
    if (ring.used || mem[512] != 0x1234567812345678)
        return printf("used %u at the end, or written past the buffer\n", ring.used), 1;
    return 0;
}
