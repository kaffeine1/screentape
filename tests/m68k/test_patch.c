/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Runs the real patch.c, stub.s, audio.c, bts2.c and ring.c on an emulated 68040, over
 * a small imitation of exec.library. Prints "ok" or "FAIL" lines on the UART. */
#include <exec/types.h>
#include <exec/semaphores.h>
#include <string.h>
#include "screentape.h"

#define R(reg) __asm(#reg)

void call_begin(struct Device *dev, struct AHIRequest *req, ULONG *before, ULONG *after);

/* ---- output ---- */
static int failed;

static void out(const char *s)
{
    while (*s)
        *(volatile ULONG *)0xff008000 = (UBYTE)*s++;
}

static void check(int ok, const char *what)
{
    out(ok ? "ok   " : "FAIL ");
    out(what);
    out("\n");
    if (!ok)
        failed = 1;
}

/* ---- imitation of exec.library, dos Delay() and the clock ---- */
static UBYTE execmem[1024], devmem[2][256];
struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
static UBYTE dosmem[512];
static ULONG heap = 0x400000, allocated, ticks, delays;
static int forbid, disable, nomem;
static struct SignalSemaphore *public_sem;
static void (*on_delay)(void);

static void set_vector(void *base, int lvo, void *f)
{
    UBYTE *v = (UBYTE *)base + lvo;
    *(UWORD *)v = 0x4ef9;
    *(void **)(v + 2) = f;
}

static void *vec(struct Device *d) { return *(void **)((UBYTE *)d - 28); }

static APTR x_AllocMem(ULONG n R(d0), ULONG flags R(d1))
{
    (void)flags;
    if (nomem)
        return 0;
    heap = (heap + 7) & ~7;
    memset((void *)heap, 0, n);
    heap += n;
    allocated += n;
    return (APTR)(heap - n);
}
static void x_FreeMem(APTR p R(a1), ULONG n R(d0)) { (void)p; allocated -= n; }
static APTR x_AllocVec(ULONG n R(d0), ULONG f R(d1)) { return x_AllocMem(n, f); }
static void x_FreeVec(APTR p R(a1)) { (void)p; }
static void x_Forbid(void) { forbid++; }
static void x_Permit(void) { forbid--; }
static void x_Disable(void) { disable++; }
static void x_Enable(void) { disable--; }
static void x_Cache(void) { }
static void x_CopyMem(APTR s R(a0), APTR d R(a1), ULONG n R(d0))
{
    volatile UBYTE *to = d;     /* not memcpy(): in libnix that calls CopyMem() */
    const UBYTE *from = s;
    while (n--)
        *to++ = *from++;
}
static APTR x_SetFunction(struct Library *l R(a1), LONG off R(a0), APTR f R(d0))
{
    APTR old = *(APTR *)((UBYTE *)l + off + 2);
    set_vector(l, off, f);
    return old;
}
static APTR x_FindSemaphore(STRPTR n R(a1))
{
    return public_sem && !strcmp(public_sem->ss_Link.ln_Name, (char *)n) ? public_sem : 0;
}
static void x_AddSemaphore(struct SignalSemaphore *s R(a1)) { public_sem = s; }
static void x_RemSemaphore(struct SignalSemaphore *s R(a1)) { if (public_sem == s) public_sem = 0; }
static ULONG x_AttemptSemaphore(struct SignalSemaphore *s R(a0))
{
    if (s->ss_NestCount)
        return 0;
    s->ss_NestCount++;
    return 1;
}
static void x_ReleaseSemaphore(struct SignalSemaphore *s R(a0)) { s->ss_NestCount--; }
static LONG x_OpenDevice(STRPTR n R(a0), ULONG u R(d0), struct IORequest *r R(a1), ULONG f R(d1))
{
    (void)n; (void)u; (void)f;
    r->io_Device = (struct Device *)(devmem[0] + 128);
    r->io_Device->dd_Library.lib_OpenCnt++;
    return 0;
}
static void x_CloseDevice(struct IORequest *r R(a1)) { r->io_Device->dd_Library.lib_OpenCnt--; }
static void x_Delay(LONG n R(d1))
{
    (void)n;
    delays++;
    if (on_delay)
        on_delay();
}
static int unprotected;
ULONG clock_now(void)           /* audio.c calls it next to the reservation */
{
    if (!disable)
        unprotected++;
    return ++ticks;
}

