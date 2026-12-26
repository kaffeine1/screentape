/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* ScreenTape: a window to choose what is recorded, and another one to look at it (player.c). The
 * recording is done by the program screentape-rec and the MP4 video by screentape-mp4, see engine.c. */
#include <dos/dos.h>
#include <libraries/asl.h>
#include <libraries/gadtools.h>
#include <libraries/locale.h>
#include <libraries/mui.h>
#include <workbench/startup.h>
#include <proto/alib.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/icon.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <stdio.h>
#include <string.h>
#include "screentape.h"
#include "system.h"
#include "gui.h"
#include "logic.h"
#include "progress.h"
/* A name of our own: with the usual one libnix would open the library too, and need it. */
#define LOCALE_BASE_NAME locale_base
static struct LocaleBase *locale_base;
#include <proto/locale.h>

/* MUI makes a commodity of this name. It must differ from the one of screentape-rec, which would
 * find it and say that it is running already. */
#define TITLE     "ScreenTape"
#define SUPPORT   "www.patreon.com/c/kaffeine1\ngithub.com/sponsors/kaffeine1\nko-fi.com/kaffeine1"
#define MUI_MIN   19            /* MUI 3.8; on AmigaOS 4 the first one is 20 */
#define PATH_SIZE 256
#define NAME_SIZE 27            /* with .dat it fits into the 30 of old filesystems */
#define NO_ENTRY  (-1)

#ifdef __amigaos4__
#include <signal.h>
struct MUIMasterIFace *IMUIMaster;
/* dos.library looks for this when it starts the program. */
static const char stack[] __attribute__((used)) = "$STACK:131072";
#else
/* MUI needs more than the 4 KB of an old Shell. libnix changes the stack before main() if
 * __stkinit is linked. */
unsigned long __stack = 32768;
extern void __stkinit(void);
void *const use_stkinit __attribute__((used)) = __stkinit;
#endif

enum { ID_RECORD = 1, ID_STOP, ID_SELECT, ID_ABOUT, ID_ABOUT_MUI, ID_MUI_PREFS, ID_CLOSE, ID_AGAIN,
       ID_DRAW, ID_SHOWN, ID_VIDEO, ID_CHOSEN, ID_PLAY, ID_PLAY_FILE, ID_OPEN, ID_KEY };

struct Library *MUIMasterBase;

static const char version[] __attribute__((used)) =
    "$VER: " TITLE " " VERSION " (" DATE ") (C) Michele Dipace, GPL 3 or later";

static Object *app, *win, *view, *list, *draw, *popup, *drawer, *name, *quality, *length, *stop_key, *video;
static Object *status, *slot, *gauge, *record, *stop, *play, *open;
static struct DiskObject *icon;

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

static ULONG value(Object *o, ULONG attr)
{
    ULONG v = 0;

    GetAttr(attr, o, &v);
    return v;
}

static void show(const char *s)
{
    set(status, MUIA_Floattext_Text, (ULONG)s);
}

/* The object that gets the keys; NULL: none, then the cursor keys go to the list. */
static void focus(Object *o)
{
    set(win, MUIA_Window_ActiveObject, o ? (ULONG)o : (ULONG)MUIV_Window_ActiveObject_None);
}

static LONG ask(enum Text buttons, enum Text format, const char *arg)
{
    return MUI_Request(app, win, 0, (CONST_STRPTR)TITLE, (CONST_STRPTR)text(buttons),
                       (CONST_STRPTR)text(format), (ULONG)arg);
}

