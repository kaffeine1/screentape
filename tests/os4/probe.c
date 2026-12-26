/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* probe: does one patch on the device interface see every request, once?
 * Sends an unknown command, which ahi.device refuses at once: silent, needs no unit. */
#include <exec/emulation.h>
#include <exec/exectags.h>
#include <exec/interfaces.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include "screentape.h"

static volatile ULONG seen;
static struct AHIRequest *mine;
static void count(struct AHIRequest *r) { if (r == mine) seen++; }

/* 68k: jsr lvo(a6); rts */
static const UWORD k_doio[]  = { 0x4eae, (UWORD)-456, 0x4e75 };
static const UWORD k_sendio[] = { 0x4eae, (UWORD)-462, 0x4e75 };
static const UWORD k_begin[] = { 0x4eae, (UWORD)-30, 0x4e75 };

static void emulate(const UWORD *code, APTR a6, struct AHIRequest *r)
{
    EmulateTags((APTR)code, ET_RegisterA1, r, ET_RegisterA6, a6, TAG_DONE);
}

static int bad;
static void report(const char *what, struct AHIRequest *r)
{
    WaitIO((struct IORequest *)r);
    Printf("%s: seen %lu, error %ld %s\n", what, seen, (LONG)r->ahir_Std.io_Error, seen == 1 ? "ok" : "WRONG");
    bad |= seen != 1;
    seen = 0;
    r->ahir_Std.io_Error = 0;
    r->ahir_Std.io_Message.mn_Node.ln_Type = NT_UNKNOWN;
}

int main(void)
{
    struct MsgPort *port = AllocSysObjectTags(ASOT_PORT, TAG_DONE);
    struct AHIRequest *r = port ? AllocSysObjectTags(ASOT_IOREQUEST, ASOIOR_Size, sizeof(*r),
                                                     ASOIOR_ReplyPort, port, TAG_DONE) : NULL;
    struct EClockVal e;
    struct Library *l;
    struct DeviceManagerInterface *d;
    APTR before;
    int i, rc;
    ULONG n, t, last = 0, small = ~0UL, back = 0;

    if (!r)
        return RETURN_FAIL;
    r->ahir_Version = 4;
    if (!clock_open() || OpenDevice("ahi.device", AHI_NO_UNIT, (struct IORequest *)r, 0))
        return RETURN_FAIL;
    l = &r->ahir_Std.io_Device->dd_Library;
    Printf("%s ABI %lu opens %lu\n", l->lib_IdString, (ULONG)l->lib_ABIVersion, (ULONG)l->lib_OpenCnt);
    if (l->lib_ABIVersion != LIBABI_MIFACE)
        return RETURN_FAIL;
    d = ((struct ExtendedLibrary *)((UBYTE *)l + l->lib_PosSize))->IDevice;
    before = (APTR)d->BeginIO;
    /* The 68k vector of some devices goes through ILibrary: the patch sees it only if they are the same. */
    Printf("ILibrary %p\n", ((struct ExtendedLibrary *)((UBYTE *)l + l->lib_PosSize))->ILibrary);
    Printf("IDevice %p flags %lx BeginIO %p, 68k vector %04lx %08lx -> %08lx\n", d, d->Data.Flags, before,
           (ULONG)*(UWORD *)((UBYTE *)l - 30), *(ULONG *)((UBYTE *)l - 28), **(ULONG **)((UBYTE *)l - 28));

    /* 9421ffe0 7c0802a6 90010024 is stub_os4.S: a stub that another program kept in its chain. */
    Printf("BeginIO starts with %08lx %08lx %08lx\n", ((ULONG *)before)[0], ((ULONG *)before)[1], ((ULONG *)before)[2]);
    mine = r;
    if ((rc = patch_install(r->ahir_Std.io_Device, count)) != PATCH_OK) {
        Printf("patch_install: %ld\n", (LONG)rc);
        return RETURN_FAIL;
    }
    r->ahir_Std.io_Command = 0x7ffe;
    for (i = 0; i < 6; i++) {
        switch (i) {
        case 0: DoIO((struct IORequest *)r); break;
        case 1: SendIO((struct IORequest *)r); break;
        case 2: r->ahir_Std.io_Flags = 0; BeginIO((struct IORequest *)r); break;
        case 3: emulate(k_doio, SysBase, r); break;
        case 4: emulate(k_sendio, SysBase, r); break;
        case 5: r->ahir_Std.io_Flags = 0; emulate(k_begin, l, r); break;
        }
        report(((const char *const[]){ "PPC DoIO", "PPC SendIO", "PPC BeginIO", "68k DoIO", "68k SendIO",
                                       "68k BeginIO vector" })[i], r);
    }
    while (!patch_drain(50))            /* our code must stay as long as a task can be in it */
        Printf("the hook is still in use\n");
    rc = patch_remove();
    Printf("remove %ld, vector %s\n", (LONG)rc, (APTR)d->BeginIO == before ? "restored" : "NOT RESTORED");

    clock_start();
    for (n = 0; n < 100000; n++, last = t) {
        t = clock_now();
        if (t < last)
            back++;
        else if (t > last && t - last < small)
            small = t - last;
    }
    Printf("clock: 100000 readings in %lu ticks, smallest step %lu, backwards %lu times\n", last, small, back);
    clock_start();
    Delay(100);
    Printf("timebase %lu Hz, 2 s are %lu ticks of %lu\n", ReadEClock(&e), clock_now(), clock_rate);
    CloseDevice((struct IORequest *)r);
    FreeSysObject(ASOT_IOREQUEST, r);
    FreeSysObject(ASOT_PORT, port);
    clock_close();
    return bad ? RETURN_ERROR : RETURN_OK;
}
