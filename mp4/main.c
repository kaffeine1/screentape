/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* screentape-mp4: makes an MP4 file from a recording, on the Amiga itself.
 *
 * Only dos.library for the files, as in screentape-rec: the stdio of libnix ends the program on
 * CTRL-C without any cleanup. */
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include <strings.h>
#include "movie.h"
#include "progress.h"

#define TEMPLATE "FROM/A,TO"
#define PIECE    (64 * 1024)            /* never more in one go, see amiga/src/writer.c */

/* The encoders keep large tables there: with the 4 KB of a Shell the memory next to it would be
 * overwritten. __stkinit() of libnix changes to a stack of this size. */
unsigned long __stack = 200000;
extern void __stkinit(void);
void *const use_stkinit __attribute__((used)) = __stkinit;

/* The one of libnix would end the program at CTRL-C and leave half a file. */
void __chkabort(void) { }

static const char version[] __attribute__((used)) = "$VER: screentape-mp4 " VERSION " (" DATE ") (C) Michele Dipace, GPL 3 or later";

struct File { BPTR fh; };

long file_error;
static int stop, shown;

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
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    uint32_t size = 0;

    if (fib) {
        if (ExamineFH(f->fh, fib) && fib->fib_Size > 0)
            size = fib->fib_Size;
        FreeDosObject(DOS_FIB, fib);
    }
    return size;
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

int stopped(void)
{
    if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
        stop = 1;
    return stop;
}

uint32_t milliseconds(void)
{
    struct DateStamp d;

    DateStamp(&d);
    return d.ds_Days * 86400000UL + d.ds_Minute * 60000UL + d.ds_Tick * (1000 / TICKS_PER_SECOND);
}

void progress(uint32_t percent, uint32_t left)
{
    static uint32_t last = PROGRESS_UNKNOWN;
    struct Progress *p;

    Forbid();                           /* so the window cannot go away with its port */
    p = (struct Progress *)FindPort((CONST_STRPTR)PROGRESS_PORT);
    if (p && p->worker == FindTask(NULL)) {
        p->percent = percent;
        p->left = left;
    }
    Permit();
    if (percent != last && IsInteractive(Output())) {
        Printf((CONST_STRPTR)"\r%3lu%%", percent);
        Flush(Output());
        shown = 1;
    }
    last = percent;
}

/* The recording with .mp4 at the end; `out` has room for 5 characters more. */
static void video_name(const char *from, char *out)
{
    size_t n = strlen(from);

    if (n > 4 && !strcasecmp(from + n - 4, ".dat"))
        n -= 4;
    memcpy(out, from, n);
    strcpy(out + n, ".mp4");
}

int main(int argc, char **argv)
{
    struct { const char *from, *to; } args = { NULL, NULL };
    struct RDArgs *rd;
    struct Summary s;
    char *name = NULL;
    enum Error e;
    int rc = RETURN_OK;

    (void)argv;
    if (!argc)                          /* started from an icon: no arguments, no output */
        return RETURN_FAIL;
    if (!(rd = ReadArgs((CONST_STRPTR)TEMPLATE, (LONG *)&args, NULL))) {
        PrintFault(IoErr(), (CONST_STRPTR)"screentape-mp4");
        return RETURN_ERROR;
    }
    if (!args.to) {
        if ((name = mem_get(strlen(args.from) + 5)))
            video_name(args.from, name);
        args.to = name;
    }
    e = args.to ? movie_make(args.from, args.to, &s) : E_MEMORY;
    if (shown)
        PutStr((CONST_STRPTR)"\r    \r");
    if (e) {
        Printf((CONST_STRPTR)"screentape-mp4: %s\n", (ULONG)movie_error(e));
        if (file_error)
            PrintFault(file_error, (CONST_STRPTR)"screentape-mp4");
        rc = e == E_STOPPED ? RETURN_WARN : RETURN_ERROR;
    } else
        Printf((CONST_STRPTR)"%s: %lu s, %lu pictures, %s, %lu KB\n", (ULONG)args.to, s.seconds, s.pictures,
               (ULONG)(s.sound ? "with sound" : "no sound"), s.bytes / 1024);
    mem_free(name);
    FreeArgs(rd);
    return rc;
}
