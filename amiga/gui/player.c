/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The player: a window that shows a recording and lets AHI play its sound. The reading is in
 * mp4/play.c, the window in the pview.c of each toolkit. Everything runs in the main loop in short
 * pieces: player_poll() never waits.
 *
 * The time comes from the EClock and follows the sound, because the two clocks are never the same:
 * when AHI returns a buffer, the time must be where that buffer ended. */
#include <devices/timer.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>
#include "screentape.h"
#include "cgx.h"
#include "gui.h"
#include "play.h"
#include "pview.h"
#include "view.h"

struct Library *CyberGfxBase;

#define AHIST_M16S   1
#define AHIST_S16S   3
#define BUFFERS      2          /* AHI joins one to the other */
#define PER_SECOND   2          /* a buffer is half a second */
#define SLICE        40         /* ms of work, then the window gets a chance */
#define TICK         100        /* ms, at most, until the time is shown again */
#define FAR_OFF      400        /* ms: the time jumps instead of drifting there */
#define STEPS        300        /* of the slider */
#define MARGIN_X     40         /* what the window needs around the picture */
#define MARGIN_Y     110
#define NEVER_SHOWN  0xFFFFFFFFUL

ULONG player_signal;

static struct Play film;
static BOOL loaded;
static ULONG scale;
static UBYTE *line;             /* one row of macroblocks, made smaller */

static BOOL playing;            /* wanted by the user */
static BOOL running;            /* the time goes on, and the sound with it */
static BOOL seeking;            /* the picture is not at `at` yet */
static BOOL closing;
static ULONG at;                /* ms */
static ULONG ticks, rest;       /* the EClock when `at` was right, and what is missing to a whole ms */
static ULONG step;              /* ms of one step of the slider */
static ULONG shown;             /* second in the window */
static ULONG reached;           /* ms: the picture never goes back to correct the time */
static BOOL drawable;           /* the screen of the window can show it */

static struct MsgPort *sound_port, *timer_port;
static struct AHIRequest *request[BUFFERS];
static UBYTE *buffer[BUFFERS];
static BOOL out[BUFFERS];       /* AHI has it */
static ULONG ends[BUFFERS];     /* sample */
static struct AHIRequest *last; /* the last one that was sent, NULL: AHI has none */
static BOOL sound;              /* AHI is open */
static ULONG samples;           /* in a buffer */
static struct timerequest *timer;
static BOOL timer_open, timer_out;

int stopped(void) { return 0; } /* for mix.c */

/* ---- the picture ---- */

static int problem_of(struct Screen *screen)
{
    if (!cgx_GetCyberMapAttr(screen->RastPort.BitMap, CYBRMATTR_ISCYBERGFX))
        return M_NO_RTG;
    return cgx_GetCyberMapAttr(screen->RastPort.BitMap, CYBRMATTR_DEPTH) <= 8 ? M_FEW_COLOURS : -1;
}

void player_draw(struct RastPort *rp, WORD left_edge, WORD top_edge, BOOL all)
{
    const struct Picture *p = &film.p;
    ULONG size = 16 / scale, w = p->width / scale, h = p->height / scale, x, y, n;

    if (!loaded || !drawable)
        return;
    for (y = 0; y < p->mb_height && y * size < h; y++) {
        const UBYTE *touched = p->touched + y * p->mb_width;
        ULONG rows = h - y * size < size ? h - y * size : size;

        for (x = 0; x < p->mb_width; x += n) {
            for (n = 0; x + n < p->mb_width && (all || touched[x + n]); n++)
                ;
            if (n && x * size < w) {
                ULONG left = x * size, columns = w - left < n * size ? w - left : n * size;

                if (scale == 1)
                    cgx_WritePixelArray(p->rgb, left, y * 16, p->stride * 3, rp, left_edge + left,
                                        top_edge + y * size, columns, rows, RECTFMT_RGB);
                else {
                    play_shrink(&film, x, y, n, scale, line, n * size * 3);
                    cgx_WritePixelArray(line, 0, 0, n * size * 3, rp, left_edge + left,
                                        top_edge + y * size, columns, rows, RECTFMT_RGB);
                }
            }
            if (!n)
                n = 1;
        }
    }
}

void player_on_screen(struct Screen *screen)
{
    drawable = screen && problem_of(screen) < 0;
}

/* ---- the time ---- */

