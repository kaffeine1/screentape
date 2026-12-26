/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The main window with MUI, see ../view.h. */
#include <libraries/asl.h>
#include <libraries/gadtools.h>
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
#include "app.h"
#include "gui.h"
#include "logo.h"
#include "system.h"
#include "view.h"

/* MUI makes a commodity of TITLE. It must differ from the name of screentape-rec, which would find it
 * and say that it is running already. */
#define MUI_MIN 19              /* MUI 3.8; on AmigaOS 4 the first one is 20 */

#ifdef __amigaos4__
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

enum { OWN_ABOUT = EV_VIEW, OWN_PREFS };

struct Library *MUIMasterBase;
Object *app;

static Object *win, *gadget[G_NONE], *list, *popup, *status, *slot, *gauge, *about, *about_text;
static struct DiskObject *icon;

static ULONG value(Object *o, ULONG attr)
{
    ULONG v = 0;

    GetAttr(attr, o, &v);
    return v;
}

/* ---- the list ---- */

/* A line is the title, a line feed, the size: this makes two columns of it. */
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

void view_list_begin(void)
{
    set(list, MUIA_List_Quiet, TRUE);
}

void view_list_remove(int i)
{
    DoMethod(list, MUIM_List_Remove, i);
}

void view_list_insert(int i, const char *title, const char *size)
{
    char line[120];                     /* the list copies it */

    sprintf(line, "%.99s\n%.19s", title, size);
    DoMethod(list, MUIM_List_InsertSingle, (ULONG)line, i);
}

void view_list_set(int i, const char *title, const char *size)
{
    view_list_remove(i);
    view_list_insert(i, title, size);
}

int view_list_active(void)
{
    LONG i = (LONG)value(list, MUIA_List_Active);

    return i < 0 ? NO_ENTRY : i;
}

void view_list_select(int i)
{
    set(list, MUIA_List_Active, i == NO_ENTRY ? MUIV_List_Active_Off : i);
}

void view_list_end(int active)
{
    if (view_list_active() != active)
        view_list_select(active);
    set(list, MUIA_List_Quiet, FALSE);
}

/* ---- the gadgets ---- */

const char *view_string(enum Widget g)
{
    return (const char *)value(gadget[g], MUIA_String_Contents);
}

void view_set_string(enum Widget g, const char *s)
{
    set(gadget[g], MUIA_String_Contents, (ULONG)s);
}

ULONG view_choice(enum Widget g)
{
    return value(gadget[g], g == G_VIDEO ? MUIA_Selected : MUIA_Cycle_Active);
}

/* One by one: a whole group would get a grey patch, labels and all. */
void view_enable(enum Widget g, BOOL on)
{
    if (g == G_MENU_PLAY || g == G_MENU_VIDEO)
        DoMethod(win, MUIM_Window_SetMenuState, g == G_MENU_PLAY ? EV_PLAY_FILE : EV_VIDEO, on);
    else
        set(g == G_DRAWER ? popup : gadget[g], MUIA_Disabled, !on);
}

void view_focus(enum Widget g)
{
    set(win, MUIA_Window_ActiveObject, g == G_NONE ? (ULONG)MUIV_Window_ActiveObject_None : (ULONG)gadget[g]);
}

BOOL view_has_focus(enum Widget g)
{
    return value(win, MUIA_Window_ActiveObject) == (ULONG)gadget[g];
}

/* Two copies here and in view_gauge(): MUI does not look again at the same address. */
void view_status(const char *s)
{
    static char copies[2][STATUS_SIZE];
    static int which;

    which ^= 1;
    strcpy(copies[which], s);
    set(status, MUIA_Floattext_Text, (ULONG)copies[which]);
}

/* MUI makes one % of %% by itself. */
void view_gauge(const char *s, ULONG current, ULONG max)
{
    static char copies[2][GAUGE_SIZE];
    static int which;
    static ULONG old_max = 100;

    if (max != old_max)
        set(gauge, MUIA_Gauge_Max, old_max = max);
    which ^= 1;
    strcpy(copies[which], s);
    SetAttrs(gauge, MUIA_Gauge_InfoText, (ULONG)copies[which], MUIA_Gauge_Current, current, TAG_DONE);
}

void view_busy(BOOL on)
{
    static BOOL page;           /* 0: the button, 1: the bar in its place */

    if (page != on) {
        page = on;
        set(slot, MUIA_Group_ActivePage, page);
    }
}

/* ---- the application ---- */

void view_hide(void)
{
    set(app, MUIA_Application_Iconified, TRUE);
}

void view_show(void)
{
    struct Screen *s;

    set(app, MUIA_Application_Iconified, FALSE);
    if ((s = (struct Screen *)value(win, MUIA_Window_Screen)))
        ScreenToFront(s);
    DoMethod(win, MUIM_Window_ToFront);
}

