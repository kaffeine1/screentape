/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* runseg PROGRAM ROUNDS ARGS: runs a program as the window does, and unloads it as soon as it is
 * back. A process that still runs its code crashes here. */
#include <string.h>
#include <exec/memory.h>
#include <dos/rdargs.h>

int main(void)
{
    LONG a[3] = { 0, 0, 0 }, rounds, n, rc = 0, bad = 0;
    struct RDArgs *rd = ReadArgs("PROGRAM/A,ROUNDS/A/N,ARGS/F", a, NULL);
    char line[256];
    ULONG before = 0;

    if (!rd)
        return RETURN_ERROR;
    rounds = *(LONG *)a[1];
    strncpy(line, a[2] ? (char *)a[2] : "", sizeof(line) - 2);
    line[sizeof(line) - 2] = 0;
    strcat(line, "\n");
    for (n = 0; n < rounds && !(SetSignal(0, 0) & SIGBREAKF_CTRL_C); n++) {
        BPTR seg = LoadSeg((STRPTR)a[0]);

        if (!seg)
            break;
        rc = RunCommand(seg, 65536, line, strlen(line));
        UnLoadSeg(seg);
        bad += rc != 0;
        if (n == 1)                     /* what a first run loads stays */
            before = AvailMem(MEMF_ANY);
    }
    Printf("%ld rounds, %ld with an error, last %ld, memory %ld bytes less than after the second\n",
           n, bad, rc, n > 1 ? (LONG)(before - AvailMem(MEMF_ANY)) : 0L);
    FreeArgs(rd);
    return bad || n < rounds ? RETURN_ERROR : RETURN_OK;
}
