/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* ScreenTape: a window to choose what is recorded, and another one to look at it (player.c). The
 * recording is done by the program screentape-rec and the MP4 video by screentape-mp4, see engine.c.
 * What the window looks like is in the view.c of each toolkit, see view.h. */
#include <dos/dos.h>
#include <libraries/locale.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <stdio.h>
#include <string.h>
#include "screentape.h"
#include "gui.h"
#include "logic.h"
#include "progress.h"
#include "pview.h"
#include "view.h"
/* A name of our own: with the usual one libnix would open the library too, and need it. */
#define LOCALE_BASE_NAME locale_base
static struct LocaleBase *locale_base;
#include <proto/locale.h>

#define SUPPORT "www.patreon.com/c/kaffeine1\ngithub.com/sponsors/kaffeine1\nko-fi.com/kaffeine1"

#ifdef __amigaos4__
#include <signal.h>
#endif

const char version[] __attribute__((used)) =
    "$VER: " TITLE " " VERSION " (" DATE ") (C) Michele Dipace, GPL 3 or later";

static struct Entry entries[MAX_WINDOWS], fresh[MAX_WINDOWS];
static int entry_count;
static struct Entry chosen;     /* the entry the user picked, valid if have_chosen */
static BOOL have_chosen;

static struct Area area;        /* what the user drew */
static enum { NOT_DRAWING, HIDING, DRAWING } drawing;

static BOOL recording, making;  /* what runs: at most one of them */
static BOOL stopping, quitting;
static BOOL has_summary;        /* the last result is shown: leave it there */
static char auto_name[40];      /* the last name we proposed */
static char path[PATH_SIZE];    /* of the running recording */
static char video_path[PATH_SIZE];      /* of the video that is being made */
static char latest[PATH_SIZE];  /* the recording that is played, or empty */
static char latest_drawer[PATH_SIZE];   /* what the gadget said then */
static char saved[120], facts[1500];    /* about the last recording, or empty */
static ULONG wanted;            /* its length in seconds, 0 for "until I stop it" */
static BOOL just_back;          /* the buttons have just changed by themselves: ignore old keys */
static ULONG fps;               /* same */
static char arguments[PATH_SIZE * 2 + 400];

static const ULONG fps_of[] = { 10, 20, 25 };
static const ULONG seconds_of[] = { 3600, 10, 30, 60, 300, 1800 };
static const char *const stop_keys[] = { "Amiga R", "Amiga S", "Amiga Esc", "Amiga F10", NULL };

/* ---- small helpers ---- */

static LONG request(const char *buttons, enum Text format, const char *arg, const char *more)
{
    static char message[1500];

    sprintf(message, text(format), arg, more);
    return view_ask(buttons, message);
}

static void about(void)
{
    static char message[1500];

    sprintf(message, text(T_ABOUT), VERSION, SUPPORT);
    view_about(message);
}

static LONG ask(enum Text buttons, enum Text format, const char *arg)
{
    return request(text(buttons), format, arg, NULL);
}

void tell(enum Text format, const char *arg)
{
    request("*_OK", format, arg, NULL);
}

static BOOL exists(const char *file)
{
    BPTR lock = Lock((CONST_STRPTR)file, ACCESS_READ);

    if (lock)
        UnLock(lock);
    return lock != 0;
}

static struct Catalog *catalog;

static const char *from_catalog(enum Text id, const char *english)
{
    return (const char *)GetCatalogStr(catalog, id, (CONST_STRPTR)english);
}

/* Only a catalog of this version: another one can have other texts under the same numbers. */
static struct Catalog *open_catalog(const char *name, CONST_STRPTR its_language)
{
    return OpenCatalog(NULL, (CONST_STRPTR)name, OC_Language, (ULONG)its_language, OC_BuiltInLanguage,
                       (ULONG)"english", OC_Version, CATALOG_VERSION, TAG_DONE);
}

/* The first of the user's languages that has a catalog, else English. OpenCatalog() looks in
 * LOCALE:Catalogs. It should look in the drawer Catalogs beside us too, but in locale.library
 * 47.31 this depends on what Lock() leaves in the flags of the CPU: so we name the file. */
