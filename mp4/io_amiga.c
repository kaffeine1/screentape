/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Files, memory and time on the Amiga, for screentape-mp4 and for the player in the window.
 * Only dos.library, as in screentape-rec: the stdio of libnix ends the program on CTRL-C without
 * any cleanup. */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "io.h"

#define PIECE    (64 * 1024)            /* never more in one go, see amiga/src/writer.c */

struct File { BPTR fh; };

long file_error;

static void failed(void)
{
    if (!file_error && !(file_error = IoErr()))
        file_error = ERROR_DISK_FULL;
}

struct File *file_open(const char *name, int write)
{
    struct File *f = mem_get(sizeof(*f));

    if (!f)
        file_error = ERROR_NO_FREE_STORE;
    else if (!(f->fh = Open((CONST_STRPTR)name, write ? MODE_NEWFILE : MODE_OLDFILE))) {
        failed();
        mem_free(f);
        f = NULL;
    }
    return f;
}

uint32_t file_read(struct File *f, void *buf, uint32_t n)
{
    uint32_t done = 0;

    while (done < n) {
        LONG want = n - done > PIECE ? PIECE : n - done, got = Read(f->fh, (UBYTE *)buf + done, want);

        if (got < 0)
            failed();
        if (got <= 0)
            break;
        done += got;
    }
    return done;
}

void file_write(struct File *f, const void *buf, uint32_t n)
{
    const UBYTE *p = buf;

    while (n && !file_error) {
        LONG want = n > PIECE ? PIECE : n;

        if (Write(f->fh, (APTR)p, want) != want)
            failed();
        p += want;
        n -= want;
    }
}

void file_seek(struct File *f, uint32_t pos)
{
    if (Seek(f->fh, pos, OFFSET_BEGINNING) == -1)
        failed();
}

uint32_t file_size(struct File *f)
{
#ifdef __amigaos4__
    int64 size = GetFileSize(f->fh);

    return size < 0 ? 0 : size > 0xFFFFFFFFLL ? 0xFFFFFFFFUL : (uint32_t)size;
#else
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    uint32_t size = 0;

    if (fib) {
        if (ExamineFH(f->fh, fib) && fib->fib_Size > 0)
            size = fib->fib_Size;
        FreeDosObject(DOS_FIB, fib);
    }
    return size;
#endif
}

void file_close(struct File *f)
{
    if (!Close(f->fh))
        failed();
    mem_free(f);
}

int file_same(const char *a, const char *b)
{
    BPTR x = Lock((CONST_STRPTR)a, SHARED_LOCK), y = Lock((CONST_STRPTR)b, SHARED_LOCK);
    int same = x && y && SameLock(x, y) == LOCK_SAME;

    if (x)
        UnLock(x);
    if (y)
        UnLock(y);
    return same;
}

void file_delete(const char *name) { DeleteFile((CONST_STRPTR)name); }

void *mem_get(uint32_t n) { return AllocVec(n, MEMF_ANY | MEMF_CLEAR); }
void mem_free(void *p) { FreeVec(p); }

uint32_t milliseconds(void)
{
    struct DateStamp d;

    DateStamp(&d);
    return d.ds_Days * 86400000UL + d.ds_Minute * 60000UL + d.ds_Tick * (1000 / TICKS_PER_SECOND);
}