static void setup_exec(void)
{
    static const struct { int lvo; void *f; } t[] = {
        { -120, x_Disable }, { -126, x_Enable }, { -132, x_Forbid }, { -138, x_Permit },
        { -198, x_AllocMem }, { -210, x_FreeMem }, { -420, x_SetFunction },
        { -444, x_OpenDevice }, { -450, x_CloseDevice }, { -570, x_ReleaseSemaphore },
        { -576, x_AttemptSemaphore }, { -594, x_FindSemaphore }, { -600, x_AddSemaphore },
        { -606, x_RemSemaphore },
        { -624, x_CopyMem }, { -636, x_Cache }, { -684, x_AllocVec }, { -690, x_FreeVec },
    };
    unsigned i;
    SysBase = (struct ExecBase *)(execmem + 1000);
    for (i = 0; i < sizeof(t) / sizeof(*t); i++)
        set_vector(SysBase, t[i].lvo, t[i].f);
    DOSBase = (struct DosLibrary *)(dosmem + 400);
    set_vector(DOSBase, -198, x_Delay);
}

/* ---- the device and the programs around it ---- */
static struct Device *const dev = (struct Device *)(devmem[0] + 128);
static struct Device *const dev2 = (struct Device *)(devmem[1] + 128);
static int orig_calls, hook_calls, other_calls;
static struct AHIRequest *orig_req, *hook_req;
static void *other_next;

static void original(struct AHIRequest *r R(a1)) { orig_calls++; orig_req = r; }

static void hook(struct AHIRequest *r)
{
    hook_calls++;
    hook_req = r;
    __asm volatile ("move.l #-1,d0\n\tmove.l d0,d1\n\tmove.l d0,a0\n\tmove.l d0,a1"
                    : : : "d0", "d1", "a0", "a1");
}

/* Another program that patched after us and calls on. */
void other_c(void) { other_calls++; }
void other(void);
__asm("\t.text\n\t.even\n\t.globl _other\n_other:\n"
      "\tmovem.l d0-d7/a0-a6,-(sp)\n\tjsr _other_c\n\tmovem.l (sp)+,d0-d7/a0-a6\n"
      "\tmove.l _other_next,-(sp)\n\trts\n");

extern UBYTE stub_start[], stub_state[];
static struct AHIRequest rq;

static void begin(void)
{
    ULONG b[15], a[15];
    int i;
    for (i = 0; i < 15; i++)
        b[i] = 0x01010101 * (i + 1);
    call_begin(dev, &rq, b, a);
}

static ULONG *users;
static void leave_on_third(void) { if (delays == 3) *users = 0; }