static void set_time(ULONG ms)
{
    at = ms;
    ticks = clock_now();
    rest = 0;
}

static ULONG now(void)
{
    if (running) {
        ULONG t = clock_now(), i, limit = film.length;
        unsigned long long n = (unsigned long long)(t - ticks) * 1000 + rest;

        at += (ULONG)(n / clock_rate);
        rest = (ULONG)(n % clock_rate);
        ticks = t;
        if (last) {                     /* never beyond the sound that AHI has */
            ULONG end = 0;

            for (i = 0; i < BUFFERS; i++)
                if (out[i] && ends[i] > end)
                    end = ends[i];
            if (end < film.m.total)
                limit = (ULONG)((unsigned long long)end * 1000 / film.m.rate);
        }
        if (at > limit)
            at = limit;
    }
    return at;
}

/* ---- the sound ---- */

/* FALSE: the sound cannot be read. */
static BOOL send(int i)
{
    struct AHIRequest *r = request[i];
    ULONG from = film.m.at;

    if (from >= film.m.total)
        return TRUE;
    if (play_sound(&film, (int16_t *)buffer[i], samples))
        return FALSE;
    r->ahir_Std.io_Command = CMD_WRITE;
    r->ahir_Std.io_Data = buffer[i];
    r->ahir_Std.io_Length = samples * 2 * film.m.channels;
    r->ahir_Std.io_Offset = 0;
    r->ahir_Type = film.m.channels == 2 ? AHIST_S16S : AHIST_M16S;
    r->ahir_Frequency = film.m.rate;
    r->ahir_Volume = 0x10000;
    r->ahir_Position = 0x8000;
    r->ahir_Link = last;
    SendIO((struct IORequest *)r);
    ends[i] = from + samples < film.m.total ? from + samples : film.m.total;
    out[i] = TRUE;
    last = r;
    return TRUE;
}

/* Takes everything back from AHI. */
static void hush(void)
{
    int i;

    /* First the one that plays: AHI takes the linked one with it. The other way round it keeps a
     * pointer to the one that waited. */
    for (i = 0; i < BUFFERS; i++)
        if (out[i] && request[i] != last && !CheckIO((struct IORequest *)request[i]))
            AbortIO((struct IORequest *)request[i]);
    if (last && !CheckIO((struct IORequest *)last))
        AbortIO((struct IORequest *)last);
    for (i = 0; i < BUFFERS; i++)
        if (out[i]) {
            WaitIO((struct IORequest *)request[i]);
            out[i] = FALSE;
        }
    last = NULL;
}

/* After an error it goes on without. */
static void no_sound(void)
{
    hush();
    CloseDevice((struct IORequest *)request[0]);
    sound = FALSE;
}

static void stop_running(void)
{
    now();
    running = FALSE;
    hush();
}

static void start_running(void)
{
    int i;

    if (sound) {
        play_sound_seek(&film, at);
        for (i = 0; i < BUFFERS && sound; i++)
            if (!send(i))
                no_sound();
    }
    set_time(at);
    running = TRUE;
}

/* Takes back what has been played. FALSE: AHI has nothing left, but there is more to play: we were
 * too slow, or a menu was open for a long time. */
static BOOL poll_sound(void)
{
    struct AHIRequest *r;
    int i;

    while (sound && (r = (struct AHIRequest *)GetMsg(sound_port))) {
        for (i = 0; i < BUFFERS && request[i] != r; i++)
            ;
        out[i] = FALSE;
        if (last == r)
            last = NULL;
        if (r->ahir_Std.io_Error) {
            now();
            no_sound();
            break;
        }
        if (ends[i] < film.m.total) {
            ULONG right = (ULONG)((unsigned long long)ends[i] * 1000 / film.m.rate), is = now();
            LONG wrong = (LONG)(right - is);

            if (!last)
                set_time(right);
            else if (wrong > FAR_OFF || wrong < -FAR_OFF)
                set_time(right);
            else
                at += wrong / 4;
        }
    }
    if (!sound || film.m.at >= film.m.total)
        return TRUE;
    if (!last)
        return FALSE;
    for (i = 0; i < BUFFERS && sound; i++)
        if (!out[i] && !send(i)) {
            now();
            no_sound();
        }
    return TRUE;
}

