/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* overpatch SECONDS: tests/amiga/overpatch.c for AmigaOS 4, with SetMethod(). */
#include <stddef.h>
#include <exec/interfaces.h>
#include "ahireq.h"

static volatile ULONG calls;
static void (*next)(struct DeviceManagerInterface *, struct IORequest *);

static void over(struct DeviceManagerInterface *self, struct IORequest *r)
{
    calls++;
    next(self, r);
}

int main(void)
{
    static struct AHIRequest io;
    LONG a[1] = { 0 }, secs;
    struct RDArgs *rd = ReadArgs("SECONDS/A/N", a, NULL);
    struct Library *l;
    struct DeviceManagerInterface *d;
    APTR got;

    if (!rd)
        return RETURN_ERROR;
    secs = *(LONG *)a[0];
    FreeArgs(rd);
    io.ahir_Std.io_Message.mn_Length = sizeof(io);
    io.ahir_Version = 4;
    if (OpenDevice("ahi.device", AHI_NO_UNIT, (struct IORequest *)&io, 0))
        return RETURN_FAIL;
    l = &io.ahir_Std.io_Device->dd_Library;
    d = ((struct ExtendedLibrary *)((UBYTE *)l + l->lib_PosSize))->IDevice;
    Forbid();
    next = (void *)d->BeginIO;
    SetMethod((struct Interface *)d, offsetof(struct DeviceManagerInterface, BeginIO), (APTR)over);
    Permit();
    Printf("overpatch: %p on top of %p\n", over, next);
    Delay(secs * 50);
    Forbid();
    got = (APTR)d->BeginIO;
    SetMethod((struct Interface *)d, offsetof(struct DeviceManagerInterface, BeginIO), (APTR)next);
    Permit();
    Delay(50);
    Printf("overpatch: %lu calls, %s\n", calls, got == (APTR)over ? "still on top at the end" : "NOT on top at the end");
    CloseDevice((struct IORequest *)&io);
    return RETURN_OK;
}
