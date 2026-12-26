/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The player: a window that shows a recording and lets AHI play its sound. The reading is in
 * mp4/play.c. Everything runs in the main loop in short pieces: player_poll() never waits.
 *
 * The time comes from the EClock and follows the sound, because the two clocks are never the same:
 * when AHI returns a buffer, the time must be where that buffer ended. */
#include <devices/timer.h>
#include <libraries/iffparse.h>
#include <libraries/mui.h>
#include <proto/alib.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <stdio.h>
#include <string.h>
#include "screentape.h"
#include "gui.h"
#include "play.h"

#define CYBRMATTR_DEPTH      0x80000007UL
#define CYBRMATTR_ISCYBERGFX 0x80000008UL
#define RECTFMT_RGB          0
ULONG cgx_WritePixelArray(APTR src, ULONG sx, ULONG sy, ULONG mod, struct RastPort *rp,
                          ULONG dx, ULONG dy, ULONG w, ULONG h, ULONG fmt);
ULONG cgx_GetCyberMapAttr(struct BitMap *bm, ULONG attr);
struct Library *CyberGfxBase;

#define AHIST_M16S   1
#define AHIST_S16S   3
#define BUFFERS      2          /* AHI joins one to the other */
#define PER_SECOND   2          /* a buffer is half a second */
#define SLICE        40         /* ms of work, then the window gets a chance */
#define TICK         100        /* ms, at most, until the time is shown again */
#define FAR          400        /* ms: the time jumps instead of drifting there */
#define STEPS        300        /* of the slider */
#define MARGIN_X     40         /* what the window needs around the picture */
#define MARGIN_Y     110
#define NEVER_SHOWN  0xFFFFFFFFUL

/* From the gadgets to the picture. They only leave a note, player_poll() does the work: nothing may
 * be closed while MUI is still in one of its methods. */
#define METHOD_NOTE (TAG_USER | 0x53540001UL)
#define METHOD_SHOW (TAG_USER | 0x53540002UL)    /* MUI_Redraw() is only allowed in a method */
enum Note { NOTE_PLAY = 1, NOTE_PAUSE, NOTE_STOP, NOTE_TOGGLE, NOTE_SLIDER, NOTE_CLOSE };
struct NoteMessage { ULONG MethodID; ULONG note, value; };

ULONG player_signal;

static struct MUI_CustomClass *class;
static Object *app, *win, *picture, *slider, *clock_text;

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

static void draw(Object *o, BOOL all)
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
                    cgx_WritePixelArray(p->rgb, left, y * 16, p->stride * 3, _rp(o), _mleft(o) + left,
                                        _mtop(o) + y * size, columns, rows, RECTFMT_RGB);
                else {
                    play_shrink(&film, x, y, n, scale, line, n * size * 3);
                    cgx_WritePixelArray(line, 0, 0, n * size * 3, _rp(o), _mleft(o) + left,
                                        _mtop(o) + y * size, columns, rows, RECTFMT_RGB);
                }
            }
            if (!n)
                n = 1;
        }
    }
}

static void take_note(ULONG note, ULONG value);

static ULONG dispatcher(register struct IClass *cl __asm("a0"), register Object *o __asm("a2"),
                        register Msg msg __asm("a1"))
{
    ULONG result;

    switch (msg->MethodID) {
    case MUIM_AskMinMax: {
        struct MUI_MinMax *m;
        WORD w = film.p.width / scale, h = film.p.height / scale;

        DoSuperMethodA(cl, o, msg);
        /* Only now: in MUI 5 the superclass puts the pointer there, before it is NULL. */
        if (!(m = ((struct MUIP_AskMinMax *)msg)->MinMaxInfo))
            return 0;
        m->MinWidth += w;
        m->DefWidth += w;
        m->MaxWidth += w;
        m->MinHeight += h;
        m->DefHeight += h;
        m->MaxHeight += h;
        return 0;
    }
    case MUIM_Draw:
        result = DoSuperMethodA(cl, o, msg);
        if (((struct MUIP_Draw *)msg)->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE))
            draw(o, (((struct MUIP_Draw *)msg)->flags & MADF_DRAWOBJECT) != 0);
        return result;
    case MUIM_Setup:                    /* it may be another screen after the window was hidden */
        result = DoSuperMethodA(cl, o, msg);
        drawable = result && problem_of(_screen(o)) < 0;
        return result;
    case METHOD_SHOW:
        MUI_Redraw(o, MADF_DRAWUPDATE);
        return 0;
    case METHOD_NOTE:
        take_note(((struct NoteMessage *)msg)->note, ((struct NoteMessage *)msg)->value);
        return 0;
    }
    return DoSuperMethodA(cl, o, msg);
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
            else if (wrong > FAR || wrong < -FAR)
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

/* ---- the window ---- */

static void go_to(ULONG ms)
{
    if (running)
        stop_running();
    set_time(ms < film.length ? ms : film.length);
    reached = at;
    seeking = TRUE;
}

static void take_note(ULONG note, ULONG value)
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
    }
}

static void show_time(void)
{
    static char lines[2][40];           /* MUI does not look again at the same address */
    static int which;
    ULONG s = at / 1000, all = (film.length + 500) / 1000;

    nnset(slider, MUIA_Numeric_Value, at / step);
    if (s > all || at >= film.length)
        s = all;
    if (s == shown)
        return;
    shown = s;
    which ^= 1;
    sprintf(lines[which], "%ld:%02ld / %ld:%02ld", (long)(s / 60), (long)(s % 60),
            (long)(all / 60), (long)(all % 60));
    set(clock_text, MUIA_Text_Contents, (ULONG)lines[which]);
}

