/* btsrec FILE SECONDS FPS: records the window "Say" and what is written to
 * ahi.device.
 *
 * Uses dos.library for all output: the stdio of libnix ends the program on
 * CTRL-C without any cleanup. */
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "btsrec.h"

#define WINDOW_TITLE "Say"
#define AUDIO_BYTES  (4 * 1024 * 1024)
#define VIDEO_BYTES  (40 * 1024 * 1024)
#define MAX_SECONDS  3600       /* the 32 bit tick counter wraps after 6000 */
#define MAX_FPS      50         /* Delay() counts in 1/50 s */
#define DRAIN_TICKS  250

static struct Video video;

static void say(const char *text)
{
    Printf((CONST_STRPTR)"btsrec: %s\n", (ULONG)text);
}

static void capture(ULONG secs, ULONG fps)
{
    ULONG step = clock_rate / fps, end = clock_rate * secs, next = 0, t, worst = 0;

    while ((t = clock_now()) < end) {
        ULONG done, wait;
        if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) {
            say("stopped by CTRL-C");
            break;
        }
        if (video_full(&video)) {
            Printf((CONST_STRPTR)"btsrec: video memory full after %lu s\n", t / clock_rate);
            break;
        }
        video_frame(&video);
        done = clock_now();
        if (done - t > worst)
            worst = done - t;
        next += step;
        if (next > done) {
            wait = (next - done) * 50 / clock_rate;
            Delay(wait ? wait : 1);
        } else
            next = done;
    }
    Printf((CONST_STRPTR)"%lu frames %ldx%ld, worst frame %lu ms\n", video.frames,
           (LONG)video.w, (LONG)video.h, worst / (clock_rate / 1000));
}

static BOOL save(BPTR f)
{
    UBYTE h[BTS_HEADER_SIZE];

    bts_header(h, video.w, video.h, clock_rate, audio.used, video.used);
    return Write(f, h, sizeof(h)) == sizeof(h)
        && Write(f, audio.buf, audio.used) == (LONG)audio.used
        && Write(f, video.buf, video.used) == (LONG)video.used;
}

static int record_to(const char *name, ULONG secs, ULONG fps)
{
    static const char *const patch_error[] = {
        0, "another btsrec is recording", "not enough memory",
        "ahi.device was loaded again since the last run, restart the Amiga"
    };
    const char *err;
    BOOL idle;
    LONG ioerr = 0;
    BPTR f;
    int rc = RETURN_OK, p;

    if (!clock_open()) {
        say("cannot open timer.device");
        return RETURN_FAIL;
    }
    if ((err = video_open(&video, WINDOW_TITLE, VIDEO_BYTES))) {
        say(err);
        return RETURN_FAIL;
    }
    if (!audio_open(AUDIO_BYTES)) {
        say("cannot open ahi.device 4");
        return RETURN_FAIL;
    }
    if (!audio.buf) {
        say("not enough fast memory");
        return RETURN_FAIL;
    }
    /* Before recording: a wrong path must not cost a take. */
    if (!(f = Open((CONST_STRPTR)name, MODE_NEWFILE))) {
        PrintFault(IoErr(), (CONST_STRPTR)name);
        return RETURN_FAIL;
    }
    clock_start();
    if ((p = audio_start()) != PATCH_OK) {
        say(patch_error[p]);
        Close(f);
        DeleteFile((CONST_STRPTR)name);
        return RETURN_FAIL;
    }

    capture(secs, fps);

    if (!(idle = patch_drain(DRAIN_TICKS)))
        say("a program is still sending audio, its last block may be cut");
    if (!save(f)) {
        ioerr = IoErr();
        rc = RETURN_FAIL;
    }
    if (!Close(f) && rc == RETURN_OK) {
        ioerr = IoErr();
        rc = RETURN_FAIL;
    }
    if (rc != RETURN_OK) {
        PrintFault(ioerr, (CONST_STRPTR)name);
        say("the file is not complete");
    } else
        Printf((CONST_STRPTR)"%s: audio %lu bytes in %lu blocks, video %lu bytes\n",
               (ULONG)name, audio.used, audio.blocks, video.used);
    if (audio.lost) {
        Printf((CONST_STRPTR)"btsrec: audio memory full, %lu blocks lost\n", audio.lost);
        if (rc < RETURN_WARN)
            rc = RETURN_WARN;
    }

    /* This code and the buffer must stay until the last task is out. */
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
    struct { STRPTR file; LONG *secs, *fps; } args = { 0, 0, 0 };
    struct RDArgs *rd;
    int rc = RETURN_ERROR;

    (void)argv;
    if (!argc)                  /* started from an icon: no arguments, no output */
        return RETURN_FAIL;
    rd = ReadArgs((CONST_STRPTR)"FILE/A,SECONDS/A/N,FPS/A/N", (LONG *)&args, NULL);
    if (!rd) {
        PrintFault(IoErr(), (CONST_STRPTR)"btsrec");
        return RETURN_ERROR;
    }
    if (*args.secs < 1 || *args.secs > MAX_SECONDS)
        Printf((CONST_STRPTR)"btsrec: SECONDS must be 1 to %ld\n", (LONG)MAX_SECONDS);
    else if (*args.fps < 1 || *args.fps > MAX_FPS)
        Printf((CONST_STRPTR)"btsrec: FPS must be 1 to %ld\n", (LONG)MAX_FPS);
    else {
        rc = record_to((const char *)args.file, *args.secs, *args.fps);
        audio_close();
        video_close(&video);
        clock_close();
    }
    FreeArgs(rd);
    return rc;
}
