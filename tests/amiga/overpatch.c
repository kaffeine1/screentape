/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* overpatch SECONDS: patches BeginIO() of ahi.device like a careless other
 * program, waits, and puts back what it found. Start it during a recording. */
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "ahireq.h"

ULONG calls;
APTR next;
void over(void);
__asm("\t.text\n\t.even\n\t.globl _over\n_over:\n"
      "\taddq.l #1,_calls\n\tmove.l _next,-(sp)\n\trts\n");

int main(int argc, char **argv)
{
    static struct AHIRequest io;
    LONG a[1] = { 0 }, secs;
    struct RDArgs *rd;
    struct Library *dev;
    APTR got;

    (void)argv;
    if (!argc || !(rd = ReadArgs((CONST_STRPTR)"SECONDS/A/N", a, NULL)))
        return RETURN_ERROR;
    secs = *(LONG *)a[0];
    FreeArgs(rd);
    io.ahir_Std.io_Message.mn_Length = sizeof(io);
    io.ahir_Version = 4;
    if (OpenDevice((CONST_STRPTR)"ahi.device", AHI_NO_UNIT, (struct IORequest *)&io, 0))
        return RETURN_FAIL;
    dev = (struct Library *)io.ahir_Std.io_Device;
    Forbid();
    next = *(APTR *)((UBYTE *)dev - 28);
    SetFunction(dev, -30, (APTR)over);
    CacheClearU();
    Permit();
    Printf((CONST_STRPTR)"overpatch: %lx on top of %lx\n", (ULONG)over, (ULONG)next);
    Delay(secs * 50);
    Forbid();
    /* Not the result of SetFunction(): on a system with a patch manager
     * (AmiKit has one) it can differ from what is in the jump table. */
    got = *(APTR *)((UBYTE *)dev - 28);
    SetFunction(dev, -30, next);
    CacheClearU();
    Permit();
    Delay(50);
    Printf((CONST_STRPTR)"overpatch: %lu calls, %s\n", calls,
           (ULONG)(got == (APTR)over ? "still on top at the end" : "NOT on top at the end"));
    CloseDevice((struct IORequest *)&io);
    return RETURN_OK;
}
