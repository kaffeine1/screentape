/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* synctest COUNT: opens a window called "Say" and, a bit more than once a
 * second, makes it white and plays a quiet beep (16 bit stereo) at the same
 * moment. Record it, then check the MP4 with tests/amiga/check_sync.py.
 * At the end it says how much later than expected AHI finished the beeps. */
#include <devices/timer.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/timer.h>
#include "ahireq.h"

#define RATE  22050
#define FRAMES 2205             /* 100 ms */

struct Device *TimerBase;

int main(int argc, char **argv)
{
    static struct timerequest tr;
    LONG a[1] = { 0 }, count, n, i, late, worst = 0, best = 1000000;
    struct RDArgs *rd;
    struct Window *w = 0;
    struct MsgPort *mp;
    struct AHIRequest *io;
    struct EClockVal e0, e1;
    ULONG hz;
    WORD *buf;
    int open = 0;

    (void)argv;
    if (!argc || !(rd = ReadArgs((CONST_STRPTR)"COUNT/A/N", a, NULL)))
        return RETURN_ERROR;
    count = *(LONG *)a[0];
    FreeArgs(rd);
    OpenDevice((CONST_STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)&tr, 0);
    TimerBase = tr.tr_node.io_Device;
    mp = CreateMsgPort();
    io = (struct AHIRequest *)CreateIORequest(mp, sizeof(*io));
    buf = AllocVec(FRAMES * 4, MEMF_PUBLIC);
    if (io && buf) {
        io->ahir_Version = 4;
        open = !OpenDevice((CONST_STRPTR)"ahi.device", 0, (struct IORequest *)io, 0);
    }
    if (open)
        w = OpenWindowTags(NULL, WA_Title, (ULONG)"Say", WA_Left, 40, WA_Top, 60,
                           WA_InnerWidth, 200, WA_InnerHeight, 150, WA_GimmeZeroZero, TRUE,
                           WA_DragBar, TRUE, TAG_DONE);
    if (w) {
        for (i = 0; i < FRAMES; i++)            /* square wave, 1102 Hz */
            buf[i * 2] = buf[i * 2 + 1] = i / 10 & 1 ? 16000 : -16000;
        SetAPen(w->RPort, 1);
        RectFill(w->RPort, 0, 0, 199, 149);
        Delay(100);
        for (n = 0; n < count; n++) {
            io->ahir_Std.io_Command = CMD_WRITE;
            io->ahir_Std.io_Data = buf;
            io->ahir_Std.io_Length = FRAMES * 4;
            io->ahir_Std.io_Offset = 0;
            io->ahir_Type = 3;                  /* 16 bit stereo */
            io->ahir_Frequency = RATE;
            io->ahir_Volume = 0x800;            /* 1/32 */
            io->ahir_Position = 0x8000;
            io->ahir_Link = NULL;
            SetAPen(w->RPort, 2);
            hz = ReadEClock(&e0);
            SendIO((struct IORequest *)io);
            RectFill(w->RPort, 0, 0, 199, 149);
            WaitIO((struct IORequest *)io);
            ReadEClock(&e1);
            late = (LONG)(e1.ev_lo - e0.ev_lo) / (LONG)(hz / 1000) - 100;
            if (late > worst) worst = late;
            if (late < best) best = late;
            Delay(5);
            SetAPen(w->RPort, 1);
            RectFill(w->RPort, 0, 0, 199, 149);
            Delay(46);
        }
        Printf((CONST_STRPTR)"%ld beeps, finished %ld to %ld ms later than their length\n",
               count, best, worst);
        CloseWindow(w);
    }
    if (open)
        CloseDevice((struct IORequest *)io);
    CloseDevice((struct IORequest *)&tr);
    FreeVec(buf);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(mp);
    return w ? RETURN_OK : RETURN_FAIL;
}
