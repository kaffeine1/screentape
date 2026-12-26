/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* BeginIO() patch that can always be left behind safely.
 *
 * The stub lives in memory of its own, under a public semaphore, and is never
 * freed (about 150 bytes; later runs use it again if it could be taken out of the
 * device). The program itself can go away as soon as patch_drain() says that nobody
 * is in the hook.
 */
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "screentape.h"

#ifdef __amigaos4__
#include <exec/execbase.h>       /* CACRF_ */
#include <exec/interfaces.h>
#include <stddef.h>
/* Not the name of the 68k version: that one can run here too, and must not find our PatchMem. */
#define PATCH_NAME  "screentape.os4.beginio.1"
#else
#define LVO_BEGINIO (-30)
#define PATCH_NAME  "screentape.beginio.1"      /* change it if PatchMem changes */
#endif

extern UBYTE stub_start[], stub_state[], stub_end[];

struct StubState {              /* same layout as in stub.s */
    volatile ULONG users;
    volatile PatchHook hook;
    APTR original;
};

struct PatchMem {
    struct SignalSemaphore sem; /* held while a program is recording */
    char name[sizeof(PATCH_NAME) + 5];  /* 22: keeps code on a longword */
    struct Device *dev;         /* device the stub is in, or NULL */
    struct StubState *state;
    ULONG code[1];
};

static struct PatchMem *pm;

#ifdef __amigaos4__
/* exec calls the BeginIO method of this interface for DoIO(), SendIO() and BeginIO(), also when
 * a 68k program calls them, and the 68k vector of ahi.device ends there too: one patch sees all,
 * a second one on the 68k vector would see those calls twice. */
static struct DeviceManagerInterface *methods(struct Device *dev)
{
    struct Library *l = &dev->dd_Library;

    return l->lib_ABIVersion == LIBABI_MIFACE
        ? ((struct ExtendedLibrary *)((UBYTE *)l + l->lib_PosSize))->IDevice : NULL;
}

static APTR vector(struct Device *dev)
{
    return (APTR)methods(dev)->BeginIO;
}

static void set_vector(struct Device *dev, APTR f)
{
    SetMethod((struct Interface *)methods(dev), offsetof(struct DeviceManagerInterface, BeginIO), f);
}

/* Only MEMF_EXECUTABLE memory can run. The allocation may break Forbid(). */
#define ALLOC(n)   AllocVecTags(n, AVT_Type, MEMF_EXECUTABLE, AVT_ClearWithValue, 0, TAG_DONE)
#define FREE(p, n) FreeVec(p)
#define FLUSH(p, n) CacheClearE(p, n, CACRF_ClearI | CACRF_ClearD)
#else
/* Address in the jump table: JMP abs.l is a word, then the address. */
static APTR vector(struct Device *dev)
{
    return *(APTR *)((UBYTE *)dev + LVO_BEGINIO + 2);
}

#define set_vector(dev, f) (SetFunction((struct Library *)(dev), LVO_BEGINIO, f), CacheClearU())
#define ALLOC(n)   AllocMem(n, MEMF_PUBLIC | MEMF_CLEAR)
#define FREE(p, n) FreeMem(p, n)
#define FLUSH(p, n) CacheClearU()
#endif

static struct PatchMem *create(void)
{
    ULONG len = stub_end - stub_start;
    struct PatchMem *p = ALLOC(sizeof(*p) + len);
    if (!p)
        return NULL;
    memcpy(p->code, stub_start, len);
    p->state = (struct StubState *)((UBYTE *)p->code + (stub_state - stub_start));
    strcpy(p->name, PATCH_NAME);
    p->sem.ss_Link.ln_Name = p->name;
    FLUSH(p->code, len);
    return p;
}

int patch_install(struct Device *dev, PatchHook hook)
{
    struct PatchMem *p, *fresh;
    int rc = PATCH_OK;

#ifdef __amigaos4__
    if (!methods(dev) || (methods(dev)->Data.Flags & IFLF_PROTECTED))
        return PATCH_FOREIGN;
#endif
    fresh = create();
    Forbid();
    p = (struct PatchMem *)FindSemaphore((STRPTR)PATCH_NAME);
    if (!p && fresh) {
        p = fresh;
        fresh = NULL;
        AddSemaphore(&p->sem);
    }
    if (!p)
        rc = PATCH_NOMEM;
    else if (!AttemptSemaphore(&p->sem))
        rc = PATCH_BUSY;
    else {
        /* Somebody may have put the original back over our stub. */
        if (p->dev && p->dev == dev && vector(dev) == p->state->original) {
            p->dev = NULL;
            dev->dd_Library.lib_OpenCnt--;
        }
        /* Another vector: our stub may be called by it, or by nobody any more. That
         * cannot be told, so it stays there, passing calls on, and a new one goes on top. */
        if (p->dev == dev && vector(dev) != (APTR)p->code) {
            if (fresh) {
                RemSemaphore(&p->sem);
                ReleaseSemaphore(&p->sem);
                p = fresh;
                fresh = NULL;
#ifdef __amigaos4__
                AddSemaphore(&p->sem);  /* initialises it: take it afterwards */
                AttemptSemaphore(&p->sem);
#else
                AttemptSemaphore(&p->sem);
                AddSemaphore(&p->sem);
#endif
            } else {
                ReleaseSemaphore(&p->sem);
                rc = PATCH_NOMEM;
            }
        }
        if (rc != PATCH_OK)
            ;
        else if (!p->dev) {
            /* Set the original first: the stub can run right after SetFunction(). */
            p->state->original = vector(dev);
            set_vector(dev, (APTR)p->code);
            p->dev = dev;
            dev->dd_Library.lib_OpenCnt++;  /* the device stays while the stub is in it */
        } else if (p->dev != dev) {
            ReleaseSemaphore(&p->sem);
            rc = PATCH_CONFUSED;
        }
        if (rc == PATCH_OK) {
            pm = p;
            p->state->hook = hook;
        }
    }
    Permit();

    if (fresh)
        FREE(fresh, sizeof(*fresh) + (stub_end - stub_start));
    return rc;
}

BOOL patch_drain(ULONG ticks)
{
    if (!pm)
        return TRUE;
    pm->state->hook = NULL;
    while (pm->state->users) {
        if (!ticks--)
            return FALSE;
        Delay(1);
    }
    return TRUE;
}

BOOL patch_remove(void)
{
    struct PatchMem *p = pm;
    APTR now;
    BOOL out = FALSE;

    if (!p)
        return TRUE;
    Forbid();
    now = vector(p->dev);
    if (now == (APTR)p->code) {
        set_vector(p->dev, p->state->original);
        out = TRUE;
    } else if (now == p->state->original)
        out = TRUE;
    if (out) {
        p->dev->dd_Library.lib_OpenCnt--;
        p->dev = NULL;
    }
    pm = NULL;
    ReleaseSemaphore(&p->sem);
    Permit();
    return out;
}