static void open_sound(void)
{
    ULONG bytes;
    int i;

    samples = film.m.rate / PER_SECOND;
    bytes = samples * 2 * film.m.channels;
    if (!film.m.channels || !(sound_port = CreateMsgPort()))
        return;
    for (i = 0; i < BUFFERS; i++)
        if (!(request[i] = (struct AHIRequest *)CreateIORequest(sound_port, sizeof(**request)))
            || !(buffer[i] = AllocVec(bytes, MEMF_PUBLIC)))
            return;
    request[0]->ahir_Version = 4;
    if (OpenDevice((CONST_STRPTR)"ahi.device", 0, (struct IORequest *)request[0], 0))
        return;
    for (i = 1; i < BUFFERS; i++)       /* as in the example of AHI */
        CopyMem(request[0], request[i], sizeof(**request));
    sound = TRUE;
}

static void close_sound(void)
{
    int i;

    if (sound)
        CloseDevice((struct IORequest *)request[0]);
    sound = FALSE;
    for (i = 0; i < BUFFERS; i++) {
        if (request[i])
            DeleteIORequest((struct IORequest *)request[i]);
        FreeVec(buffer[i]);
        request[i] = NULL;
        buffer[i] = NULL;
    }
    if (sound_port)
        DeleteMsgPort(sound_port);
    sound_port = NULL;
}

/* ---- the alarm ---- */

static void disarm(void)
{
    if (timer_out) {
        AbortIO((struct IORequest *)timer);
        WaitIO((struct IORequest *)timer);
        timer_out = FALSE;
    }
}

static void alarm(ULONG ms)
{
    disarm();
    SetSignal(0, 1UL << timer_port->mp_SigBit);
    timer->tr_node.io_Command = TR_ADDREQUEST;
    timer->tr_time.tv_secs = ms / 1000;
    timer->tr_time.tv_micro = ms % 1000 * 1000 + 1;
    SendIO((struct IORequest *)timer);
    timer_out = TRUE;
}

static BOOL open_alarm(void)
{
    if (!(timer_port = CreateMsgPort())
        || !(timer = (struct timerequest *)CreateIORequest(timer_port, sizeof(*timer)))
        || OpenDevice((CONST_STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)timer, 0))
        return FALSE;
    timer_open = TRUE;
    return TRUE;
}

static void close_alarm(void)
{
    if (timer_open) {
        disarm();
        CloseDevice((struct IORequest *)timer);
    }
    timer_open = FALSE;
    if (timer)
        DeleteIORequest((struct IORequest *)timer);
    if (timer_port)
        DeleteMsgPort(timer_port);
    timer = NULL;
    timer_port = NULL;
}

/* ---- what the user wants ---- */

static void go_to(ULONG ms)
{
    if (running)
        stop_running();
    set_time(ms < film.length ? ms : film.length);
    reached = at;
    seeking = TRUE;
}

/* Only a note, player_poll() does the work: nothing may be closed while the toolkit is still in one of
 * its methods. */
void player_note(enum Note note, ULONG value)
{
    if (!loaded)
        return;
    if (note == NOTE_TOGGLE)
        note = playing ? NOTE_PAUSE : NOTE_PLAY;
    switch (note) {
    case NOTE_PLAY:
        if (playing)
            break;
        playing = TRUE;
        if (now() >= film.length)       /* once more */
            go_to(0);
        break;
    case NOTE_PAUSE:
        playing = FALSE;
        if (running) {
            stop_running();
            seeking = TRUE;             /* the picture may be behind */
        }
        break;
    case NOTE_STOP:
        playing = FALSE;
        go_to(0);
        break;
    case NOTE_SLIDER:
        go_to(value * step);
        break;
    case NOTE_CLOSE:
        closing = TRUE;
        break;
    default:
        break;
    }
}

static void show_time(void)
{
    char times[40];
    ULONG s = at / 1000, all = (film.length + 500) / 1000;

    pview_slider(at / step);
    if (s > all || at >= film.length)
        s = all;
    if (s == shown)
        return;
    shown = s;
    sprintf(times, "%ld:%02ld / %ld:%02ld", (long)(s / 60), (long)(s % 60), (long)(all / 60),
            (long)(all % 60));
    pview_time(times);
}

static BOOL make_window(const char *file)
{
    static char title[40];
    const char *name = file;
    ULONG steps = film.length / step;

    for (; *file; file++)               /* no FilePart(): dos.h has another struct Segment */
        if (*file == '/' || *file == ':')
            name = file + 1;
    sprintf(title, "%.35s", name);
    return pview_create(title, film.p.width / scale, film.p.height / scale, steps ? steps : 1);
}

