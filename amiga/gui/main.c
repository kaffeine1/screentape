/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* ScreenTape: a window to choose what is recorded. The recording is done by the program
 * screentape-rec and the MP4 video by screentape-mp4, see engine.c. */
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
#include <proto/locale.h>
#include <proto/muimaster.h>
#include <stdio.h>
#include <string.h>
#include "screentape.h"
#include "gui.h"
#include "logic.h"
#include "progress.h"

/* MUI makes a commodity of this name. It must differ from the one of screentape-rec, which would
 * find it and say that it is running already. */
#define TITLE     "ScreenTape"
#define MUI_MIN   19            /* MUI 3.8 */
#define PATH_SIZE 256
#define NAME_SIZE 27            /* with .dat it fits into the 30 of old filesystems */
#define NO_ENTRY  (-1)

/* MUI needs more than the 4 KB of an old Shell. libnix changes the stack before main() if
 * __stkinit is linked. */
unsigned long __stack = 32768;
extern void __stkinit(void);
void *const use_stkinit __attribute__((used)) = __stkinit;

enum { ID_RECORD = 1, ID_STOP, ID_SELECT, ID_ABOUT, ID_ABOUT_MUI, ID_MUI_PREFS, ID_CLOSE, ID_AGAIN,
       ID_DRAW, ID_SHOWN, ID_VIDEO };

struct Library *MUIMasterBase;

static const char version[] __attribute__((used)) =
    "$VER: " TITLE " " VERSION " (" DATE ") (C) Michele Dipace, GPL 3 or later";

static Object *app, *win, *options, *list, *draw, *popup, *drawer, *name, *quality, *length, *video, *status;
static Object *gauge, *record, *stop;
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
static char summary[1600];      /* of the last recording, shown while its video is made */
static ULONG fps;               /* same */
static char arguments[PATH_SIZE * 2 + 400];

static const ULONG fps_of[] = { 10, 20, 25 };
static const ULONG seconds_of[] = { 3600, 10, 30, 60, 300, 1800 };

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

static LONG ask(enum Text buttons, enum Text format, const char *arg)
{
    return MUI_Request(app, win, 0, (CONST_STRPTR)TITLE, (CONST_STRPTR)text(buttons),
                       (CONST_STRPTR)text(format), (ULONG)arg);
}

static void tell(enum Text format, const char *arg)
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

static void choose_language(void)
{
    struct Library *LocaleBase = OpenLibrary((CONST_STRPTR)"locale.library", 38);
    struct Locale *l;

    if (!LocaleBase)
        return;
    if ((l = OpenLocale(NULL))) {
        if (l->loc_LanguageName && !strncmp((const char *)l->loc_LanguageName, "italian", 7))
            language = ITALIAN;
        CloseLocale(l);
    }
    CloseLibrary(LocaleBase);
}

/* ---- the list ---- */

static BOOL area_missing(void)
{
    return have_chosen && chosen.is_area && !area.width;
}

static BOOL busy(void)
{
    return recording || making;
}