static void open_language(void)
{
    char name[100];
    struct Locale *l;
    int i;

    if (!(locale_base = (struct LocaleBase *)OpenLibrary((CONST_STRPTR)"locale.library", 38)))
        return;
    if (!(l = OpenLocale(NULL)))
        return;
    for (i = 0; i < 10 && !catalog && l->loc_PrefLanguages[i]; i++) {
        if (!strcmp((const char *)l->loc_PrefLanguages[i], "english"))
            break;
        sprintf(name, "PROGDIR:Catalogs/%.40s/" TITLE ".catalog", l->loc_PrefLanguages[i]);
        if (!(catalog = open_catalog(name, l->loc_PrefLanguages[i])))
            catalog = open_catalog(TITLE ".catalog", l->loc_PrefLanguages[i]);
    }
    CloseLocale(l);
    if (catalog)
        translate = from_catalog;
}

static void close_language(void)
{
    translate = NULL;
    if (locale_base) {
        CloseCatalog(catalog);
        CloseLibrary((struct Library *)locale_base);
    }
}

/* ---- the list ---- */

static BOOL busy(void)
{
    return recording || making;
}

/* What cannot be done now is greyed out. */
static void update_gadgets(void)
{
    enum Widget g;

    for (g = G_LIST; g <= G_VIDEO; g++)
        view_enable(g, !busy());
    view_enable(G_RECORD, !busy() && have_chosen);
    view_enable(G_STOP, busy() && !stopping);
    view_enable(G_PLAY, !recording);    /* its sound would be in the recording */
    view_busy(busy());
    view_enable(G_MENU_VIDEO, !busy());
    view_enable(G_MENU_PLAY, !recording);
}

static int find_chosen(void)
{
    int i;

    if (have_chosen)
        for (i = 0; i < entry_count; i++)
            /* the title of a window may change */
            if (entries[i].window == chosen.window && entries[i].is_area == chosen.is_area)
                return i;
    return NO_ENTRY;
}

static const char *stop_key_name(void)
{
    return stop_keys[view_choice(G_STOP_KEY)];
}

/* With the key in its place. */
static void show_with_key(enum Text format)
{
    char message[300];

    sprintf(message, text(format), stop_key_name());
    view_status(message);
}

static void show_ready(void)
{
    show_with_key(T_READY);
    update_gadgets();
}

/* The two columns of a line. */
static void make_line(char *title, char *size, int i)
{
    const struct Entry *e = &entries[i];
    char *p;

    sprintf(title, "%.80s", i == SCREEN_ENTRY ? text(T_SCREEN) : e->is_area ? text(T_AREA) : e->title);
    for (p = title; *p; p++)
        if ((UBYTE)*p < 32)             /* the view could take it as a command */
            *p = '?';
    sprintf(size, "%d x %d", e->width, e->height);
}

/* Reads the windows again; changes the list only if something is different. */
static void refresh_list(void)
{
    char title[100], size[20];
    int n = windows_read(fresh), old = entry_count, i;

    if (n) {
        if (!area_fits(&area, fresh[SCREEN_ENTRY].width, fresh[SCREEN_ENTRY].height))
            area.width = 0;             /* the screen has another size now */
        if (area.width) {
            fresh[AREA_ENTRY].is_area = TRUE;
            fresh[AREA_ENTRY].width = area.width;
            fresh[AREA_ENTRY].height = area.height;
        } else {                        /* nothing drawn: no line */
            n--;
            memmove(&fresh[AREA_ENTRY], &fresh[AREA_ENTRY + 1], sizeof(*fresh) * (n - AREA_ENTRY));
        }
    }
    if (n == entry_count && !memcmp(fresh, entries, sizeof(*entries) * n))
        return;
    view_list_begin();
    while (old > n)
        view_list_remove(--old);
    for (i = 0; i < n; i++) {           /* the other lines stay, so the list does not scroll */
        if (i < old && !memcmp(&fresh[i], &entries[i], sizeof(*entries)))
            continue;
        entries[i] = fresh[i];
        make_line(title, size, i);
        if (i < old)
            view_list_set(i, title, size);
        else
            view_list_insert(i, title, size);
    }
    entry_count = n;
    i = find_chosen();
    if (i != NO_ENTRY)
        chosen = entries[i];
    view_list_end(i);
}

