/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* disktest FILE MB: writes a known pattern through writer.c and its disk process, reads it back,
 * and tells the longest time that the recorder would have waited. */
#include <exec/memory.h>
#include "screentape.h"

#define RING  (4UL << 20)
#define BLOCK 60000UL
#define ID    0x54455354UL

struct ring audio_ring, video_ring;

static ULONG word(ULONG block, ULONG i)
{
    return (block + 1) * 2654435761UL + i;
}

static ULONG check(const char *name, ULONG blocks)
{
    ULONG *buf = AllocVec(BLOCK + 8, MEMF_SHARED), n, i, wrong = 0;
    BPTR f = Open(name, MODE_OLDFILE);

    if (!buf || !f || Read(f, buf, 8) != 8)
        wrong = blocks;
    for (n = 0; n < blocks && !wrong; n++) {
        if (Read(f, buf, BLOCK + 8) != (LONG)BLOCK + 8 || buf[0] != ID) {
            wrong = blocks - n;
            break;
        }
        for (i = 0; i < BLOCK / 4 && buf[i + 2] == word(n, i); i++)
            ;
        wrong += i < BLOCK / 4;
    }
    if (!wrong && (Read(f, buf, 9) != 4 || buf[0] != 0x454E4421UL))
        wrong = 1;
    if (f)
        Close(f);
    FreeVec(buf);
    return wrong;
}

int main(void)
{
    LONG a[2] = { 0, 0 };
    struct RDArgs *rd = ReadArgs("FILE/A,MB/A/N", a, NULL);
    ULONG blocks, n = 0, i, t, longest = 0, start, full = 0, wrong, ok;

    if (!rd)
        return RETURN_ERROR;
    blocks = *(LONG *)a[1] * 1048576UL / (BLOCK + 8);
    ring_init(&audio_ring, ring_memory(65536), 65536);
    ring_init(&video_ring, ring_memory(RING), RING);
    if (!audio_ring.buf || !video_ring.buf || !clock_open()
        || !writer_open((const char *)a[0], (const UBYTE *)"disktest", 8)) {
        Printf("cannot start: error %ld\n", writer_error);
        writer_close(NULL, 0);
        clock_close();
        return RETURN_FAIL;
    }
    start = clock_now();
    while (n < blocks && !writer_error) {
        ULONG *d = (ULONG *)ring_reserve(&video_ring, BLOCK);

        if (d) {
            for (i = 0; i < BLOCK / 4; i++)
                d[i] = word(n, i);
            ring_commit((uint8_t *)d, ID);
            n++;
        } else {
            full++;
            if (writer_signal)
                Wait(writer_signal);
        }
        t = clock_now();
        writer_poll();
        t = clock_now() - t;
        if (t > longest)
            longest = t;
    }
    writer_flush();
    ok = writer_close((const UBYTE *)"END!", 4);
    t = (clock_now() - start) / (clock_rate / 1000);
    clock_close();
    FreeVec(audio_ring.buf);
    FreeVec(video_ring.buf);
    wrong = ok ? check((const char *)a[0], blocks) : 0;
    Printf("%lu blocks in %lu ms, longest writer_poll %lu us, ring full %lu times, error %ld, wrong blocks %lu\n",
           n, t, longest * 1000 / (709379 / 1000), full, writer_error, wrong);
    FreeArgs(rd);
    return ok && !wrong ? RETURN_OK : RETURN_ERROR;
}
