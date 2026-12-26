/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* How much a recording slows the other programs down: lagtest SECONDS, before and during one.
 * It behaves like a program that somebody uses: sleeps 20 ms, computes a little, draws a little. */
#include <exec/execbase.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>

static double ms(void)
{
    struct timeval t;

    gettimeofday(&t, NULL);
    return t.tv_sec * 1000.0 + t.tv_usec / 1000.0;
}

static struct { const char *name; double sum, worst; int late; } r[3] = {
    { "asleep, 20 ms", 0, 0, 0 }, { "computing", 0, 0, 0 }, { "drawing", 0, 0, 0 }
};

static double note(int i, double from)
{
    double now = ms(), t = now - from;

    r[i].sum += t;
    if (t > r[i].worst)
        r[i].worst = t;
    r[i].late += t > 50;
    return now;
}

int main(int argc, char **argv)
{
    struct Window *w = OpenWindowTags(NULL, WA_Title, "lagtest", WA_Left, 20, WA_Top, 700, WA_InnerWidth, 200,
                                      WA_InnerHeight, 100, WA_DragBar, TRUE, WA_Activate, FALSE, TAG_DONE);
    double t, end;
    volatile ULONG x = 0;
    ULONG n, i;

    if (!w)
        return RETURN_FAIL;
    t = ms();
    end = t + 1000.0 * (argc > 1 ? atoi(argv[1]) : 5);
    for (n = 0; t < end; n++) {
        Delay(1);
        t = note(0, t);
        for (i = 0; i < 200000; i++)
            x += i;
        t = note(1, t);
        RectFillColor(w->RPort, w->BorderLeft, w->BorderTop, w->BorderLeft + 199, w->BorderTop + 99,
                      0xFF000000 | n * 0x10305);
        WaitBlit();
        t = note(2, t);
    }
    CloseWindow(w);
    printf("%lu rounds, quantum %u\n", (unsigned long)n, ((struct ExecBase *)SysBase)->Quantum);
    for (i = 0; i < 3; i++)
        printf("  %-14s mean %6.1f ms, worst %6.1f ms, over 50 ms: %d\n", r[i].name, r[i].sum / n, r[i].worst, r[i].late);
    return RETURN_OK;
}