BOOL view_hidden(void)
{
    return value(app, MUIA_Application_Iconified) != 0;
}

BOOL view_force_quit(void)
{
    return value(app, MUIA_Application_ForceQuit) != 0;
}

struct Screen *view_screen(void)
{
    return value(win, MUIA_Window_Open) ? (struct Screen *)value(win, MUIA_Window_Screen) : NULL;
}

BOOL view_calm(void)
{
    return TRUE;
}

LONG view_ask(const char *buttons, const char *s)
{
    return MUI_Request(app, win, 0, (CONST_STRPTR)TITLE, (CONST_STRPTR)buttons, (CONST_STRPTR)"%s", (ULONG)s);
}

/* A window of the application like the others: everything goes on while it is open. */
static BOOL build_about(void)
{
    static ULONG greys[1 << LOGO_DEPTH][3];
    Object *ok;
    int i;

    for (i = 0; i < 1 << LOGO_DEPTH; i++)
        greys[i][0] = greys[i][1] = greys[i][2] = i * 0x11111111UL;
    about = WindowObject,
        MUIA_Window_Title, (ULONG)TITLE,
        MUIA_Window_RefWindow, (ULONG)win,
        MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered,
        MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
        MUIA_Window_NoMenus, TRUE,
        WindowContents, (ULONG)(VGroup,
            Child, (ULONG)(HGroup,
                MUIA_Group_HorizSpacing, 12,
                Child, (ULONG)(VGroup,
                    Child, (ULONG)VSpace(0),
                    Child, (ULONG)(BodychunkObject,
                        MUIA_FixWidth, LOGO_WIDTH,
                        MUIA_FixHeight, LOGO_HEIGHT,
                        MUIA_Bitmap_Width, LOGO_WIDTH,
                        MUIA_Bitmap_Height, LOGO_HEIGHT,
                        MUIA_Bitmap_SourceColors, (ULONG)greys,
                        MUIA_Bodychunk_Depth, LOGO_DEPTH,
                        MUIA_Bodychunk_Body, (ULONG)logo,
                        MUIA_Bodychunk_Compression, 0,
                        MUIA_Bodychunk_Masking, 0,
                    End),
                    Child, (ULONG)VSpace(0),
                End),
                Child, (ULONG)(about_text = TextObject, End),
            End),
            Child, (ULONG)VSpace(6),
            Child, (ULONG)(HGroup,
                Child, (ULONG)HSpace(0),
                Child, (ULONG)(ok = MUI_MakeObject(MUIO_Button, (ULONG)"  _OK  ")),
                Child, (ULONG)HSpace(0),
            End),
        End),
    End;
    if (!about)
        return FALSE;
    set(ok, MUIA_CycleChain, TRUE);
    set(about, MUIA_Window_DefaultObject, (ULONG)ok);
    DoMethod(ok, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)about, 3, MUIM_Set, MUIA_Window_Open, FALSE);
    DoMethod(about, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             (ULONG)about, 3, MUIM_Set, MUIA_Window_Open, FALSE);
    DoMethod(app, OM_ADDMEMBER, (ULONG)about);
    return TRUE;
}

void view_about(const char *s)
{
    if (!about && !build_about()) {
        view_ask("*_OK", s);
        return;
    }
    set(about_text, MUIA_Text_Contents, (ULONG)s);
    set(about, MUIA_Window_Open, TRUE);
    set(about, MUIA_Window_ActiveObject, MUIV_Window_ActiveObject_None);
    DoMethod(about, MUIM_Window_ToFront);
}

BOOL view_ask_file(char *result, const char *pattern)
{
    struct FileRequester *r;
    BOOL ok = FALSE;

    set(app, MUIA_Application_Sleep, TRUE);
    r = MUI_AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, (ULONG)text(T_CHOOSE_RECORDING),
                                ASLFR_Window, value(win, MUIA_Window_Window),
                                ASLFR_InitialDrawer, (ULONG)view_string(G_DRAWER),
                                ASLFR_InitialPattern, (ULONG)pattern, ASLFR_DoPatterns, TRUE,
                                ASLFR_RejectIcons, TRUE, TAG_DONE);
    if (r) {
        if (MUI_AslRequestTags(r, TAG_DONE) && *r->fr_File) {
            strncpy(result, (const char *)r->fr_Drawer, PATH_SIZE - 1);
            result[PATH_SIZE - 1] = 0;
            ok = AddPart((STRPTR)result, r->fr_File, PATH_SIZE) != 0;
        }
        MUI_FreeAslRequest(r);
    }
    set(app, MUIA_Application_Sleep, FALSE);
    return ok;
}

/* While it is open MUI 3.8 would hang in MUI_DisposeObject(). */
BOOL view_requester_open(void)
{
    return value(popup, MUIA_Popasl_Active) != 0;
}