void tell(enum Text format, const char *arg)
{
    MUI_Request(app, win, 0, (CONST_STRPTR)TITLE, (CONST_STRPTR)"*_OK", (CONST_STRPTR)text(format), (ULONG)arg);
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
    static BOOL page;           /* 0: the button, 1: the bar in its place */
    Object *const choices[] = { view, draw, popup, name, quality, length, stop_key, video };
    ULONG i;

    /* One by one: a whole group would get a grey patch, labels and all. */
    for (i = 0; i < sizeof(choices) / sizeof(*choices); i++)
        set(choices[i], MUIA_Disabled, busy());
    set(record, MUIA_Disabled, busy() || !have_chosen);
    set(stop, MUIA_Disabled, !busy() || stopping);
    set(play, MUIA_Disabled, recording);        /* its sound would be in the recording */
    if (page != busy()) {
        page = busy();
        set(slot, MUIA_Group_ActivePage, page);
    }
    DoMethod(win, MUIM_Window_SetMenuState, ID_VIDEO, !busy());
    DoMethod(win, MUIM_Window_SetMenuState, ID_PLAY_FILE, !recording);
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
    return stop_keys[value(stop_key, MUIA_Cycle_Active)];
}

/* With the key in its place. */
static void show_with_key(enum Text format)
{
    static char messages[2][300];       /* two: MUI does not look again at the same address */
    static int which;

    which ^= 1;
    sprintf(messages[which], text(format), stop_key_name());
    show(messages[which]);
}

static void show_ready(void)
{
    show_with_key(T_READY);
    update_gadgets();
}

/* The title, a line feed, the size: show_line() makes two columns of it. */
static void make_line(char *line, int i)
{
    const struct Entry *e = &entries[i];
    char *p;

    sprintf(line, "%.80s", i == SCREEN_ENTRY ? text(T_SCREEN) : e->is_area ? text(T_AREA) : e->title);
    for (p = line; *p; p++)
        if ((UBYTE)*p < 32)             /* MUI would take it as a command */
            *p = '?';
    sprintf(p, "\n%d x %d", e->width, e->height);
}

static ULONG show_line(struct Hook *h, char **column, const char *line)
{
    static char title[100];             /* MUI reads it after the return */
    const char *size;

    (void)h;
    if (!line || !(size = strchr(line, '\n')))
        return 0;
    sprintf(title, "%.*s", (int)(size - line), line);
    column[0] = title;
    column[1] = (char *)size + 1;
    return 0;
}

/* HookEntry() of amiga.lib turns the registers into normal arguments. */
static struct Hook line_hook = { { NULL, NULL }, (APTR)HookEntry, (APTR)show_line, NULL };

/* Reads the windows again; changes the list only if something is different. */
static void refresh_list(void)
{
    static char line[120];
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
    set(list, MUIA_List_Quiet, TRUE);
    while (old > n)
        DoMethod(list, MUIM_List_Remove, --old);
    for (i = 0; i < n; i++) {           /* the other lines stay, so the list does not scroll */
        if (i < old && !memcmp(&fresh[i], &entries[i], sizeof(*entries)))
            continue;
        entries[i] = fresh[i];
        make_line(line, i);
        if (i < old)
            DoMethod(list, MUIM_List_Remove, i);
        DoMethod(list, MUIM_List_InsertSingle, (ULONG)line, i);
    }
    entry_count = n;
    i = find_chosen();
    if (i != NO_ENTRY)
        chosen = entries[i];
    else
        i = MUIV_List_Active_Off;
    if ((LONG)value(list, MUIA_List_Active) != i)
        set(list, MUIA_List_Active, i);
    set(list, MUIA_List_Quiet, FALSE);
}

/* The path of a recording with that name. FALSE if it is too long. */
static BOOL make_path(char *file, const char *n)
{
    strncpy(file, (const char *)value(drawer, MUIA_String_Contents), PATH_SIZE - 1);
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
    set(name, MUIA_String_Contents, (ULONG)auto_name);
}

/* The one after the name in the gadget. */
static void propose_next_name(void)
{
    char base[NAME_SIZE];

    strcpy(base, (const char *)value(name, MUIA_String_Contents));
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
    const char *n = (const char *)value(name, MUIA_String_Contents);

    chosen = entries[i];
    have_chosen = TRUE;
    if (!*n || !strcmp(n, auto_name))           /* not a name the user typed */
        propose_name_of_chosen();
    has_summary = FALSE;
    show_ready();
}