/* The path of a recording with that name. FALSE if it is too long. */
static BOOL make_path(char *file, const char *n)
{
    strncpy(file, view_string(G_DRAWER), PATH_SIZE - 1);
    file[PATH_SIZE - 1] = 0;
    if (!AddPart((STRPTR)file, (CONST_STRPTR)n, PATH_SIZE - 5))
        return FALSE;
    add_suffix(file, PATH_SIZE);
    return TRUE;
}

static BOOL has_video(const char *file)
{
    char v[PATH_SIZE];

    return video_name(v, sizeof(v), file, 1) && exists(v);
}

/* The first free name: Say-01, Say-02... It must fit into the gadget. */
static void propose_name(const char *base)
{
    char file[PATH_SIZE];
    int i;

    for (i = 1; i < 1000; i++) {
        sprintf(auto_name, "%.22s-%02d", base, i);
        if (!make_path(file, auto_name) || (!exists(file) && !has_video(file)))
            break;
    }
    view_set_string(G_NAME, auto_name);
}

/* The one after the name in the gadget. */
static void propose_next_name(void)
{
    char base[NAME_SIZE];

    strcpy(base, view_string(G_NAME));
    next_base(base, strcmp(base, auto_name) != 0);
    propose_name(base);
}

static void propose_name_of_chosen(void)
{
    char base[NAME_MAX_LEN + 1];

    title_to_name(base, chosen.window ? chosen.title : text(chosen.is_area ? T_AREA_NAME : T_SCREEN_NAME));
    propose_name(*base ? base : "Video");
}

static void choose(int i)
{
    const char *n = view_string(G_NAME);

    chosen = entries[i];
    have_chosen = TRUE;
    if (!*n || !strcmp(n, auto_name))           /* not a name the user typed */
        propose_name_of_chosen();
    has_summary = FALSE;
    show_ready();
}

static void selected(void)
{
    int i = view_list_active();

    if (busy())
        return;
    if (i < 0 || i >= entry_count) {
        /* The window has been closed, which can be the reason why the recording ended: then
         * the summary is what matters. */
        if (have_chosen && !has_summary)
            view_status(text(T_GONE));
        have_chosen = FALSE;
        if (view_has_focus(G_RECORD))
            view_focus(G_NONE);
        update_gadgets();
    } else if (!have_chosen || find_chosen() != i)
        choose(i);
}

/* ---- drawing an area ---- */

static void start_drawing(void)
{
    if (busy() || drawing != NOT_DRAWING)
        return;
    if (view_requester_open()) {        /* it would be in the way */
        tell(T_CLOSE_REQUESTER, NULL);
        return;
    }
    player_close();
    drawing = HIDING;
    view_hide();
    clock_alarm(clock_rate / 2);        /* the windows behind ours need time to redraw */
}

static void stop_drawing(void)
{
    area_close();
    drawing = NOT_DRAWING;
    if (!quitting)
        view_show();
}

static void poll_drawing(void)
{
    switch (area_poll(&area)) {
    case AREA_DONE:
        stop_drawing();
        refresh_list();
        if (entry_count > AREA_ENTRY && entries[AREA_ENTRY].is_area) {
            choose(AREA_ENTRY);
            view_list_select(AREA_ENTRY);
            view_focus(G_RECORD);
        }
        break;
    case AREA_CANCELLED:
        stop_drawing();
        break;
    }
}

/* ---- recording ---- */

/* Makes the drawer if only that is missing. */
static BOOL have_drawer(const char *dir)
{
    BPTR lock;

    if (!*dir)
        return FALSE;
    if (exists(dir))
        return TRUE;
    if ((lock = CreateDir((CONST_STRPTR)dir)))
        UnLock(lock);
    return lock != 0;
}

static void show_progress(void);