/* ---- from outside ---- */

static enum Text reason(enum Error e)
{
    switch (e) {
    case E_FILE:            return M_NO_FILE_ACCESS;
    case E_NOT_RECORDING:   return M_NOT_RECORDING;
    case E_VERSION:         return M_NEWER;
    case E_DAMAGED:         return M_DAMAGED;
    case E_NO_PICTURES:     return M_NO_PICTURES;
    case E_SIZE:            return M_TOO_LARGE_PICTURE;
    default:                return M_NO_MEMORY;
    }
}

void player_close(void)
{
    if (loaded && running)
        stop_running();
    pview_close();
    close_sound();
    close_alarm();
    if (loaded)
        play_close(&film);
    loaded = playing = seeking = closing = drawable = FALSE;
    FreeVec(line);
    line = NULL;
    if (CyberGfxBase)
        CloseLibrary(CyberGfxBase);
    CyberGfxBase = NULL;
    player_signal = 0;
}

/* Leaves everything to player_close() after an error. */
static int open_player(const char *file, struct Screen *screen)
{
    enum Error e;
    int problem;

    if (!(CyberGfxBase = OpenLibrary((CONST_STRPTR)CGX_LIBRARY, CGX_VERSION)))
        return M_NO_CGX;
    if ((problem = problem_of(screen)) >= 0)
        return problem;
    file_error = 0;
    e = play_open(&film, file);
    loaded = TRUE;                      /* there is something to close, also after an error */
    if (e)
        return reason(e);
    scale = play_scale(&film, screen->Width - MARGIN_X, screen->Height - MARGIN_Y);
    step = film.length / STEPS > TICK ? film.length / STEPS : TICK;
    shown = NEVER_SHOWN;
    if (!(line = AllocVec(film.p.stride * 3 * 16, MEMF_ANY)) || !open_alarm())
        return M_NO_MEMORY;
    open_sound();                       /* without it there is only the picture */
    if (!make_window(file))
        return M_NO_MEMORY;
    return -1;
}

BOOL player_open(const char *file, struct Screen *screen)
{
    int problem;

    player_close();
    if ((problem = open_player(file, screen)) >= 0) {
        player_close();
        tell(T_CANNOT_PLAY, text((enum Text)problem));
        return FALSE;
    }
    player_signal = 1UL << timer_port->mp_SigBit | (sound_port ? 1UL << sound_port->mp_SigBit : 0);
    show_time();
    if (!pview_open()) {
        player_close();
        tell(T_NO_START, NULL);
        return FALSE;
    }
    playing = TRUE;
    go_to(0);
    return TRUE;
}

BOOL player_poll(void)
{
    uint32_t next;
    ULONG t;
    enum Error e;
    int more = 0;

    if (!loaded)
        return FALSE;
    pview_poll();
    if (view_hidden()) {
        if (playing)
            player_note(NOTE_PAUSE, 0);
    } else if (!pview_visible() || !drawable)
        closing = TRUE;                 /* it came back on a screen that is too small or has few colours */
    if (closing) {
        player_close();
        return FALSE;
    }
    if (timer_out && CheckIO((struct IORequest *)timer))
        disarm();
    if (running && !poll_sound()) {
        stop_running();
        start_running();
    }
    t = now();
    if (t < reached)
        t = reached;
    reached = t;
    if (running || seeking) {
        if ((e = play_to(&film, t, SLICE, &more))) {
            player_close();
            tell(T_CANNOT_PLAY, text(reason(e)));
            return FALSE;
        }
        if (!more || !seeking) {        /* on the way to another place there is nothing to see */
            pview_show();
            play_shown(&film);
        }
        if (!more)
            seeking = FALSE;
    }
    if (running && t >= film.length) {
        playing = FALSE;
        stop_running();
        at = film.length;               /* the clock of the sound can be a little behind */
        seeking = more != 0;
    }
    if (playing && !running && !seeking)
        start_running();
    show_time();
    if (more)
        return TRUE;
    if (running && !timer_out) {
        t = now();
        next = t + TICK;
        if (!play_next(&film, &next) && next > t + TICK)
            next = t + TICK;
        alarm(next > t ? next - t : 1);
    }
    return FALSE;
}