static void selected(void)
{
    LONG i = (LONG)value(list, MUIA_List_Active);

    if (busy())
        return;
    if (i < 0 || i >= entry_count) {
        /* The window has been closed, which can be the reason why the recording ended: then
         * the summary is what matters. */
        if (have_chosen && !has_summary)
            show(text(T_GONE));
        have_chosen = FALSE;
        if (value(win, MUIA_Window_ActiveObject) == (ULONG)record)
            focus(NULL);
        update_gadgets();
    } else if (!have_chosen || find_chosen() != i)
        choose(i);
}

static void come_back(void)
{
    struct Screen *s;

    set(app, MUIA_Application_Iconified, FALSE);
    if ((s = (struct Screen *)value(win, MUIA_Window_Screen)))
        ScreenToFront(s);
    DoMethod(win, MUIM_Window_ToFront);
}

/* ---- drawing an area ---- */

static void start_drawing(void)
{
    if (busy() || drawing != NOT_DRAWING)
        return;
    if (value(popup, MUIA_Popasl_Active)) {     /* it would be in the way */
        tell(T_CLOSE_REQUESTER, NULL);
        return;
    }
    player_close();
    drawing = HIDING;
    set(app, MUIA_Application_Iconified, TRUE);
    clock_alarm(clock_rate / 2);        /* the windows behind ours need time to redraw */
}

static void stop_drawing(void)
{
    area_close();
    drawing = NOT_DRAWING;
    if (!quitting)
        come_back();
}