/* What cannot be done now is greyed out. */
static void update_gadgets(void)
{
    set(options, MUIA_Disabled, busy());
    set(record, MUIA_Disabled, busy() || !have_chosen || area_missing());
    set(stop, MUIA_Disabled, !busy() || stopping);
    set(gauge, MUIA_ShowMe, making);
    DoMethod(win, MUIM_Window_SetMenuState, ID_VIDEO, !busy());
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

static void show_ready(void)
{
    show(text(area_missing() ? T_DRAW_FIRST : T_READY));
    update_gadgets();
}

static void make_line(char *line, int i)
{
    const struct Entry *e = &entries[i];
    const char *title = i == SCREEN_ENTRY ? text(T_SCREEN) : e->is_area ? text(T_AREA) : e->title;
    char *p;

    p = line + sprintf(line, "%.80s", title);
    if (e->width)
        sprintf(p, "  (%d x %d)", e->width, e->height);
    for (p = line; *p; p++)
        if ((UBYTE)*p < 32)             /* MUI would take it as a command */
            *p = '?';
}

/* Reads the windows again; changes the list only if something is different. */
static void refresh_list(void)
{
    static char line[120];
    int n = windows_read(fresh), old = entry_count, i;

    if (n) {
        if (!area_fits(&area, fresh[SCREEN_ENTRY].width, fresh[SCREEN_ENTRY].height)) {
            area.width = 0;             /* the screen has another size now */
            if (area_missing())
                show_ready();
        }
        fresh[AREA_ENTRY].is_area = TRUE;
        fresh[AREA_ENTRY].width = area.width;
        fresh[AREA_ENTRY].height = area.width ? area.height : 0;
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
            show(text(T_CHOOSE));
        have_chosen = FALSE;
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
        if (entry_count) {
            choose(AREA_ENTRY);
            set(list, MUIA_List_Active, AREA_ENTRY);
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

static void start_recording(void)
{
    const char *program = engine_find(RECORDER);
    const char *dir = (const char *)value(drawer, MUIA_String_Contents);
    const char *n = (const char *)value(name, MUIA_String_Contents);

    if (busy() || drawing != NOT_DRAWING || !have_chosen || area_missing())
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
        return;
    }
    if (!*n || strpbrk(n, ":/") || !make_path(path, n)) {
        tell(T_NO_NAME, n);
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
                      fps, chosen.window ? chosen.title : NULL, chosen.is_area ? &area : NULL)) {
        tell(T_NO_NAME, n);
        return;
    }
    save_settings();
    if (!engine_start(RECORDER, program, arguments)) {
        tell(T_NO_START, NULL);
        return;
    }
    recording = TRUE;
    stopping = FALSE;
    clock_start();
    update_gadgets();
    set(app, MUIA_Application_Iconified, TRUE);
}

static void show_progress(void);

static void stop_work(void)
{
    if (!busy() || stopping)
        return;
    stopping = TRUE;
    engine_stop();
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

static void show_progress(void)
{
    static char lines[2][120];          /* MUI does not look again at the same address */
    static int which;
    ULONG left, percent = engine_progress(&left);
    char *line = lines[which ^= 1];

    if (stopping)
        strcpy(line, text(T_VIDEO_STOPPING));
    else if (left == PROGRESS_UNKNOWN || !percent)
        sprintf(line, text(T_MAKING), (long)percent);
    else if (left < 90)
        sprintf(line, text(T_MAKING_SEC), (long)percent, (long)left);
    else
        sprintf(line, text(T_MAKING_MIN), (long)percent, (long)(left + 30) / 60);
    SetAttrs(gauge, MUIA_Gauge_InfoText, (ULONG)line, MUIA_Gauge_Current, percent, TAG_DONE);
}

/* Beside the recording, with a name that is free. NULL, or why not. */
static const char *start_video(const char *from)
{
    const char *program = engine_find(VIDEO_MAKER);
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
    update_gadgets();
    return NULL;
}

/* From the menu: for a recording that is there already. */
static void choose_video(void)
{
    static char from[PATH_SIZE];
    struct FileRequester *r;
    const char *problem;
    BOOL ok = FALSE;

    if (busy() || drawing != NOT_DRAWING)
        return;
    if (value(popup, MUIA_Popasl_Active)) {
        tell(T_CLOSE_REQUESTER, NULL);
        return;
    }
    set(app, MUIA_Application_Sleep, TRUE);
    r = MUI_AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, (ULONG)text(T_CHOOSE_RECORDING),
                                ASLFR_Window, value(win, MUIA_Window_Window),
                                ASLFR_InitialDrawer, value(drawer, MUIA_String_Contents),
                                ASLFR_InitialPattern, (ULONG)"#?.dat", ASLFR_DoPatterns, TRUE,
                                ASLFR_RejectIcons, TRUE, TAG_DONE);
    if (r) {
        if (MUI_AslRequestTags(r, TAG_DONE) && *r->fr_File) {
            strncpy(from, (const char *)r->fr_Drawer, sizeof(from) - 1);
            ok = AddPart((STRPTR)from, r->fr_File, sizeof(from)) != 0;
        }
        MUI_FreeAslRequest(r);
    }
    set(app, MUIA_Application_Sleep, FALSE);
    if (!ok)
        return;
    has_summary = TRUE;
    *summary = 0;
    if ((problem = start_video(from)))
        show(problem);
    else
        show(FilePart((CONST_STRPTR)from));
}

static void video_finished(const struct EngineEnd *end)
{
    static char printed[1024], report[1024], message[3000];
    BOOL stopped = stopping;
    char *p = message;

    making = stopping = FALSE;
    engine_output(printed, sizeof(printed));
    make_report(report, sizeof(report), printed);
    if (end->rc == -1)
        Fault(end->error, NULL, (STRPTR)report, sizeof(report));
    if (end->rc == RETURN_OK)
        p += sprintf(p, text(T_VIDEO_READY), FilePart((CONST_STRPTR)video_path));
    else if (stopped && end->rc == RETURN_WARN)
        p += sprintf(p, "%s", text(T_VIDEO_STOPPED));
    else {
        p += sprintf(p, "%s", text(T_VIDEO_FAILED));
        if (*report)
            p += sprintf(p, "\n%s", report);
    }
    if (*summary)
        sprintf(p, "\n%s", summary);
    show(message);
    has_summary = TRUE;
    update_gadgets();
    if (!quitting) {
        refresh_list();
        selected();             /* the choice may have gone meanwhile */
    }
}

static void recording_finished(const struct EngineEnd *end)
{
    static char printed[1024], report[1024];
    char *p = summary;
    const char *problem;
    BOOL good = FALSE;
    struct Result r;

    recording = stopping = FALSE;
    engine_output(printed, sizeof(printed));
    make_report(report, sizeof(report), printed);
    if (end->rc == -1)
        Fault(end->error, NULL, (STRPTR)report, sizeof(report));

    /* With an error an older file can still be there. */
    if (end->rc >= 0 && end->rc < RETURN_ERROR && read_file(&r)) {
        p += sprintf(p, text(T_SAVED), FilePart((CONST_STRPTR)path));
        p += sprintf(p, text(T_FACTS), (long)r.seconds, (long)r.frames);
        p += sprintf(p, "%s", text(r.blocks ? T_WITH_SOUND : T_NO_SOUND));
        if (r.frames_lost || r.blocks_lost)
            p += sprintf(p, text(T_LOST), (long)r.frames_lost, (long)r.blocks_lost);
        else if (r.seconds >= 2 && r.frames * 2 < r.seconds * fps)
            p += sprintf(p, text(T_SLOW), (long)((r.frames + r.seconds - 1) / r.seconds));
        else if (end->rc == RETURN_OK)
            p += sprintf(p, "%s", text(T_NOTHING_LOST));
        propose_next_name();
        good = TRUE;
    } else if (was_cut_short(printed)) {
        p += sprintf(p, text(T_CUT_SHORT), FilePart((CONST_STRPTR)path));
        propose_next_name();
    } else
        p += sprintf(p, "\33b%s\33n", text(T_FAILED));
    if (*report)
        p += sprintf(p, "\n%s", report);
    show(summary);
    has_summary = TRUE;
    update_gadgets();
    if (!quitting) {
        come_back();
        refresh_list();
        if (good && value(video, MUIA_Selected) && (problem = start_video(path))) {
            sprintf(p, "\n%s", problem);
            show(summary);
        }
    }
}

/* Once a second, and when it is time to draw. */
static void tick(void)
{
    char line[120];
    ULONG s;

    if (drawing == HIDING) {
        drawing = DRAWING;
        if (!area_open(&area)) {
            stop_drawing();
            tell(T_NO_START, NULL);
        }
    } else if (value(win, MUIA_Window_Open)) {
        if (making)
            show_progress();
        else if (!recording)
            refresh_list();
        else if (!stopping) {
            s = clock_now() / clock_rate;
            sprintf(line, text(T_RECORDING), (long)(s / 60), (long)(s % 60));
            show(line);
        }
    }
    clock_alarm(clock_rate);
}

/* ---- the window ---- */

static Object *button(enum Text label)
{
    Object *o = MUI_MakeObject(MUIO_Button, (ULONG)text(label));

    if (o)
        set(o, MUIA_CycleChain, TRUE);
    return o;
}

static BOOL build(void)
{
    static struct NewMenu menu[12];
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
        MUIA_Application_Menustrip, (ULONG)MUI_MakeObject(MUIO_MenustripNM, (ULONG)menu, 0),
        icon ? MUIA_Application_DiskObject : TAG_IGNORE, (ULONG)icon,
        SubWindow, (ULONG)(win = WindowObject,
            MUIA_Window_Title, (ULONG)TITLE,
            MUIA_Window_ID, MAKE_ID('M', 'A', 'I', 'N'),
            WindowContents, (ULONG)(VGroup,
                Child, (ULONG)(options = VGroup,
                    Child, (ULONG)(ListviewObject,
                        MUIA_CycleChain, TRUE,
                        MUIA_Listview_List, (ULONG)(list = ListObject,
                            InputListFrame,
                            MUIA_FrameTitle, (ULONG)text(T_WHAT),
                            MUIA_List_ConstructHook, MUIV_List_ConstructHook_String,
                            MUIA_List_DestructHook, MUIV_List_DestructHook_String,
                        End),
                    End),
                    Child, (ULONG)(draw = button(T_DRAW)),
                    Child, (ULONG)(ColGroup(2),
                        Child, (ULONG)Label2(text(T_DRAWER)),
                        Child, (ULONG)(popup = PopaslObject,
                            MUIA_Popstring_String, (ULONG)(drawer = StringObject,
                                StringFrame,
                                MUIA_CycleChain, TRUE,
                                MUIA_String_MaxLen, PATH_SIZE - 40,
                                MUIA_String_Contents, (ULONG)dir,
                                MUIA_ObjectID, 1,
                            End),
                            MUIA_Popstring_Button, (ULONG)PopButton(MUII_PopDrawer),
                            MUIA_Popasl_Type, ASL_FileRequest,
                            ASLFR_TitleText, (ULONG)text(T_CHOOSE_DRAWER),
                            ASLFR_DrawersOnly, TRUE,
                        End),
                        Child, (ULONG)Label2(text(T_NAME)),
                        Child, (ULONG)(name = StringObject,
                            StringFrame,
                            MUIA_CycleChain, TRUE,
                            MUIA_String_MaxLen, NAME_SIZE,
                        End),
                        Child, (ULONG)Label1(text(T_QUALITY)),
                        Child, (ULONG)(quality = CycleObject,
                            MUIA_CycleChain, TRUE,
                            MUIA_Cycle_Entries, (ULONG)motions,
                            MUIA_Cycle_Active, 1,
                            MUIA_ObjectID, 2,
                        End),
                        Child, (ULONG)Label1(text(T_LENGTH)),
                        Child, (ULONG)(length = CycleObject,
                            MUIA_CycleChain, TRUE,
                            MUIA_Cycle_Entries, (ULONG)lengths,
                            MUIA_ObjectID, 3,
                        End),
                        Child, (ULONG)Label1(text(T_VIDEO)),
                        Child, (ULONG)(HGroup,
                            Child, (ULONG)(video = MUI_MakeObject(MUIO_Checkmark, 0)),
                            Child, (ULONG)(TextObject,
                                MUIA_Text_Contents, (ULONG)text(T_VIDEO_HINT),
                            End),
                        End),
                    End),
                End),
                Child, (ULONG)(ListviewObject,
                    MUIA_Listview_Input, FALSE,
                    MUIA_FixHeightTxt, (ULONG)"\n\n\n\n\n",
                    MUIA_Listview_List, (ULONG)(status = FloattextObject,
                        ReadListFrame,
                    End),
                End),
                Child, (ULONG)(gauge = GaugeObject,
                    GaugeFrame,
                    MUIA_Gauge_Horiz, TRUE,
                    MUIA_Gauge_Max, 100,
                    MUIA_ShowMe, FALSE,
                End),
                Child, (ULONG)(HGroup,
                    MUIA_Group_SameWidth, TRUE,
                    Child, (ULONG)(record = button(T_RECORD)),
                    Child, (ULONG)(stop = button(T_STOP)),
                End),
            End),
        End),
    End;
    if (!app)
        return FALSE;

    SetAttrs(video, MUIA_Selected, TRUE, MUIA_CycleChain, TRUE, MUIA_ObjectID, 4, TAG_DONE);
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_CLOSE);
    DoMethod(app, MUIM_Notify, MUIA_Application_DoubleStart, TRUE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_AGAIN);
    DoMethod(list, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_SELECT);
    DoMethod(app, MUIM_Notify, MUIA_Application_Iconified, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_SHOWN);
    DoMethod(draw, MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_DRAW);
    DoMethod(record, MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_RECORD);
    DoMethod(stop, MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, ID_STOP);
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
    case ID_AGAIN:              /* started a second time */
        come_back();
        break;
    case ID_VIDEO:
        choose_video();
        break;
    case ID_DRAW:
        start_drawing();
        break;
    case ID_SHOWN:              /* from Exchange, or by ID_AGAIN */
        if (drawing != NOT_DRAWING)
            stop_drawing();
        break;
    case ID_ABOUT:
        tell(T_ABOUT, VERSION);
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

    while (!may_leave()) {
        handle(DoMethod(app, MUIM_Application_NewInput, (ULONG)&sigs));
        if (!sigs || may_leave())
            continue;
        sigs = Wait(sigs | engine_signal | clock_signal | area_signal | SIGBREAKF_CTRL_C);
        if (sigs & SIGBREAKF_CTRL_C) {
            quitting = TRUE;
            stop_work();
        }
        if ((sigs & engine_signal) && engine_poll(&end)) {
            if (making)
                video_finished(&end);
            else
                recording_finished(&end);
        }
        if (sigs & area_signal)
            poll_drawing();
        if (sigs & clock_signal)
            tick();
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

    choose_language();
    if (!(MUIMasterBase = OpenLibrary((CONST_STRPTR)MUIMASTER_NAME, MUI_MIN))) {
        struct EasyStruct es = { sizeof(es), 0, (STRPTR)TITLE, (STRPTR)text(T_NO_MUI), (STRPTR)"OK" };
        EasyRequestArgs(NULL, &es, NULL, NULL);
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
    if (app)
        MUI_DisposeObject(app);
    if (icon)
        FreeDiskObject(icon);
    engine_close();
    clock_close();
    me->pr_WindowPtr = old;
    CloseLibrary(MUIMasterBase);
    return rc;
}