static void start_recording(void)
{
    const char *program = engine_find(RECORDER);
    const char *dir = view_string(G_DRAWER);
    const char *n = view_string(G_NAME);

    if (busy() || drawing != NOT_DRAWING || !have_chosen)
        return;
    if (!program) {
        tell(T_NO_ENGINE, NULL);
        return;
    }
    if (view_requester_open()) {        /* it would be in the picture */
        tell(T_CLOSE_REQUESTER, NULL);
        return;
    }
    if (!have_drawer(dir)) {
        tell(T_NO_DRAWER, dir);
        view_focus(G_DRAWER);
        return;
    }
    if (!*n || strpbrk(n, ":/") || !make_path(path, n)) {
        tell(T_NO_NAME, n);
        view_focus(G_NAME);
        return;
    }
    if (exists(path) && !strcmp(n, auto_name)) {        /* the drawer has been changed */
        propose_next_name();
        n = view_string(G_NAME);
        make_path(path, n);
    }
    if (exists(path) && !ask(T_EXISTS_BUTTONS, T_EXISTS, path))
        return;
    if (chosen.window && !windows_front(&chosen)) {
        tell(T_WINDOW_GONE, NULL);
        return;
    }
    fps = fps_of[view_choice(G_QUALITY)];
    if (!make_command(arguments, sizeof(arguments), path, seconds_of[view_choice(G_LENGTH)],
                      fps, chosen.window ? chosen.title : NULL, chosen.is_area ? &area : NULL,
                      stop_key_name())) {
        tell(T_NO_NAME, n);
        return;
    }
    view_save_settings();
    player_close();                     /* or its sound would be recorded */
    if (!engine_start(RECORDER, program, arguments)) {
        tell(T_NO_START, NULL);
        return;
    }
    recording = TRUE;
    stopping = FALSE;
    clock_start();
    wanted = view_choice(G_LENGTH) ? seconds_of[view_choice(G_LENGTH)] : 0;
    show_with_key(T_RECORDING);
    show_progress();
    view_focus(G_NONE);                 /* or a grey gadget would keep the frame */
    update_gadgets();
    view_hide();
}

static void stop_work(void)
{
    if (!busy() || stopping)
        return;
    stopping = TRUE;
    engine_stop();
    view_focus(G_NONE);
    if (recording)
        view_status(text(T_STOPPING));
    else
        show_progress();
    update_gadgets();
}

static BOOL read_file(struct Result *r)
{
    UBYTE head[32], tail[32];
    BPTR f = Open((CONST_STRPTR)path, MODE_OLDFILE);
    BOOL ok;

    if (!f)
        return FALSE;
    ok = Read(f, head, 32) == 32 && Seek(f, -32, OFFSET_END) != -1 && Read(f, tail, 32) == 32
         && read_result(r, head, tail);
    Close(f);
    return ok;
}

/* ---- the video ---- */

/* In the bar: the time of the recording, or how far the video is. */
static void show_progress(void)
{
    char line[GAUGE_SIZE], *p = line;
    ULONG left, now;

    if (recording && stopping)
        return;                         /* the time stays */
    if (recording) {
        now = clock_now() / clock_rate;
        if (wanted && now > wanted)
            now = wanted;
        p += sprintf(p, "%ld:%02ld", (long)(now / 60), (long)(now % 60));
        if (wanted)
            sprintf(p, " / %ld:%02ld", (long)(wanted / 60), (long)(wanted % 60));
        else
            now = 0;                    /* a bar would promise an end */
    } else {
        now = engine_progress(&left);
        if (stopping)
            strcpy(line, text(T_VIDEO_STOPPING));
        else if (left == PROGRESS_UNKNOWN || !now)
            sprintf(line, text(T_MAKING), (long)now);
        else if (left < 90)
            sprintf(line, text(T_MAKING_SEC), (long)now, (long)left);
        else
            sprintf(line, text(T_MAKING_MIN), (long)now, (long)(left + 30) / 60);
    }
    view_gauge(line, now, recording && wanted ? wanted : 100);
}

/* A headline, then what is known about the recording. */
static void show_result(const char *headline, BOOL with_name, const char *more)
{
    static char message[STATUS_SIZE];
    char *p = message;

    p += sprintf(p, "%s", headline);
    if (with_name && *saved)
        p += sprintf(p, "\n%s", saved);
    if (*facts)
        p += sprintf(p, "\n%s", facts);
    if (more && *more)
        sprintf(p, "\n%s", more);
    view_status(message);
    has_summary = TRUE;
}