static void poll_drawing(void)
{
    switch (area_poll(&area)) {
    case AREA_DONE:
        stop_drawing();
        refresh_list();
        if (entry_count > AREA_ENTRY && entries[AREA_ENTRY].is_area) {
            choose(AREA_ENTRY);
            set(list, MUIA_List_Active, AREA_ENTRY);
            focus(record);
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

static void save_settings(void)
{
    DoMethod(app, MUIM_Application_Save, (ULONG)MUIV_Application_Save_ENV);
    DoMethod(app, MUIM_Application_Save, (ULONG)MUIV_Application_Save_ENVARC);
}

static void show_progress(void);

static void start_recording(void)
{
    const char *program = engine_find(RECORDER);
    const char *dir = (const char *)value(drawer, MUIA_String_Contents);
    const char *n = (const char *)value(name, MUIA_String_Contents);

    if (busy() || drawing != NOT_DRAWING || !have_chosen)
        return;
    if (!program) {
        tell(T_NO_ENGINE, NULL);
        return;
    }
    if (value(popup, MUIA_Popasl_Active)) {     /* it would be in the picture */
        tell(T_CLOSE_REQUESTER, NULL);
        return;
    }
    if (!have_drawer(dir)) {
        tell(T_NO_DRAWER, dir);
        focus(drawer);
        return;
    }
    if (!*n || strpbrk(n, ":/") || !make_path(path, n)) {
        tell(T_NO_NAME, n);
        focus(name);
        return;
    }
    if (exists(path) && !strcmp(n, auto_name)) {        /* the drawer has been changed */
        propose_next_name();
        n = (const char *)value(name, MUIA_String_Contents);
        make_path(path, n);
    }
    if (exists(path) && !ask(T_EXISTS_BUTTONS, T_EXISTS, path))
        return;
    if (chosen.window && !windows_front(&chosen)) {
        tell(T_WINDOW_GONE, NULL);
        return;
    }
    fps = fps_of[value(quality, MUIA_Cycle_Active)];
    if (!make_command(arguments, sizeof(arguments), path, seconds_of[value(length, MUIA_Cycle_Active)],
                      fps, chosen.window ? chosen.title : NULL, chosen.is_area ? &area : NULL,
                      stop_key_name())) {
        tell(T_NO_NAME, n);
        return;
    }
    save_settings();
    player_close();                     /* or its sound would be recorded */
    if (!engine_start(RECORDER, program, arguments)) {
        tell(T_NO_START, NULL);
        return;
    }
    recording = TRUE;
    stopping = FALSE;
    clock_start();
    wanted = value(length, MUIA_Cycle_Active) ? seconds_of[value(length, MUIA_Cycle_Active)] : 0;
    set(gauge, MUIA_Gauge_Max, wanted ? wanted : 100);
    show_with_key(T_RECORDING);
    show_progress();
    focus(NULL);                        /* or a grey gadget would keep the frame */
    update_gadgets();
    set(app, MUIA_Application_Iconified, TRUE);
}

static void stop_work(void)
{
    if (!busy() || stopping)
        return;
    stopping = TRUE;
    engine_stop();
    focus(NULL);
    if (recording)
        show(text(T_STOPPING));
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
    static char lines[2][120];          /* MUI does not look again at the same address */
    static int which;
    ULONG left, now;
    char *line, *p;

    if (recording && stopping)
        return;                         /* the time stays */
    p = line = lines[which ^= 1];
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
    SetAttrs(gauge, MUIA_Gauge_InfoText, (ULONG)line, MUIA_Gauge_Current, now, TAG_DONE);
}

/* A headline, then what is known about the recording. */
static void show_result(const char *headline, BOOL with_name, const char *more)
{
    static char messages[2][4000];      /* two, as in show_progress() */
    static int which;
    char *message = messages[which ^= 1], *p = message;

    p += sprintf(p, "%s", headline);
    if (with_name && *saved)
        p += sprintf(p, "\n%s", saved);
    if (*facts)
        p += sprintf(p, "\n%s", facts);
    if (more && *more)
        sprintf(p, "\n%s", more);
    show(message);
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
    set(gauge, MUIA_Gauge_Max, 100);
    show_progress();
    sprintf(headline, text(T_MAKING_TITLE), FilePart((CONST_STRPTR)video_path));
    show_result(headline, TRUE, NULL);
    focus(NULL);
    update_gadgets();
    return NULL;
}

/* A recording that is there already. The answer is in `from`. */
static BOOL ask_for_file(char *from, const char *pattern)
{
    struct FileRequester *r;
    BOOL ok = FALSE;

    if (value(popup, MUIA_Popasl_Active)) {
        tell(T_CLOSE_REQUESTER, NULL);
        return FALSE;
    }
    set(app, MUIA_Application_Sleep, TRUE);
    r = MUI_AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, (ULONG)text(T_CHOOSE_RECORDING),
                                ASLFR_Window, value(win, MUIA_Window_Window),
                                ASLFR_InitialDrawer, value(drawer, MUIA_String_Contents),
                                ASLFR_InitialPattern, (ULONG)pattern, ASLFR_DoPatterns, TRUE,
                                ASLFR_RejectIcons, TRUE, TAG_DONE);
    if (r) {
        if (MUI_AslRequestTags(r, TAG_DONE) && *r->fr_File) {
            strncpy(from, (const char *)r->fr_Drawer, PATH_SIZE - 1);
            from[PATH_SIZE - 1] = 0;
            ok = AddPart((STRPTR)from, r->fr_File, PATH_SIZE) != 0;
        }
        MUI_FreeAslRequest(r);
    }
    set(app, MUIA_Application_Sleep, FALSE);
    return ok;
}

/* The one that the buttons for playing and for the drawer mean. */
static void set_latest(const char *file)
{
    strcpy(latest, file);
    strcpy(latest_drawer, (const char *)value(drawer, MUIA_String_Contents));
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
    struct Screen *s = (struct Screen *)value(win, MUIA_Window_Screen);
    BOOL found = FALSE;
    ULONG n;

    /* The screen is NULL when the window has just been hidden. */
    if (recording || drawing != NOT_DRAWING || !s)
        return;
    for (n = 1; !found && recording_name(recording_of, sizeof(recording_of), file, n); n++)
        found = exists(recording_of);
    if (!found && !find_recording(recording_of, file))
        tell(T_ONLY_VIDEO, file);
    else if (player_open(app, recording_of, s))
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
    const char *typed = (const char *)value(drawer, MUIA_String_Contents);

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
    focus(NULL);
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
    focus(NULL);
    if (!quitting) {
        /* First all the changes, so that the window opens as it will stay. */
        refresh_list();
        if (good && value(video, MUIA_Selected) && (problem = start_video(path)))
            show_result(headline, FALSE, problem);
        just_back = TRUE;
        clock_alarm(clock_rate);
    }
    update_gadgets();
    if (!quitting) {
        come_back();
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
    } else if (value(win, MUIA_Window_Open)) {
        if (busy())
            show_progress();
        else
            refresh_list();
    }
    clock_alarm(clock_rate);
}

/* ---- the window ---- */

/* Tab reaches it. */
static Object *chained(Object *o)
{
    if (o)
        set(o, MUIA_CycleChain, TRUE);
    return o;
}

static Object *button(enum Text label)
{
    return chained(MUI_MakeObject(MUIO_Button, (ULONG)text(label)));
}

static BOOL build(void)
{
    const UBYTE *key = (const UBYTE *)text(T_KEYS);     /* one letter for each choice */
    static struct NewMenu menu[13];
    static const char *motions[4], *lengths[7];
    static char dir[PATH_SIZE];
    int i;

    for (i = 0; i < 3; i++)
        motions[i] = text(T_LIGHT + i);
    for (i = 0; i < 6; i++)
        lengths[i] = text(T_UNTIL_STOP + i);

    i = 0;
#define MENU(t, l, k, id) (menu[i].nm_Type = (t), menu[i].nm_Label = (STRPTR)(l), \
                           menu[i].nm_CommKey = (STRPTR)(k), menu[i++].nm_UserData = (APTR)(id))
    MENU(NM_TITLE, text(T_MENU_PROJECT), NULL, 0);
    MENU(NM_ITEM, text(T_MENU_PLAY), "P", ID_PLAY_FILE);
    MENU(NM_ITEM, text(T_MENU_VIDEO), "M", ID_VIDEO);
    MENU(NM_ITEM, NM_BARLABEL, NULL, 0);
    MENU(NM_ITEM, text(T_MENU_ABOUT), "?", ID_ABOUT);
    MENU(NM_ITEM, text(T_MENU_ABOUT_MUI), NULL, ID_ABOUT_MUI);
    MENU(NM_ITEM, NM_BARLABEL, NULL, 0);
    MENU(NM_ITEM, text(T_MENU_QUIT), "Q", ID_CLOSE);
    MENU(NM_TITLE, text(T_MENU_SETTINGS), NULL, 0);
    MENU(NM_ITEM, text(T_MENU_MUI), NULL, ID_MUI_PREFS);
    MENU(NM_END, NULL, NULL, 0);
#undef MENU

    if (!NameFromLock(GetProgramDir(), (STRPTR)dir, sizeof(dir)))
        strcpy(dir, "RAM:");
    icon = GetDiskObject((CONST_STRPTR)"PROGDIR:" TITLE);

    app = ApplicationObject,
        MUIA_Application_Title, (ULONG)TITLE,
        MUIA_Application_Version, (ULONG)version,
        MUIA_Application_Copyright, (ULONG)"(C) 2026 Michele Dipace, GNU GPL 3+",
        MUIA_Application_Author, (ULONG)"Michele Dipace",
        MUIA_Application_Description, (ULONG)text(T_DESCRIPTION),
        MUIA_Application_Base, (ULONG)"SCREENTAPE",
        MUIA_Application_SingleTask, TRUE,
        MUIA_Application_HelpFile, (ULONG)"PROGDIR:" TITLE ".guide",
        MUIA_Application_Menustrip, (ULONG)MUI_MakeObject(MUIO_MenustripNM, (ULONG)menu, 0),
        icon ? MUIA_Application_DiskObject : TAG_IGNORE, (ULONG)icon,
        SubWindow, (ULONG)(win = WindowObject,
            MUIA_Window_Title, (ULONG)TITLE,
            MUIA_Window_ID, MAKE_ID('M', 'A', 'I', 'N'),
            MUIA_HelpNode, (ULONG)"Window",
            WindowContents, (ULONG)(VGroup,
                Child, (ULONG)(VGroup,
                    /* The title belongs to this group: on the list its background would cut it. */
                    GroupFrameT((ULONG)text(T_WHAT)),
                    Child, (ULONG)(view = ListviewObject,
                        MUIA_CycleChain, TRUE,
                        MUIA_Listview_List, (ULONG)(list = ListObject,
                            InputListFrame,
                            /* A long title is cut, the size at the right stays. */
                            MUIA_List_Format, (ULONG)"DELTA=8 MIW=0 MAW=100,P=\33r",
                            MUIA_List_DisplayHook, (ULONG)&line_hook,
                            MUIA_List_ConstructHook, MUIV_List_ConstructHook_String,
                            MUIA_List_DestructHook, MUIV_List_DestructHook_String,
                        End),
                    End),
                    Child, (ULONG)(draw = button(T_DRAW)),
                End),
                Child, (ULONG)(ColGroup(2),
                    GroupFrameT((ULONG)text(T_HOW)),
                    Child, (ULONG)KeyLabel2(text(T_DRAWER), key[0]),
                    Child, (ULONG)(popup = PopaslObject,
                        MUIA_Popstring_String, (ULONG)(drawer = StringObject,
                            StringFrame,
                            MUIA_CycleChain, TRUE,
                            MUIA_String_MaxLen, PATH_SIZE - 40,
                            MUIA_String_Contents, (ULONG)dir,
                            MUIA_ObjectID, 1,
                            MUIA_ControlChar, key[0],
                        End),
                        MUIA_Popstring_Button, (ULONG)chained(PopButton(MUII_PopDrawer)),
                        MUIA_Popasl_Type, ASL_FileRequest,
                        ASLFR_TitleText, (ULONG)text(T_CHOOSE_DRAWER),
                        ASLFR_DrawersOnly, TRUE,
                    End),
                    Child, (ULONG)KeyLabel2(text(T_NAME), key[1]),
                    Child, (ULONG)(name = StringObject,
                        StringFrame,
                        MUIA_CycleChain, TRUE,
                        MUIA_String_MaxLen, NAME_SIZE,
                        MUIA_ControlChar, key[1],
                    End),
                    Child, (ULONG)KeyLabel1(text(T_QUALITY), key[2]),
                    Child, (ULONG)(quality = CycleObject,
                        MUIA_CycleChain, TRUE,
                        MUIA_Cycle_Entries, (ULONG)motions,
                        MUIA_Cycle_Active, 1,
                        MUIA_ObjectID, 2,
                        MUIA_ControlChar, key[2],
                    End),
                    Child, (ULONG)KeyLabel1(text(T_LENGTH), key[3]),
                    Child, (ULONG)(length = CycleObject,
                        MUIA_CycleChain, TRUE,
                        MUIA_Cycle_Entries, (ULONG)lengths,
                        MUIA_ObjectID, 3,
                        MUIA_ControlChar, key[3],
                    End),
                    Child, (ULONG)KeyLabel1(text(T_STOP_KEY), key[5]),
                    Child, (ULONG)(stop_key = CycleObject,
                        MUIA_CycleChain, TRUE,
                        MUIA_Cycle_Entries, (ULONG)stop_keys,
                        MUIA_ObjectID, 5,
                        MUIA_ControlChar, key[5],
                    End),
                    Child, (ULONG)KeyLabel1(text(T_VIDEO), key[4]),
                    Child, (ULONG)(HGroup,
                        MUIA_Group_HorizSpacing, 6,
                        Child, (ULONG)(video = MUI_MakeObject(MUIO_Checkmark, 0)),
                        Child, (ULONG)LLabel1(text(T_VIDEO_HINT)),
                        Child, (ULONG)HSpace(0),
                    End),
                End),
                Child, (ULONG)(VGroup,
                    /* Without a title, only so that the edges line up with the groups above. */
                    GroupFrame,
                    MUIA_Background, MUII_GroupBack,
                    Child, (ULONG)(ListviewObject,
                        MUIA_Listview_Input, FALSE,
                        MUIA_CycleChain, TRUE,         /* to scroll a long message */
                        MUIA_FixHeightTxt, (ULONG)"\n\n\n\n",
                        MUIA_Listview_List, (ULONG)(status = FloattextObject,
                            ReadListFrame,
                        End),
                    End),
                    Child, (ULONG)(HGroup,
                        /* The bar takes the place of the button, so nothing else moves. */
                        Child, (ULONG)(slot = PageGroup,
                            MUIA_HorizWeight, 200,
                            Child, (ULONG)(record = button(T_RECORD)),
                            Child, (ULONG)(gauge = GaugeObject,
                                GaugeFrame,
                                MUIA_Gauge_Horiz, TRUE,
                                MUIA_Gauge_Max, 100,
                                MUIA_Gauge_InfoText, (ULONG)"",
                            End),
                        End),
                        Child, (ULONG)(stop = button(T_STOP)),
                    End),
                    Child, (ULONG)(HGroup,
                        MUIA_Group_SameWidth, TRUE,
                        Child, (ULONG)(play = button(T_PLAY)),
                        Child, (ULONG)(open = button(T_OPEN_DRAWER)),
                    End),
                End),
            End),
        End),
    End;
    if (!app)
        return FALSE;

    SetAttrs(video, MUIA_Selected, TRUE, MUIA_CycleChain, TRUE, MUIA_ObjectID, 4,
             MUIA_ControlChar, key[4], TAG_DONE);
    set(record, MUIA_Text_PreParse, (ULONG)"\33c\33b");
    set(win, MUIA_Window_DefaultObject, (ULONG)view);
    set(draw, MUIA_ShortHelp, (ULONG)text(T_HELP_DRAW));
    set(popup, MUIA_ShortHelp, (ULONG)text(T_HELP_DRAWER));
    set(quality, MUIA_ShortHelp, (ULONG)text(T_HELP_QUALITY));
    set(video, MUIA_ShortHelp, (ULONG)text(T_HELP_VIDEO));
    set(stop_key, MUIA_ShortHelp, (ULONG)text(T_HELP_STOP_KEY));
    set(stop, MUIA_ShortHelp, (ULONG)text(T_HELP_STOP));
    set(play, MUIA_ShortHelp, (ULONG)text(T_HELP_PLAY));
    set(open, MUIA_ShortHelp, (ULONG)text(T_HELP_OPEN));
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_CLOSE);
    DoMethod(app, MUIM_Notify, MUIA_Application_DoubleStart, TRUE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_AGAIN);
    DoMethod(list, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_SELECT);
    DoMethod(view, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE,       /* Return too */
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_CHOSEN);
    DoMethod(name, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_CHOSEN);
    DoMethod(drawer, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime,
             (ULONG)win, 3, MUIM_Set, MUIA_Window_ActiveObject, (ULONG)name);
    DoMethod(app, MUIM_Notify, MUIA_Application_Iconified, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_SHOWN);
    DoMethod(draw, MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_DRAW);
    DoMethod(record, MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_RECORD);
    DoMethod(stop, MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_STOP);
    DoMethod(play, MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_PLAY);
    DoMethod(open, MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_OPEN);
    DoMethod(stop_key, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_KEY);
    DoMethod(app, MUIM_Application_Load, (ULONG)MUIV_Application_Load_ENV);
    return TRUE;
}