void test_main(void)
{
    ULONG b[15], a[15], used, first;
    static UBYTE sound[6] = { 1, 2, 3, 4, 5, 6 };
    void *stub;
    UBYTE *run;
    int i, n, held;

    setup_exec();
    set_vector(dev, -30, original);
    set_vector(dev2, -30, original);

    /* install, call, remove */
    nomem = 1;
    check(patch_install(dev, hook) == PATCH_NOMEM && vec(dev) == original, "no memory: device untouched");
    nomem = 0;
    check(patch_install(dev, hook) == PATCH_OK, "install");
    stub = vec(dev);
    check(stub != original && dev->dd_Library.lib_OpenCnt == 1, "stub in the vector, device held");
    check(patch_install(dev, hook) == PATCH_BUSY, "second recorder is refused");
    used = allocated;
    /* original() is C and may change d0/d1/a0/a1: compare the others, and a1 in the callees */
    for (i = 0; i < 15; i++)
        b[i] = 0x01010101 * (i + 1);
    call_begin(dev, &rq, b, a);
    n = 0;
    for (i = 0; i < 15; i++)
        if (i > 1 && i != 8 && i != 9 && a[i] != b[i])
            n++;
    check(!n, "registers preserved");
    check(hook_calls == 1 && hook_req == &rq, "hook gets the request");
    check(orig_calls == 1 && orig_req == &rq, "original gets the request in a1 after the hook spoiled it");
    check(patch_drain(5) && !delays, "drain with nobody inside");
    begin();
    check(hook_calls == 1 && orig_calls == 2, "after drain only the original runs");
    check(patch_remove() && vec(dev) == original && !dev->dd_Library.lib_OpenCnt, "remove");
    first = (ULONG)stub;

    /* second run uses the same memory, also with a task still in the old stub */
    check(patch_install(dev, hook) == PATCH_OK && (ULONG)vec(dev) == first, "second run reuses the stub");
    check(allocated == used, "no memory lost between runs");

    /* drain waits for a task inside the hook */
    users = (ULONG *)(first + (stub_state - stub_start));
    *users = 1;
    check(!patch_drain(2) && delays == 2, "drain gives up while a task is inside");
    on_delay = leave_on_third;
    check(patch_drain(5) && delays == 3, "drain ends when the task leaves");
    on_delay = 0;

    /* another program patched after us */
    other_next = vec(dev);
    set_vector(dev, -30, other);
    hook_calls = orig_calls = 0;
    check(!patch_remove() && vec(dev) == other, "patched over: the other patch stays");
    check(dev->dd_Library.lib_OpenCnt == 1, "patched over: device cannot be expunged");
    begin();
    check(other_calls == 1 && !hook_calls && orig_calls == 1, "patched over: calls pass through");
    check(patch_install(dev2, hook) == PATCH_CONFUSED && vec(dev2) == original, "other device is refused");
    nomem = 1;
    check(patch_install(dev, hook) == PATCH_NOMEM && vec(dev) == other, "no memory for another stub");
    nomem = 0;
    check(patch_install(dev, hook) == PATCH_OK && vec(dev) != other && (ULONG)vec(dev) != first
          && dev->dd_Library.lib_OpenCnt == 2, "next run puts a new stub on top");
    check(patch_install(dev, hook) == PATCH_BUSY, "second recorder is refused by the new stub");
    begin();
    check(other_calls == 2 && hook_calls == 1 && orig_calls == 2, "hook runs once with two stubs");
    check(patch_drain(5) && patch_remove() && vec(dev) == other
          && dev->dd_Library.lib_OpenCnt == 1, "the new stub comes out");
    set_vector(dev, -30, original);

    /* a program that was there before us goes away while we record */
    other_next = original;
    set_vector(dev, -30, other);
    hook_calls = 0;
    patch_install(dev, hook);
    begin();
    set_vector(dev, -30, original);
    patch_drain(5);
    check(hook_calls == 1 && !patch_remove(), "bypassed by an older patch");
    for (i = 0; i < 2; i++) {
        patch_install(dev, hook);
        begin();
        patch_drain(5);
        check(patch_remove() && hook_calls == 2 + i, "later runs record again");
    }
    held = dev->dd_Library.lib_OpenCnt;
    patch_install(dev, hook);
    first = (ULONG)vec(dev);
    patch_drain(5);
    patch_remove();

    /* somebody put the original back over the stub */
    patch_install(dev, hook);
    other_next = vec(dev);
    set_vector(dev, -30, other);
    patch_drain(5);
    patch_remove();
    set_vector(dev, -30, original);
    check(patch_install(dev, hook) == PATCH_OK && (ULONG)vec(dev) == first
          && dev->dd_Library.lib_OpenCnt == held + 1, "original put back by others: installed again");
    patch_drain(5);
    patch_remove();

    /* audio.c on top of it */
    check(audio_open(136) && audio_start() == PATCH_OK, "audio start");
    rq.ahir_Std.io_Command = CMD_WRITE;
    rq.ahir_Std.io_Data = sound;
    rq.ahir_Std.io_Length = 6;
    rq.ahir_Type = 1;
    rq.ahir_Frequency = 22050;
    rq.ahir_Volume = 0x10000;
    rq.ahir_Position = 0x8000;
    begin();
    rq.ahir_Std.io_Command = CMD_STOP;
    begin();
    rq.ahir_Std.io_Command = CMD_WRITE;
    rq.ahir_Std.io_Length = 0;
    begin();
    rq.ahir_Std.io_Length = 100;
    begin();                            /* no room now */
    rq.ahir_Std.io_Length = 0xfffffff0;
    begin();                            /* would wrap around */
    check(audio_blocks == 1 && audio_ring.used == 48 && audio_ring.lost == 2,
          "only writes are stored, losses counted");
    check(ring_peek(&audio_ring, &run, 1000) == 48 && ((ULONG *)run)[0] == BTS_AUDIO
          && ((ULONG *)run)[1] == 38 && ((ULONG *)run)[4] == 22050
          && ((ULONG *)run)[6] == 0x8000 && ((ULONG *)run)[8] == (ULONG)&rq
          && !memcmp(run + 40, sound, 6), "chunk contents");
    ring_release(&audio_ring, 48);
    rq.ahir_Std.io_Length = 6;
    for (i = 0; i < 50; i++) {          /* round and round */
        begin();
        n = ring_peek(&audio_ring, &run, 1000);
        if (n != 48 || memcmp(run + 40, sound, 6))
            break;
        ring_release(&audio_ring, n);
    }
    check(i == 50 && !audio_ring.used, "ring wraps around");
    rq.ahir_Std.io_Length = 88;         /* the whole ring: 136 - 8 - 32, a multiple of 8 */
    begin();
    check(ring_peek(&audio_ring, &run, 1000) == 128, "large block in an empty ring");
    ring_release(&audio_ring, 128);
    check(!unprotected, "reservation made under Disable");
    patch_drain(5);
    patch_remove();
    audio_close();
    check(!forbid && !disable && dev->dd_Library.lib_OpenCnt == held, "Forbid, Disable and opens balanced");
    out(failed ? "RESULT FAIL\n" : "RESULT OK\n");
}