/* Beside the recording, with a name that is free. NULL, or why not. */
static const char *start_video(const char *from)
{
    const char *program = engine_find(VIDEO_MAKER);
    char headline[PATH_SIZE + 60];
    ULONG n = 1;

    if (!program)
        return text(T_NO_VIDEO_MAKER);
    do
        if (!video_name(video_path, sizeof(video_path), from, n))
            return text(T_VIDEO_FAILED);
    while (exists(video_path) && ++n < 1000);
    if (!make_video_command(arguments, sizeof(arguments), from, video_path))
        return text(T_VIDEO_FAILED);
    if (!engine_start(VIDEO_MAKER, program, arguments))
        return text(T_NO_START);
    making = TRUE;
    stopping = FALSE;
    show_progress();
    sprintf(headline, text(T_MAKING_TITLE), FilePart((CONST_STRPTR)video_path));
    show_result(headline, TRUE, NULL);
    view_focus(G_NONE);
    update_gadgets();
    return NULL;
}

/* A recording that is there already. The answer is in `from`. */
static BOOL ask_for_file(char *from, const char *pattern)
{
    if (view_requester_open()) {
        tell(T_CLOSE_REQUESTER, NULL);
        return FALSE;
    }
    return view_ask_file(from, pattern);
}

/* The one that the buttons for playing and for the drawer mean. */
static void set_latest(const char *file)
{
    strcpy(latest, file);
    strcpy(latest_drawer, view_string(G_DRAWER));
}

static char video_from[PATH_SIZE];      /* chosen in the menu; it counts once the video is good */

/* From the menu. */
static void choose_video(void)
{
    static char from[PATH_SIZE];
    const char *problem;

    if (busy() || drawing != NOT_DRAWING || !ask_for_file(from, "#?.dat"))
        return;
    *saved = *facts = 0;
    if ((problem = start_video(from)))
        show_result(problem, FALSE, NULL);
    else
        strcpy(video_from, from);
}

/* ---- looking at the result ---- */

/* A video of a recording with a long name has only the first part of that name. */
static BOOL find_recording(char *out, const char *file)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR lock = 0;
    ULONG n = (char *)PathPart((CONST_STRPTR)file) - file;
    BOOL found = FALSE;

    memcpy(out, file, n);
    out[n] = 0;
    if (fib && (lock = Lock((CONST_STRPTR)out, ACCESS_READ)) && Examine(lock, fib))
        while (!found && ExNext(lock, fib)) {
            out[n] = 0;
            found = fib->fib_DirEntryType < 0
                && AddPart((STRPTR)out, (CONST_STRPTR)fib->fib_FileName, PATH_SIZE)
                && is_video_of(file, out);
        }
    if (lock)
        UnLock(lock);
    if (fib)
        FreeDosObject(DOS_FIB, fib);
    return found;
}

static void play_file(const char *file)
{
    static char recording_of[PATH_SIZE];
    struct Screen *s = view_screen();
    BOOL found = FALSE;
    ULONG n;

    /* The screen is NULL when the window has just been hidden. */
    if (recording || drawing != NOT_DRAWING || !s)
        return;
    for (n = 1; !found && recording_name(recording_of, sizeof(recording_of), file, n); n++)
        found = exists(recording_of);
    if (!found && !find_recording(recording_of, file))
        tell(T_ONLY_VIDEO, file);
    else if (player_open(recording_of, s))
        set_latest(recording_of);
}

static void choose_play(void)
{
    static char from[PATH_SIZE];

    if (!recording && drawing == NOT_DRAWING && ask_for_file(from, "#?.(dat|mp4)"))
        play_file(from);
}

static void play_latest(void)
{
    if (recording || drawing != NOT_DRAWING)
        return;
    if (*latest && exists(latest))
        play_file(latest);
    else
        choose_play();
}

/* The one with the latest recording, unless the user has typed another one since. */
static void show_drawer(void)
{
    static char dir[PATH_SIZE], file[PATH_SIZE];
    const char *typed = view_string(G_DRAWER);

    if (*latest && !strcmp(typed, latest_drawer)) {
        strcpy(dir, latest);
        *PathPart((STRPTR)dir) = 0;
    } else
        strcpy(dir, typed);
    if (!have_drawer(dir))
        tell(T_NO_DRAWER, dir);
    else if (!open_drawer(dir)) {                                           /* before OS 3.5 */
        if (recording || drawing != NOT_DRAWING)
            DisplayBeep(NULL);
        else if (ask_for_file(file, "#?.(dat|mp4)"))
            play_file(file);
    }
}