static void close_request(void)
{
    /* From Exchange or ARexx our window can be hidden, and then no question can be shown. */
    BOOL can_ask = !value(app, MUIA_Application_ForceQuit) && !value(app, MUIA_Application_Iconified);

    if (busy()) {
        if (can_ask && !ask(T_QUIT_BUTTONS, recording ? T_QUIT_NOW : T_QUIT_VIDEO, NULL))
            return;
        quitting = TRUE;
        stop_work();            /* it can have ended by now: then its message is waiting */
        return;
    }
    if (can_ask && value(popup, MUIA_Popasl_Active)) {
        tell(T_CLOSE_REQUESTER, NULL);
        return;
    }
    quitting = TRUE;
}

/* MUI 3.8 would hang in MUI_DisposeObject() while the requester for the drawer is open. */
static BOOL may_leave(void)
{
    return quitting && !busy() && !value(popup, MUIA_Popasl_Active);
}

static void handle(ULONG id)
{
    if (just_back && (id == ID_RECORD || id == ID_STOP || id == ID_DRAW || id == ID_CHOSEN || id == ID_PLAY
                      || id == ID_OPEN))
        return;
    switch (id) {
    case ID_CLOSE:
    case (ULONG)MUIV_Application_ReturnID_Quit:
        close_request();
        break;
    case ID_RECORD:
        start_recording();
        break;
    case ID_STOP:
        stop_work();
        break;
    case ID_SELECT:
        selected();
        break;
    case ID_CHOSEN:             /* one step before recording: Return again starts it */
        selected();
        focus(!busy() && have_chosen ? record : NULL);
        break;
    case ID_AGAIN:              /* started a second time */
        come_back();
        break;
    case ID_VIDEO:
        choose_video();
        break;
    case ID_DRAW:
        start_drawing();
        break;
    case ID_PLAY:
        play_latest();
        break;
    case ID_PLAY_FILE:
        choose_play();
        break;
    case ID_OPEN:
        show_drawer();
        break;
    case ID_KEY:                /* it is in the message */
        if (!busy() && have_chosen && !has_summary)
            show_ready();
        break;
    case ID_SHOWN:              /* from Exchange, or by ID_AGAIN */
        if (drawing != NOT_DRAWING)
            stop_drawing();
        if (recording) {
            show_progress();
            if (!stopping)
                focus(stop);
        }
        break;
    case ID_ABOUT:
        MUI_Request(app, win, 0, (CONST_STRPTR)TITLE, (CONST_STRPTR)"*_OK", (CONST_STRPTR)text(T_ABOUT),
                    (ULONG)VERSION, (ULONG)SUPPORT);
        break;
    case ID_ABOUT_MUI:
        DoMethod(app, MUIM_Application_AboutMUI, (ULONG)win);
        break;
    case ID_MUI_PREFS:
        DoMethod(app, MUIM_Application_OpenConfigWindow, 0, 0);
        break;
    }
}

