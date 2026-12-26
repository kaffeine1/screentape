/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* screentape-rec: records a window or a screen, and what is written to ahi.device.
 *
 * Uses dos.library for all output: the stdio of libnix ends the program on
 * CTRL-C without any cleanup. */
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "screentape.h"

#define TEMPLATE "FILE/A,SECONDS/N,FPS/N,WINDOW/K,PUBSCREEN/K,LEFT/K/N,TOP/K/N," \
                 "WIDTH/K/N,HEIGHT/K/N,HOTKEY/K,WAIT/S"
#define DEFAULT_FPS  20
#define DEFAULT_KEY  "amiga r"
#define AUDIO_BYTES  (1024 * 1024)
#define VIDEO_BYTES  (8 * 1024 * 1024)
#define MAX_SECONDS  3600       /* the 32 bit tick counter wraps after 6000 */
#define MAX_FPS      50
#define DRAIN_TICKS  250

/* For the Version command. */
static const char version[] __attribute__((used)) = "$VER: screentape-rec " VERSION " (" DATE ") (C) Michele Dipace, GPL 3 or later";

#ifdef __amigaos4__
static const char stack[] __attribute__((used)) = "$STACK:65536";
#endif

static struct Video video;

static void say(const char *text)
{
    Printf((CONST_STRPTR)"screentape-rec: %s\n", (ULONG)text);
}

static BOOL stopped(void)
{
    if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) {
        say("stopped by CTRL-C");
        return TRUE;
    }
    if (hotkey_poll() != HOTKEY_NONE) {
        say("stopped");
        return TRUE;
    }
    return FALSE;
}

