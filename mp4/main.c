/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* screentape-mp4: makes an MP4 file from a recording, on the Amiga itself.
 * The files and the memory are in io_amiga.c. */
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include <strings.h>
#include "movie.h"
#include "progress.h"

#define TEMPLATE "FROM/A,TO"

/* The encoders keep large tables there: with the 4 KB of a Shell the memory next to it would be
 * overwritten. __stkinit() of libnix changes to a stack of this size, AmigaOS 4 reads the text. */
#ifdef __amigaos4__
static const char stack[] __attribute__((used)) = "$STACK:200000";
#else
unsigned long __stack = 200000;
extern void __stkinit(void);
void *const use_stkinit __attribute__((used)) = __stkinit;

/* The one of libnix would end the program at CTRL-C and leave half a file. */
void __chkabort(void) { }
#endif

static const char version[] __attribute__((used)) = "$VER: screentape-mp4 " VERSION " (" DATE ") (C) Michele Dipace, GPL 3 or later";

static int stop, shown;

int stopped(void)
{
    if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
        stop = 1;
    return stop;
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