static void video_finished(const struct EngineEnd *end)
{
    static char printed[1024], report[1024], headline[1200], place[PATH_SIZE + 60];
    BOOL stopped = stopping;

    making = stopping = FALSE;
    engine_output(printed, sizeof(printed));
    make_report(report, sizeof(report), printed);
    if (end->rc == -1)
        Fault(end->error, NULL, (STRPTR)report, sizeof(report));
    if (end->rc == RETURN_OK) {
        if (*video_from)
            set_latest(video_from);
        sprintf(headline, text(T_VIDEO_READY), FilePart((CONST_STRPTR)video_path));
        *PathPart((STRPTR)video_path) = 0;
        sprintf(place, text(T_BESIDE), video_path);
        show_result(headline, FALSE, *video_path ? place : NULL);
    } else if (stopped && end->rc == RETURN_WARN)
        show_result(text(T_VIDEO_STOPPED), TRUE, NULL);
    else {
        sprintf(headline, *report ? "%s\n%s" : "%s", text(T_VIDEO_FAILED), report);
        show_result(headline, TRUE, NULL);
    }
    *video_from = 0;
    view_focus(G_NONE);
    update_gadgets();
    if (!quitting) {
        refresh_list();
        selected();             /* the choice may have gone meanwhile */
    }
}

static void recording_finished(const struct EngineEnd *end)
{
    static char printed[1024], report[1024], headline[200];
    char *p = facts;
    const char *problem;
    BOOL good = FALSE;
    struct Result r;

    recording = stopping = FALSE;
    engine_output(printed, sizeof(printed));
    make_report(report, sizeof(report), printed);
    if (end->rc == -1)
        Fault(end->error, NULL, (STRPTR)report, sizeof(report));

    *saved = *facts = 0;
    /* With an error an older file can still be there. */
    if (end->rc >= 0 && end->rc < RETURN_ERROR && read_file(&r)) {
        sprintf(saved, text(T_SAVED), FilePart((CONST_STRPTR)path));
        sprintf(headline, "\33b%s\33n", saved);
        p += sprintf(p, text(T_FACTS), (long)r.seconds, (long)r.frames);
        p += sprintf(p, "%s", text(r.blocks ? T_WITH_SOUND : T_NO_SOUND));
        if (r.frames_lost || r.blocks_lost)
            p += sprintf(p, text(T_LOST), (long)r.frames_lost, (long)r.blocks_lost);
        else if (r.seconds >= 2 && r.frames * 2 < r.seconds * fps)
            p += sprintf(p, text(T_SLOW), (long)((r.frames + r.seconds - 1) / r.seconds));
        else if (end->rc == RETURN_OK)
            p += sprintf(p, "%s", text(T_NOTHING_LOST));
        if (*report)
            sprintf(p, "\n%s", report);
        set_latest(path);
        propose_next_name();
        good = TRUE;
    } else {
        if (was_cut_short(printed)) {
            sprintf(headline, text(T_CUT_SHORT), FilePart((CONST_STRPTR)path));
            set_latest(path);
            propose_next_name();
        } else
            sprintf(headline, "\33b%s\33n", text(T_FAILED));
        strcpy(facts, report);
    }
    show_result(headline, FALSE, NULL);
    view_focus(G_NONE);
    if (!quitting) {
        /* First all the changes, so that the window opens as it will stay. */
        refresh_list();
        if (good && view_choice(G_VIDEO) && (problem = start_video(path)))
            show_result(headline, FALSE, problem);
        just_back = TRUE;
        clock_alarm(clock_rate);
    }
    update_gadgets();
    if (!quitting) {
        view_show();
        selected();
    }
}

/* Once a second, and when it is time to draw. */
static void tick(void)
{
    just_back = FALSE;
    if (drawing == HIDING) {
        drawing = DRAWING;
        if (!area_open(&area)) {
            stop_drawing();
            tell(T_NO_START, NULL);
        }
    } else if (view_screen() && view_calm()) {
        if (busy())
            show_progress();
        else
            refresh_list();
    }
    clock_alarm(clock_rate);
}