/* FALSE: ended before it began. */
static BOOL wait_for_key(const char *key)
{
    int k = HOTKEY_NONE;

    Printf((CONST_STRPTR)"screentape-rec: press %s to start, and again to stop\n", (ULONG)key);
    while (k == HOTKEY_NONE) {
        if (Wait(hotkey_signal | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
            return FALSE;
        k = hotkey_poll();
    }
    return k == HOTKEY_PRESSED;
}

/* Returns the length in ticks. */
static ULONG capture(ULONG secs, ULONG fps)
{
    ULONG step = clock_rate / fps, end = clock_rate * secs, next = 0, t, took, worst = 0;

    while ((t = clock_now()) < end) {
        if (stopped())
            break;
        if (writer_error)
            break;
        if (t >= next) {
            if (!video_frame(&video)) {
                say("the window has been closed");
                break;
            }
            took = clock_now() - t;
            if (took > worst)
                worst = took;
            next += step;
            /* Too slow for this rate: do not catch up, and sleep a little every time.
             * Above priority 0 the programs being recorded would get no CPU at all. */
            if (next < t + took)
                next = t + took + took / 4;
        }
        writer_poll();
        t = clock_now();
        if (t < next) {
            clock_alarm(next - t);
            /* Wait() clears what it returns: give CTRL-C back for stopped() */
            if (Wait(clock_signal | writer_signal | hotkey_signal | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
                SetSignal(SIGBREAKF_CTRL_C, SIGBREAKF_CTRL_C);
        }
    }
    t = clock_now();
    Printf((CONST_STRPTR)"%lu frames %ldx%ld in %lu s, worst frame %lu ms\n", video.frames,
           (LONG)video.w, (LONG)video.h, t / clock_rate, worst / (clock_rate / 1000));
    return t;
}

static int record_to(const char *name, const struct Source *src, ULONG secs, ULONG fps,
                     const char *key, BOOL wait)
{
    static const char *const patch_error[] = {
        0, "another screentape-rec is recording", "not enough memory",
        "ahi.device was loaded again since the last run, restart the Amiga"
#ifdef __amigaos4__
        , "cannot open ahi.device 4"
#endif
    };
    UBYTE head[BTS_HEADER_SIZE], done[8 + BTS_DONE_SIZE];
    const char *err;
    BOOL idle;
    ULONG length;
    int rc = RETURN_OK, p;

    if (!clock_open()) {
        say("cannot open timer.device");
        return RETURN_FAIL;
    }
    if ((err = hotkey_open(key))) {
        say(err);
        return RETURN_FAIL;
    }
    if (wait && !wait_for_key(key))
        return RETURN_WARN;
    if ((err = video_open(&video, src, VIDEO_BYTES))) {
        say(err);
        return RETURN_FAIL;
    }
    if (!audio_open(AUDIO_BYTES)) {
        say("cannot open ahi.device 4");
        return RETURN_FAIL;
    }
    if (!audio_ring.buf) {
        say("not enough fast memory");
        return RETURN_FAIL;
    }
    bts_header(head, video.w, video.h, clock_rate);
    if (!writer_open(name, head, sizeof(head))) {
        PrintFault(writer_error, (CONST_STRPTR)name);
        return RETURN_FAIL;
    }
    clock_start();
    if ((p = audio_start()) != PATCH_OK) {
        say(patch_error[p]);
        writer_close(NULL, 0);
        DeleteFile((CONST_STRPTR)name);
        return RETURN_FAIL;
    }

    length = capture(secs, fps);

    if (!(idle = patch_drain(DRAIN_TICKS))) {
        say("a program is still sending audio, the last blocks are lost");
        rc = RETURN_WARN;
    }
    writer_flush();
    bts_done(done, length, video.frames, video.lost, audio_blocks, audio_ring.lost);
    if (!writer_close(done, sizeof(done))) {
        PrintFault(writer_error, (CONST_STRPTR)name);
        say("the recording stops there, what is in the file can be used");
        rc = RETURN_FAIL;
    } else
        Printf((CONST_STRPTR)"%s: %lu KB, %lu audio blocks, buffers used up to %lu%% audio, %lu%% video\n",
               (ULONG)name, writer_bytes / 1024, audio_blocks,
               audio_ring.peak / (audio_ring.cap / 100),
               video_ring.peak / (video_ring.cap / 100));
    if (audio_ring.lost || video.lost) {
        Printf((CONST_STRPTR)"screentape-rec: lost %lu audio blocks and %lu frames: disk too slow, or a sound block over 1 MB\n",
               audio_ring.lost, video.lost);
        if (rc < RETURN_WARN)
            rc = RETURN_WARN;
    }

    /* This code and the ring must stay until the last task is out. */
    while (!idle)
        idle = patch_drain(DRAIN_TICKS);
    if (!patch_remove()) {
        say("ahi.device was patched by another program too: a small inactive patch stays");
        if (rc < RETURN_WARN)
            rc = RETURN_WARN;
    }
    return rc;
}

int main(int argc, char **argv)
{
    struct {
        const char *file;
        LONG *secs, *fps;
        const char *window, *pubscreen;
        LONG *left, *top, *width, *height;
        const char *hotkey;
        LONG wait;
    } args;
    struct Source src;
    struct RDArgs *rd;
    LONG secs, fps;
    int rc = RETURN_ERROR;

    (void)argv;
    if (!argc)                  /* started from an icon: no arguments, no output */
        return RETURN_FAIL;
    memset(&args, 0, sizeof(args));
    memset(&src, 0, sizeof(src));
    rd = ReadArgs((CONST_STRPTR)TEMPLATE, (LONG *)&args, NULL);
    if (!rd) {
        PrintFault(IoErr(), (CONST_STRPTR)"screentape-rec");
        return RETURN_ERROR;
    }
    secs = args.secs ? *args.secs : MAX_SECONDS;
    fps = args.fps ? *args.fps : DEFAULT_FPS;
    src.window = args.window;
    src.pubscreen = args.pubscreen;
    if (args.left) src.left = *args.left;
    if (args.top) src.top = *args.top;
    if (args.width) src.width = *args.width;
    if (args.height) src.height = *args.height;
    if (secs < 1 || secs > MAX_SECONDS)
        Printf((CONST_STRPTR)"screentape-rec: SECONDS must be 1 to %ld\n", (LONG)MAX_SECONDS);
    else if (fps < 1 || fps > MAX_FPS)
        Printf((CONST_STRPTR)"screentape-rec: FPS must be 1 to %ld\n", (LONG)MAX_FPS);
    else if (args.window && (args.left || args.top || args.width || args.height))
        say("use either WINDOW or an area, not both");
    else {
        rc = record_to(args.file, &src, secs, fps, args.hotkey ? args.hotkey : DEFAULT_KEY,
                       args.wait != 0);
        writer_close(NULL, 0);
        audio_close();
        video_close(&video);
        hotkey_close();
        clock_close();
    }
    FreeArgs(rd);
    return rc;
}