static Object *tape(ULONG image)
{
    return ImageObject,
        ImageButtonFrame,
        MUIA_Background, MUII_ButtonBack,
        MUIA_InputMode, MUIV_InputMode_RelVerify,
        MUIA_Image_Spec, image,
        MUIA_Image_FreeVert, TRUE,
        MUIA_CycleChain, TRUE,
    End;
}

static void note_when_pressed(Object *o, ULONG note)
{
    DoMethod(o, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)picture, 3, METHOD_NOTE, note, 0);
}

static BOOL make_window(const char *file)
{
    static char title[40];
    const char *name = file;
    Object *play, *pause, *stop;
    ULONG steps = film.length / step;

    for (; *file; file++)               /* no FilePart(): dos.h has another struct Segment */
        if (*file == '/' || *file == ':')
            name = file + 1;
    sprintf(title, "%.35s", name);
    win = WindowObject,                 /* without an ID: it would keep the size of the last film */
        MUIA_Window_Title, (ULONG)title,
        MUIA_HelpNode, (ULONG)"Player",
        WindowContents, (ULONG)(VGroup,
            Child, (ULONG)(HGroup,      /* the picture stays as it is, the window may be wider */
                Child, (ULONG)HSpace(0),
                Child, (ULONG)(picture = NewObject(class->mcc_Class, NULL,
                    TextFrame,
                    MUIA_InnerLeft, 0, MUIA_InnerTop, 0, MUIA_InnerRight, 0, MUIA_InnerBottom, 0,
                    MUIA_FillArea, FALSE,
                    TAG_DONE)),
                Child, (ULONG)HSpace(0),
            End),
            Child, (ULONG)(HGroup,
                Child, (ULONG)(play = tape(MUII_TapePlay)),
                Child, (ULONG)(pause = tape(MUII_TapePause)),
                Child, (ULONG)(stop = tape(MUII_TapeStop)),
                Child, (ULONG)(slider = SliderObject,
                    MUIA_Numeric_Min, 0,
                    MUIA_Numeric_Max, steps ? steps : 1,
                    MUIA_Slider_Quiet, TRUE,
                    MUIA_CycleChain, TRUE,
                End),
                Child, (ULONG)(clock_text = TextObject,
                    MUIA_FixWidthTxt, (ULONG)"000:00 / 000:00",
                    MUIA_Text_PreParse, (ULONG)"\33r",
                End),
            End),
        End),
    End;
    if (!win)
        return FALSE;
    note_when_pressed(play, NOTE_PLAY);
    note_when_pressed(pause, NOTE_PAUSE);
    note_when_pressed(stop, NOTE_STOP);
    DoMethod(slider, MUIM_Notify, MUIA_Numeric_Value, MUIV_EveryTime,
             (ULONG)picture, 3, METHOD_NOTE, NOTE_SLIDER, MUIV_TriggerValue);
    DoMethod(win, MUIM_Notify, MUIA_Window_InputEvent, (ULONG)"space",
             (ULONG)picture, 3, METHOD_NOTE, NOTE_TOGGLE, 0);
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             (ULONG)picture, 3, METHOD_NOTE, NOTE_CLOSE, 0);
    set(win, MUIA_Window_ActiveObject, (ULONG)slider);
    return TRUE;
}

/* ---- from outside ---- */

static BOOL is_set(Object *o, ULONG attr)
{
    ULONG v = 0;                        /* GetAttr() always writes 4 bytes: a BOOL is too small */

    GetAttr(attr, o, &v);
    return v != 0;
}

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
    if (win) {
        set(win, MUIA_Window_Open, FALSE);
        DoMethod(app, OM_REMMEMBER, (ULONG)win);
        MUI_DisposeObject(win);
        win = NULL;
    }
    close_sound();
    close_alarm();
    if (loaded)
        play_close(&film);
    loaded = playing = seeking = closing = drawable = FALSE;
    FreeVec(line);
    line = NULL;
    if (class)
        MUI_DeleteCustomClass(class);
    class = NULL;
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

    if (!(CyberGfxBase = OpenLibrary((CONST_STRPTR)"cybergraphics.library", 40)))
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
    if (!(line = AllocVec(film.p.stride * 3 * 16, MEMF_ANY)) || !open_alarm()
        || !(class = MUI_CreateCustomClass(NULL, (CONST_STRPTR)MUIC_Area, NULL, 0, (APTR)dispatcher)))
        return M_NO_MEMORY;
    open_sound();                       /* without it there is only the picture */
    if (!make_window(file))
        return M_NO_MEMORY;
    return -1;
}

BOOL player_open(Object *application, const char *file, struct Screen *screen)
{
    int problem;

    player_close();
    app = application;
    if ((problem = open_player(file, screen)) >= 0) {
        player_close();
        tell(T_CANNOT_PLAY, text((enum Text)problem));
        return FALSE;
    }
    player_signal = 1UL << timer_port->mp_SigBit | (sound_port ? 1UL << sound_port->mp_SigBit : 0);
    DoMethod(app, OM_ADDMEMBER, (ULONG)win);
    show_time();
    set(win, MUIA_Window_Open, TRUE);
    if (!is_set(win, MUIA_Window_Open)) {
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
    ULONG next, t;
    enum Error e;
    int more = 0;

    if (!loaded)
        return FALSE;
    if (is_set(app, MUIA_Application_Iconified)) {
        if (playing)
            take_note(NOTE_PAUSE, 0);
    } else if (!is_set(win, MUIA_Window_Open) || !drawable)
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
            DoMethod(picture, METHOD_SHOW);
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