/* ---- the events ---- */

static void close_request(void)
{
    /* From Exchange or ARexx our window can be hidden, and then no question can be shown. */
    BOOL can_ask = !view_force_quit() && !view_hidden();

    if (busy()) {
        if (can_ask && !ask(T_QUIT_BUTTONS, recording ? T_QUIT_NOW : T_QUIT_VIDEO, NULL))
            return;
        quitting = TRUE;
        stop_work();            /* it can have ended by now: then its message is waiting */
        return;
    }
    if (can_ask && view_requester_open()) {
        tell(T_CLOSE_REQUESTER, NULL);
        return;
    }
    quitting = TRUE;
}

/* The window cannot be closed while the requester for the drawer is open. */
static BOOL may_leave(void)
{
    return quitting && !busy() && !view_requester_open();
}

static void handle(enum Event e)
{
    if (just_back && (e == EV_RECORD || e == EV_STOP || e == EV_DRAW || e == EV_CHOSEN || e == EV_PLAY
                      || e == EV_OPEN))
        return;
    switch (e) {
    case EV_CLOSE:
        close_request();
        break;
    case EV_RECORD:
        start_recording();
        break;
    case EV_STOP:
        stop_work();
        break;
    case EV_SELECT:
        selected();
        break;
    case EV_CHOSEN:             /* one step before recording: Return again starts it */
        selected();
        view_focus(!busy() && have_chosen ? G_RECORD : G_NONE);
        break;
    case EV_AGAIN:              /* started a second time */
        view_show();
        break;
    case EV_VIDEO:
        choose_video();
        break;
    case EV_DRAW:
        start_drawing();
        break;
    case EV_PLAY:
        play_latest();
        break;
    case EV_PLAY_FILE:
        choose_play();
        break;
    case EV_OPEN:
        show_drawer();
        break;
    case EV_KEY:                /* it is in the message */
        if (!busy() && have_chosen && !has_summary)
            show_ready();
        break;
    case EV_SHOWN:              /* from Exchange, or by EV_AGAIN */
        if (drawing != NOT_DRAWING)
            stop_drawing();
        if (recording) {
            show_progress();
            if (!stopping)
                view_focus(G_STOP);
        }
        break;
    case EV_ABOUT:
        about();
        break;
    default:
        break;
    }
}

static void loop(void)
{
    struct EngineEnd end;
    ULONG sigs = 0;
    BOOL hurry;

    while (!may_leave()) {
        handle(view_event(&sigs));
        if (!sigs || may_leave())
            continue;
        hurry = player_poll();
        sigs |= engine_signal | clock_signal | area_signal | player_signal | pview_signal
                | SIGBREAKF_CTRL_C;
        sigs = hurry ? SetSignal(0, sigs) & sigs : Wait(sigs);
        if (sigs & SIGBREAKF_CTRL_C) {
            quitting = TRUE;
            stop_work();
        }
        if (sigs & clock_signal)        /* before the engine, which sets the clock again */
            tick();
        if ((sigs & engine_signal) && engine_poll(&end)) {
            if (making)
                video_finished(&end);
            else
                recording_finished(&end);
        }
        if (sigs & area_signal)
            poll_drawing();
    }
}

/* libnix would end the program on CTRL-C without any cleanup. */
void __chkabort(void)
{
}

int main(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR old = me->pr_WindowPtr;
    char dir[PATH_SIZE];
    int rc = RETURN_FAIL;

#ifdef __amigaos4__
    signal(SIGINT, SIG_IGN);            /* as __chkabort(), for newlib */
#endif
    open_language();
    me->pr_WindowPtr = (APTR)-1;        /* no "insert volume" while we look for free names */
    if (!NameFromLock(GetProgramDir(), (STRPTR)dir, sizeof(dir)))
        strcpy(dir, "RAM:");
    if (clock_open() && engine_open() && view_open(dir, stop_keys)) {
        view_status(text(T_CHOOSE));
        refresh_list();
        update_gadgets();
        clock_alarm(clock_rate);
        loop();
        view_save_settings();
        rc = RETURN_OK;
    }
    area_close();
    player_close();
    view_close();
    engine_close();
    clock_close();
    me->pr_WindowPtr = old;
    close_language();
    return rc;
}