static void loop(void)
{
    struct EngineEnd end;
    ULONG sigs = 0;
    BOOL hurry;

    while (!may_leave()) {
        handle(DoMethod(app, MUIM_Application_NewInput, (ULONG)&sigs));
        if (!sigs || may_leave())
            continue;
        hurry = player_poll();
        sigs |= engine_signal | clock_signal | area_signal | player_signal | SIGBREAKF_CTRL_C;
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
    int rc = RETURN_FAIL;

#ifdef __amigaos4__
    signal(SIGINT, SIG_IGN);            /* as __chkabort(), for newlib */
#endif
    open_language();
    if (!(MUIMasterBase = OpenLibrary((CONST_STRPTR)MUIMASTER_NAME, MUI_MIN))
        || !GET_INTERFACE(IMUIMaster, MUIMasterBase)) {
        struct EasyStruct es = { sizeof(es), 0, (STRPTR)TITLE, (STRPTR)text(T_NO_MUI), (STRPTR)"OK" };
        EasyRequestArgs(NULL, &es, NULL, NULL);
        close_language();
        return rc;
    }
    me->pr_WindowPtr = (APTR)-1;        /* no "insert volume" while we look for free names */
    if (clock_open() && engine_open() && build()) {
        set(win, MUIA_Window_Open, TRUE);
        if (value(win, MUIA_Window_Open)) {
            show(text(T_CHOOSE));
            refresh_list();
            update_gadgets();
            clock_alarm(clock_rate);
            loop();
            save_settings();
            rc = RETURN_OK;
        }
    }
    area_close();
    player_close();
    if (app)
        MUI_DisposeObject(app);
    if (icon)
        FreeDiskObject(icon);
    engine_close();
    clock_close();
    me->pr_WindowPtr = old;
    DROP_INTERFACE(IMUIMaster);
    CloseLibrary(MUIMasterBase);
    close_language();
    return rc;
}