void view_save_settings(void)
{
    DoMethod(app, MUIM_Application_Save, (ULONG)MUIV_Application_Save_ENV);
    DoMethod(app, MUIM_Application_Save, (ULONG)MUIV_Application_Save_ENVARC);
}

enum Event view_event(ULONG *sigs)
{
    ULONG id = DoMethod(app, MUIM_Application_NewInput, (ULONG)sigs);

    switch (id) {
    case (ULONG)MUIV_Application_ReturnID_Quit:
        return EV_CLOSE;
    case OWN_ABOUT:
        DoMethod(app, MUIM_Application_AboutMUI, (ULONG)win);
        return EV_NONE;
    case OWN_PREFS:
        DoMethod(app, MUIM_Application_OpenConfigWindow, 0, 0);
        return EV_NONE;
    }
    return (enum Event)id;
}

/* ---- opening and closing ---- */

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

static BOOL build(const char *dir, const char *const *stop_keys)
{
    const UBYTE *key = (const UBYTE *)text(T_KEYS);     /* one letter for each choice */
    static struct NewMenu menu[13];
    static const char *motions[4], *lengths[7];
    int i;

    for (i = 0; i < 3; i++)
        motions[i] = text(T_LIGHT + i);
    for (i = 0; i < 6; i++)
        lengths[i] = text(T_UNTIL_STOP + i);

    i = 0;
#define MENU(t, l, k, id) (menu[i].nm_Type = (t), menu[i].nm_Label = (STRPTR)(l), \
                           menu[i].nm_CommKey = (STRPTR)(k), menu[i++].nm_UserData = (APTR)(id))
    MENU(NM_TITLE, text(T_MENU_PROJECT), NULL, 0);
    MENU(NM_ITEM, text(T_MENU_PLAY), "P", EV_PLAY_FILE);
    MENU(NM_ITEM, text(T_MENU_VIDEO), "M", EV_VIDEO);
    MENU(NM_ITEM, NM_BARLABEL, NULL, 0);
    MENU(NM_ITEM, text(T_MENU_ABOUT), "?", EV_ABOUT);
    MENU(NM_ITEM, text(T_MENU_ABOUT_MUI), NULL, OWN_ABOUT);
    MENU(NM_ITEM, NM_BARLABEL, NULL, 0);
    MENU(NM_ITEM, text(T_MENU_QUIT), "Q", EV_CLOSE);
    MENU(NM_TITLE, text(T_MENU_SETTINGS), NULL, 0);
    MENU(NM_ITEM, text(T_MENU_MUI), NULL, OWN_PREFS);
    MENU(NM_END, NULL, NULL, 0);
#undef MENU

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
                    Child, (ULONG)(gadget[G_LIST] = ListviewObject,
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
                    Child, (ULONG)(gadget[G_DRAW] = button(T_DRAW)),
                End),
                Child, (ULONG)(ColGroup(2),
                    GroupFrameT((ULONG)text(T_HOW)),
                    Child, (ULONG)KeyLabel2(text(T_DRAWER), key[0]),
                    Child, (ULONG)(popup = PopaslObject,
                        MUIA_Popstring_String, (ULONG)(gadget[G_DRAWER] = StringObject,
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
                    Child, (ULONG)(gadget[G_NAME] = StringObject,
                        StringFrame,
                        MUIA_CycleChain, TRUE,
                        MUIA_String_MaxLen, NAME_SIZE,
                        MUIA_ControlChar, key[1],
                    End),
                    Child, (ULONG)KeyLabel1(text(T_QUALITY), key[2]),
                    Child, (ULONG)(gadget[G_QUALITY] = CycleObject,
                        MUIA_CycleChain, TRUE,
                        MUIA_Cycle_Entries, (ULONG)motions,
                        MUIA_Cycle_Active, 1,
                        MUIA_ObjectID, 2,
                        MUIA_ControlChar, key[2],
                    End),
                    Child, (ULONG)KeyLabel1(text(T_LENGTH), key[3]),
                    Child, (ULONG)(gadget[G_LENGTH] = CycleObject,
                        MUIA_CycleChain, TRUE,
                        MUIA_Cycle_Entries, (ULONG)lengths,
                        MUIA_ObjectID, 3,
                        MUIA_ControlChar, key[3],
                    End),
                    Child, (ULONG)KeyLabel1(text(T_STOP_KEY), key[5]),
                    Child, (ULONG)(gadget[G_STOP_KEY] = CycleObject,
                        MUIA_CycleChain, TRUE,
                        MUIA_Cycle_Entries, (ULONG)stop_keys,
                        MUIA_ObjectID, 5,
                        MUIA_ControlChar, key[5],
                    End),
                    Child, (ULONG)KeyLabel1(text(T_VIDEO), key[4]),
                    Child, (ULONG)(HGroup,
                        MUIA_Group_HorizSpacing, 6,
                        Child, (ULONG)(gadget[G_VIDEO] = MUI_MakeObject(MUIO_Checkmark, 0)),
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
                            Child, (ULONG)(gadget[G_RECORD] = button(T_RECORD)),
                            Child, (ULONG)(gauge = GaugeObject,
                                GaugeFrame,
                                MUIA_Gauge_Horiz, TRUE,
                                MUIA_Gauge_Max, 100,
                                MUIA_Gauge_InfoText, (ULONG)"",
                            End),
                        End),
                        Child, (ULONG)(gadget[G_STOP] = button(T_STOP)),
                    End),
                    Child, (ULONG)(HGroup,
                        MUIA_Group_SameWidth, TRUE,
                        Child, (ULONG)(gadget[G_PLAY] = button(T_PLAY)),
                        Child, (ULONG)(gadget[G_OPEN] = button(T_OPEN_DRAWER)),
                    End),
                End),
            End),
        End),
    End;
    if (!app)
        return FALSE;

    SetAttrs(gadget[G_VIDEO], MUIA_Selected, TRUE, MUIA_CycleChain, TRUE, MUIA_ObjectID, 4,
             MUIA_ControlChar, key[4], TAG_DONE);
    set(gadget[G_RECORD], MUIA_Text_PreParse, (ULONG)"\33c\33b");
    set(win, MUIA_Window_DefaultObject, (ULONG)gadget[G_LIST]);
    set(gadget[G_DRAW], MUIA_ShortHelp, (ULONG)text(T_HELP_DRAW));
    set(popup, MUIA_ShortHelp, (ULONG)text(T_HELP_DRAWER));
    set(gadget[G_QUALITY], MUIA_ShortHelp, (ULONG)text(T_HELP_QUALITY));
    set(gadget[G_VIDEO], MUIA_ShortHelp, (ULONG)text(T_HELP_VIDEO));
    set(gadget[G_STOP_KEY], MUIA_ShortHelp, (ULONG)text(T_HELP_STOP_KEY));
    set(gadget[G_STOP], MUIA_ShortHelp, (ULONG)text(T_HELP_STOP));
    set(gadget[G_PLAY], MUIA_ShortHelp, (ULONG)text(T_HELP_PLAY));
    set(gadget[G_OPEN], MUIA_ShortHelp, (ULONG)text(T_HELP_OPEN));
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_CLOSE);
    DoMethod(app, MUIM_Notify, MUIA_Application_DoubleStart, TRUE,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_AGAIN);
    DoMethod(list, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_SELECT);
    DoMethod(gadget[G_LIST], MUIM_Notify, MUIA_Listview_DoubleClick, TRUE,       /* Return too */
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_CHOSEN);
    DoMethod(gadget[G_NAME], MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_CHOSEN);
    DoMethod(gadget[G_DRAWER], MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime,
             (ULONG)win, 3, MUIM_Set, MUIA_Window_ActiveObject, (ULONG)gadget[G_NAME]);
    DoMethod(app, MUIM_Notify, MUIA_Application_Iconified, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_SHOWN);
    DoMethod(gadget[G_DRAW], MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_DRAW);
    DoMethod(gadget[G_RECORD], MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_RECORD);
    DoMethod(gadget[G_STOP], MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_STOP);
    DoMethod(gadget[G_PLAY], MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_PLAY);
    DoMethod(gadget[G_OPEN], MUIM_Notify, MUIA_Pressed, FALSE,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_OPEN);
    DoMethod(gadget[G_STOP_KEY], MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
             (ULONG)app, 2, MUIM_Application_ReturnID, EV_KEY);
    DoMethod(app, MUIM_Application_Load, (ULONG)MUIV_Application_Load_ENV);
    return TRUE;
}

BOOL view_open(const char *drawer, const char *const *stop_keys)
{
    if (!(MUIMasterBase = OpenLibrary((CONST_STRPTR)MUIMASTER_NAME, MUI_MIN))
        || !GET_INTERFACE(IMUIMaster, MUIMasterBase)) {
        struct EasyStruct es = { sizeof(es), 0, (STRPTR)TITLE, (STRPTR)text(T_NO_MUI), (STRPTR)"OK" };
        EasyRequestArgs(NULL, &es, NULL, NULL);
        return FALSE;
    }
    if (!build(drawer, stop_keys))
        return FALSE;
    set(win, MUIA_Window_Open, TRUE);
    return value(win, MUIA_Window_Open) != 0;
}

void view_close(void)
{
    if (app)
        MUI_DisposeObject(app);
    if (icon)
        FreeDiskObject(icon);
    DROP_INTERFACE(IMUIMaster);
    CloseLibrary(MUIMasterBase);
}
