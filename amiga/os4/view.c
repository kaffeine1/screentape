/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The main window with ReAction, for AmigaOS 4, see ../gui/view.h. libauto opens the classes. */
#define ALL_REACTION_CLASSES
#include <reaction/reaction.h>
#include <reaction/reaction_macros.h>
#include <devices/inputevent.h>
#include <gadgets/texteditor.h>
#include <libraries/amigaguide.h>
#include <libraries/application.h>
#include <libraries/asl.h>
#include <libraries/gadtools.h>
#include <libraries/keymap.h>
#include <workbench/workbench.h>
#include <proto/amigaguide.h>
#include <proto/application.h>
#include <proto/asl.h>
#include <proto/graphics.h>
#include <proto/icon.h>
#include <proto/intuition.h>
#include <proto/texteditor.h>
#include <proto/utility.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "cgx.h"
#include "gui.h"
#include "logo.h"
#include "view.h"

/* dos.library looks for this when it starts the program. */
static const char stack[] __attribute__((used)) = "$STACK:131072";

#define SETTINGS "ScreenTape.prefs"
#define HEADER   "ScreenTape 1"         /* first line of the settings; another number: another format */
#define DRAWER_SIZE (PATH_SIZE - 40)    /* a name must fit behind it */

static Object *win, *gadget[G_NONE], *status, *row, *slot, *gauge;
static Object *drawer_button;           /* beside G_DRAWER; its ID is that of G_NONE */
static struct Window *window;           /* NULL while it is hidden */
static struct MsgPort *icon_port;       /* what happens to our icon on the Workbench */
static BOOL disabled[G_NONE];
static BOOL gauge_shown;
static enum Widget focus = G_NONE;
static BOOL focus_later;                /* when the window is active */

static struct { LONG left, top, width, height; } box;   /* of the window, inside; width 0: not known */

/* The gadget on the page that does not show must not draw. */
static struct Window *window_of(Object *o)
{
    return o == (gauge_shown ? gadget[G_RECORD] : gauge) ? NULL : window;
}

#define set(o, ...) RefreshSetGadgetAttrs((struct Gadget *)(o), window_of(o), NULL, __VA_ARGS__, TAG_DONE)

static ULONG value(Object *o, ULONG attr)
{
    ULONG v = 0;

    GetAttr(attr, o, &v);
    return v;
}

/* ---- events ---- */

static enum Event queue[16];
static int waiting;

static void post(enum Event e)
{
    if (waiting < 16)
        queue[waiting++] = e;
}

/* ---- the list ---- */

static struct List lines;
static struct ColumnInfo *columns;
static int count, reported = NO_ENTRY;          /* the active line that control.c knows */

static struct Node *line(int i)
{
    struct Node *n = GetHead(&lines);

    while (n && i-- > 0)
        n = GetSucc(n);
    return n;
}

/* The methods draw only the line that changes, and the list stays with the gadget: without it the
 * gadget would show nothing for a moment, each time a window writes something else in its title. */
static ULONG change_list(ULONG method, struct Node *n, struct TagItem *tags)
{
    return DoGadgetMethod((struct Gadget *)gadget[G_LIST], window, NULL, method, NULL, n, tags);
}

void view_list_begin(void)
{
}

void view_list_remove(int i)
{
    struct Node *n = line(i);

    if (n && change_list(LBM_REMNODE, n, NULL))
        count--;
}

void view_list_insert(int i, const char *title, const char *size)
{
    struct TagItem tags[] = {
        { LBNA_Column, 0 }, { LBNCA_CopyText, TRUE }, { LBNCA_Text, (ULONG)title },
        { LBNA_Column, 1 }, { LBNCA_CopyText, TRUE }, { LBNCA_Text, (ULONG)size },
        { LBNCA_HorizJustify, LCJ_RIGHT }, { TAG_DONE, 0 }
    };

    if (change_list(LBM_ADDNODE, i ? line(i - 1) : NULL, tags))
        count++;
}

void view_list_set(int i, const char *title, const char *size)
{
    struct TagItem tags[] = {
        { LBNA_Column, 0 }, { LBNCA_CopyText, TRUE }, { LBNCA_Text, (ULONG)title },
        { LBNA_Column, 1 }, { LBNCA_CopyText, TRUE }, { LBNCA_Text, (ULONG)size }, { TAG_DONE, 0 }
    };
    struct Node *n = line(i);

    if (n)
        change_list(LBM_EDITNODE, n, tags);
}

int view_list_active(void)
{
    LONG i = (LONG)value(gadget[G_LIST], LISTBROWSER_Selected);

    return i < 0 || i >= count ? NO_ENTRY : i;
}

/* view_event() sees the change and tells it. The gadget has a cursor of its own, which we leave alone:
 * once it is there it stays, as dots on a line, also when another one is chosen. */
void view_list_select(int i)
{
    if (i == NO_ENTRY)
        set(gadget[G_LIST], LISTBROWSER_Selected, -1);
    else
        set(gadget[G_LIST], LISTBROWSER_Selected, i, LISTBROWSER_MakeVisible, i);
}

void view_list_end(int active)
{
    if (active != (LONG)value(gadget[G_LIST], LISTBROWSER_Selected))
        view_list_select(active);
}

/* ---- the gadgets ---- */

const char *view_string(enum Widget g)
{
    const char *s = (const char *)value(gadget[g], STRINGA_TextVal);

    return s ? s : "";
}

void view_set_string(enum Widget g, const char *s)
{
    set(gadget[g], STRINGA_TextVal, s);
}

ULONG view_choice(enum Widget g)
{
    if (g == G_VIDEO)
        return value(gadget[g], GA_Selected) != 0;
    return value(gadget[g], CHOOSER_Selected);
}

/* window.class makes the menu again from this each time the window opens. */
static struct NewMenu menu[8];

static void enable_item(int item, BOOL on)
{
    menu[item + 1].nm_Flags = on ? 0 : NM_ITEMDISABLED;
    if (window && window->MenuStrip) {
        if (on)
            OnMenu(window, FULLMENUNUM(0, item, NOSUB));
        else
            OffMenu(window, FULLMENUNUM(0, item, NOSUB));
    }
}

void view_enable(enum Widget g, BOOL on)
{
    if (disabled[g] == !on)
        return;
    disabled[g] = !on;
    if (g == G_MENU_PLAY || g == G_MENU_VIDEO)
        enable_item(g == G_MENU_PLAY ? 0 : 1, on);
    else
        set(gadget[g], GA_Disabled, !on);
    if (g == G_DRAWER)
        set(drawer_button, GA_Disabled, !on);
}

/* Only the strings get the keys from Intuition. While no gadget has them they come to key(), which
 * moves in the list and knows the button that Return presses: an active button would see the end
 * of the Return that brought us there.
 * In a window that is not active no string can get them, and after a requester ours is not yet. */
void view_focus(enum Widget g)
{
    focus = g;
    focus_later = FALSE;
    if (!window || (g != G_DRAWER && g != G_NAME))
        return;
    if (window->Flags & WFLG_WINDOWACTIVE)
        IDoMethod(win, WM_ACTIVATEGADGET, gadget[g]);
    else {
        focus_later = TRUE;
        ActivateWindow(window);
    }
}

BOOL view_has_focus(enum Widget g)
{
    return focus == g;
}

void view_status(const char *s)
{
    static char text[STATUS_SIZE + 2];

    /* texteditor.gadget 53.32 does not draw bold letters. ESC h gives the line the colour for this. */
    snprintf(text, sizeof(text), "%s%s", !strncmp(s, "\33b", 2) ? "\33h" : "", s);
    set(status, GA_TEXTEDITOR_Contents, text);
    set(status, GA_TEXTEDITOR_CursorY, 0, GA_TEXTEDITOR_Prop_First, 0);
}

/* Two copies: the gadget keeps the address, and could take the same one for the same text. */
void view_gauge(const char *s, ULONG current, ULONG max)
{
    static char copies[2][GAUGE_SIZE];
    static int which;
    char *p = copies[which ^= 1];

    do {
        if (*s == '%')
            s++;
    } while ((*p++ = *s++));
    set(gauge, FUELGAUGE_Max, max, FUELGAUGE_Level, current, GA_Text, copies[which]);
}

void view_busy(BOOL on)
{
    if (gauge_shown == on)
        return;
    gauge_shown = on;
    SetGadgetAttrs((struct Gadget *)slot, window, NULL, PAGE_Current, on, TAG_DONE);
    if (window)
        RethinkLayout((struct Gadget *)row, window, NULL, TRUE);
}

/* ---- the help, and the moments to keep still ---- */

static AMIGAGUIDECONTEXT guide;         /* works on by itself; its messages come to poll_help() */
static BOOL guide_ready;
static enum Page page;                  /* the one to show */
static ULONG windows_then;              /* view_calm() has seen these */

/* amigaguide.datatype changes gadgets while it lays out its window: for that Intuition takes two of its
 * locks the wrong way round. If another program changes a gadget at that moment, both wait for ever, and
 * the mouse and the keyboard with them (AmigaOS 4.1 FE U3). The list changes when a window opens, so we
 * would meet it often. We wait until the windows have been the same for a while, not counting numbers in
 * the titles; but something moves all the time on some screens, so not longer than LONGEST. */
#define STILL   (TICKS_PER_SECOND * 4 / 5)
#define LONGEST (TICKS_PER_SECOND * 5)

static ULONG windows_now(void)
{
    ULONG lock = LockIBase(0), sum = 1;
    struct Window *w;
    const char *t;

    Forbid();                           /* the titles belong to other programs */
    for (w = window->WScreen->FirstWindow; w; w = w->NextWindow) {
        sum = sum * 31 + (ULONG)w;
        for (t = (const char *)w->Title; t && *t; t++)
            if (*t < '0' || *t > '9')
                sum = sum * 31 + *t;
    }
    Permit();
    UnlockIBase(lock);
    return sum;
}

BOOL view_calm(void)
{
    static LONG moved, waiting_since, asked;
    struct DateStamp d;
    ULONG sum;
    LONG now;

    if (!window)
        return TRUE;
    DateStamp(&d);
    now = (d.ds_Days % 1000 * 1440 + d.ds_Minute) * 60 * TICKS_PER_SECOND + d.ds_Tick;
    sum = windows_now();
    if (sum != windows_then || (guide && !guide_ready)) {
        windows_then = sum;
        moved = now;
    }
    if (now < asked || now - asked > 2 * TICKS_PER_SECOND)
        waiting_since = now;            /* nobody was waiting */
    asked = now;
    if (now >= moved && now - moved < STILL && now >= waiting_since && now - waiting_since < LONGEST)
        return FALSE;
    waiting_since = now;
    return TRUE;
}

void show_help(enum Page p)
{
    static STRPTR nodes[] = { (STRPTR)"Window", (STRPTR)"Player", NULL };       /* as enum Page */
    static struct NewAmigaGuide nag;

    page = p;
    windows_then = 0;                   /* no longer calm */
    if (guide_ready) {
        SetAmigaGuideContext(guide, page, TAG_DONE);
        SendAmigaGuideContext(guide, TAG_DONE);
    } else if (!guide) {
        nag.nag_Client = NULL;          /* of the last time */
        nag.nag_Lock = GetProgramDir();
        nag.nag_Name = (STRPTR)TITLE ".guide";
        nag.nag_Context = nodes;
        guide = OpenAmigaGuideAsync(&nag, TAG_DONE);
    }
}

static void close_help(void)
{
    if (guide)
        CloseAmigaGuide(guide);
    guide = NULL;
    guide_ready = FALSE;
}

static void poll_help(void)
{
    struct AmigaGuideMsg *m;

    while (guide && (m = GetAmigaGuideMsg(guide))) {
        ULONG type = m->agm_Type, error = m->agm_Pri_Ret;

        ReplyAmigaGuideMsg(m);
        if (type == ActiveToolID && !guide_ready) {
            guide_ready = TRUE;
            show_help(page);            /* now it can go there */
        } else if (type == ShutdownMsgID || (type == ToolStatusID && error))
            close_help();
    }
}

/* ---- the application ---- */

static ULONG app;                       /* 0: application.library does not know us */
static char program_file[PATH_SIZE];
static struct MsgPort *app_port;
static BOOL forced;

static void remember_box(void)
{
    if (window) {
        box.left = window->LeftEdge;
        box.top = window->TopEdge;
        box.width = window->Width - window->BorderLeft - window->BorderRight;
        box.height = window->Height - window->BorderTop - window->BorderBottom;
    }
}

/* Has the user put our icon in AmiDock? It adds one more for every program that runs, also then. */
static BOOL dock_has_us(void)
{
    static const char path[] = "<key>FileName</key>";
    char line[PATH_SIZE + 40], *s, *end;
    BPTR f = Open((CONST_STRPTR)"ENV:Sys/AmiDock.amiga.com.xml", MODE_OLDFILE), us, other;
    BOOL next = FALSE, found = FALSE;

    if (!f)
        return FALSE;
    us = Lock((CONST_STRPTR)program_file, SHARED_LOCK);
    while (us && !found && FGets(f, (STRPTR)line, sizeof(line))) {
        if (next && (s = strstr(line, "<string>")) && (end = strstr(s, "</string>"))) {
            *end = 0;
            s += 8;
            /* The same name first: the other files can be on a disk that is not there. */
            if (!Stricmp(FilePart((CONST_STRPTR)s), FilePart((CONST_STRPTR)program_file))
                && (other = Lock((CONST_STRPTR)s, SHARED_LOCK))) {
                found = SameLock(us, other) == LOCK_SAME;
                UnLock(other);
            }
        }
        next = strstr(line, path) != NULL;
    }
    UnLock(us);
    Close(f);
    return found;
}

/* On the default public screen, where it was the last time if it fits there. */
static BOOL open_window(void)
{
    struct Screen *s = LockPubScreen(NULL);

    if (s && box.width && box.left + box.width <= s->Width && box.top + box.height <= s->Height)
        SetAttrs(win, WINDOW_Position, 0, WA_Left, box.left, WA_Top, box.top,
                 WA_InnerWidth, box.width, WA_InnerHeight, box.height, TAG_DONE);
    window = (struct Window *)IDoMethod(win, WM_OPEN, NULL);
    if (s)
        UnlockPubScreen(NULL, s);
    if (window && app)
        SetApplicationAttrs(app, APPATTR_Hidden, FALSE, TAG_DONE);
    return window != NULL;
}

/* AmiDock shows us, with its own icon or with that of the user; a click on either brings us back. The user
 * can have changed that since the start. */
static BOOL in_dock(void)
{
    struct ApplicationIconInfo info;

    if (!app || !FindApplication(FINDAPP_Name, "AmiDock", TAG_DONE))
        return FALSE;
    memset(&info, 0, sizeof(info));
    info.iconType = dock_has_us() ? APPICONT_None : APPICONT_ProgramIcon;
    SetApplicationAttrs(app, APPATTR_IconType, &info, TAG_DONE);
    return TRUE;
}

/* An icon on the Workbench only without AmiDock: the one of the program can be there already. Without an
 * icon it still comes back: at the end of a recording, or with a second start. */
void view_hide(void)
{
    if (!window)
        return;
    remember_box();
    if (in_dock() || !IDoMethod(win, WM_ICONIFY, NULL))
        IDoMethod(win, WM_CLOSE, NULL);
    window = NULL;
    if (app)
        SetApplicationAttrs(app, APPATTR_Hidden, TRUE, TAG_DONE);
}

void view_show(void)
{
    if (!window) {
        if (!open_window())
            return;
        post(EV_SHOWN);
        ScreenToFront(window->WScreen);
        return;             /* it is in front; WindowToFront() would work later, when the player is open too */
    }
    ScreenToFront(window->WScreen);
    WindowToFront(window);
    ActivateWindow(window);
}

BOOL view_hidden(void)
{
    return window == NULL;
}

BOOL view_force_quit(void)
{
    return forced;
}

struct Screen *view_screen(void)
{
    return window ? window->WScreen : NULL;
}

/* While another window of ours waits for an answer. It also keeps window.class from holding up
 * the menus of the screen. */
static void sleep_window(BOOL on)
{
    SetAttrs(win, WA_BusyPointer, on, TAG_DONE);
}

/* Lines that are too long get a second one, best after a /. */
static void fold(char *to, const char *s, size_t size)
{
    char *end = to + size - 1, *start = to, *best = NULL;

    while (*s && to < end) {
        if (*s == '\n')
            start = to + 1, best = NULL;
        *to++ = *s++;
        if (to[-1] == '/' || to[-1] == ' ')
            best = to;
        if (to - start > 60 && *s && *s != '\n' && to < end) {
            if (best && best < to)
                memmove(best + 1, best, to - best);
            else
                best = to;
            *best = '\n';
            start = best + 1;
            best = NULL;
            to++;
        }
    }
    *to = 0;
}

/* requester.class gives Return to the first button, which may be the one that destroys something, and
 * has no attribute for another one. So a question gets a window of ours. */
static LONG question(const char *buttons, const char *s, struct Screen *screen)
{
    char words[4][60], body[PATH_SIZE + 300];
    Object *o, *line, *b;
    LONG answer = -1, safe = 0;
    ULONG mask = 0, result, sigs;
    UWORD code;
    int n = 0, i, k;

    for (k = 0; *buttons; buttons++) {
        if (*buttons == '|') {
            words[n][k] = 0;
            k = 0;
            if (++n == 4)
                return 0;
        } else if (*buttons == '*')
            safe = n + 1;
        else if (k < (int)sizeof(words[0]) - 1)
            words[n][k++] = *buttons;
    }
    words[n++][k] = 0;
    safe %= n;                          /* the last one is 0 */
    fold(body, s, sizeof(body));

    line = HLayoutObject, LAYOUT_EvenSize, TRUE, End;
    o = WindowObject,
        WA_Title, TITLE,
        WA_DragBar, TRUE,
        WA_CloseGadget, TRUE,
        WA_DepthGadget, TRUE,
        WA_Activate, TRUE,
        screen ? WA_PubScreen : TAG_IGNORE, screen,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_REFRESHWINDOW | IDCMP_RAWKEY,
        window ? WINDOW_RefWindow : TAG_IGNORE, window,
        WINDOW_Position, window ? WPOS_CENTERWINDOW : WPOS_CENTERSCREEN,
        WINDOW_Layout, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_InnerSpacing, 12,
            LAYOUT_AddImage, LabelObject,
                LABEL_Underscore, 0,            /* a path may have one */
                LABEL_Justification, LJ_CENTER,
                LABEL_Text, body,
            End,
            LAYOUT_AddChild, line,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!o || !line) {
        if (o)
            DisposeObject(o);
        else if (line)
            DisposeObject(line);
        return 0;
    }
    for (i = 0; i < n; i++) {
        b = NewObject(BUTTON_GetClass(), NULL, GA_ID, i + 1, GA_RelVerify, TRUE, GA_Text, words[i],
                      BUTTON_SoftStyle, (i + 1) % n == safe ? FSF_BOLD : FS_NORMAL, TAG_DONE);
        if (!b)
            answer = 0;
        else
            SetAttrs(line, LAYOUT_AddChild, b, TAG_DONE);
    }
    if (!answer || !IDoMethod(o, WM_OPEN, NULL))
        answer = 0;
    else
        GetAttr(WINDOW_SigMask, o, &mask);
    while (answer < 0) {
        sigs = Wait(mask | SIGBREAKF_CTRL_C);
        while (answer < 0 && (result = IDoMethod(o, WM_HANDLEINPUT, &code)) != WMHI_LASTMSG)
            switch (result & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW:
                answer = 0;
                break;
            case WMHI_GADGETUP:
                answer = (result & WMHI_GADGETMASK) % n;
                break;
            case WMHI_RAWKEY:
                code = result & WMHI_KEYMASK;
                if (code == RAWKEY_ESC)
                    answer = 0;
                else if ((code == RAWKEY_RETURN || code == RAWKEY_ENTER)
                         && !(value(o, WINDOW_Qualifier) & IEQUALIFIER_REPEAT))
                    answer = safe;
                break;
            }
        if (sigs & SIGBREAKF_CTRL_C) {
            SetSignal(SIGBREAKF_CTRL_C, SIGBREAKF_CTRL_C);      /* the main loop wants it too */
            if (answer < 0)
                answer = 0;
        }
    }
    DisposeObject(o);
    return answer;
}

/* The logo, for this screen. */
static struct BitMap *draw_logo(struct Screen *screen)
{
    static UBYTE rgb[LOGO_HEIGHT][LOGO_WIDTH][3];
    struct BitMap *friend = screen->RastPort.BitMap, *bm;
    struct RastPort rp;
    int x, y, plane, grey;

    if (!(bm = AllocBitMapTags(LOGO_WIDTH, LOGO_HEIGHT, GetBitMapAttr(friend, BMA_DEPTH),
                               BMATags_Friend, friend, TAG_DONE)))
        return NULL;
    for (y = 0; y < LOGO_HEIGHT; y++)
        for (x = 0; x < LOGO_WIDTH; x++) {
            for (grey = plane = 0; plane < LOGO_DEPTH; plane++)
                grey |= (logo[(y * LOGO_DEPTH + plane) * LOGO_WIDTH / 8 + x / 8] >> (7 - x % 8) & 1) << plane;
            rgb[y][x][0] = rgb[y][x][1] = rgb[y][x][2] = grey * 17;
        }
    InitRastPort(&rp);
    rp.BitMap = bm;
    cgx_WritePixelArray(rgb, 0, 0, LOGO_WIDTH * 3, &rp, 0, 0, LOGO_WIDTH, LOGO_HEIGHT, RECTFMT_RGB);
    return bm;
}

static LONG requester(const char *buttons, const char *s, BOOL with_logo)
{
    struct Screen *screen = window ? NULL : LockPubScreen(NULL);
    struct BitMap *bm = NULL;
    Object *o, *image = NULL;
    LONG answer = 0;

    sleep_window(TRUE);
    if (with_logo && (window || screen) && (bm = draw_logo(window ? window->WScreen : screen)))
        image = BitMapObject,
            BITMAP_Screen, window ? window->WScreen : screen,
            BITMAP_BitMap, bm,
            BITMAP_Width, LOGO_WIDTH,
            BITMAP_Height, LOGO_HEIGHT,
        End;
    if (strchr(buttons, '|'))
        answer = question(buttons, s, screen);
    else if ((o = NewObject(REQUESTER_GetClass(), NULL, REQ_Type, REQTYPE_INFO, REQ_TitleText, TITLE,
                            REQ_BodyText, s, REQ_GadgetText, *buttons == '*' ? buttons + 1 : buttons,
                            REQ_Image, image ? (ULONG)image : REQIMAGE_INFO, TAG_DONE))) {
        IDoMethod(o, RM_OPENREQ, NULL, window, screen);
        DisposeObject(o);
    }
    if (image)
        DisposeObject(image);
    if (bm)
        FreeBitMap(bm);
    sleep_window(FALSE);
    if (screen)
        UnlockPubScreen(NULL, screen);
    return answer;
}

LONG view_ask(const char *buttons, const char *s)
{
    return requester(buttons, s, FALSE);
}

void view_about(const char *s)
{
    requester("*_OK", s, TRUE);
}

BOOL view_ask_file(char *result, const char *pattern)
{
    struct FileRequester *r;
    BOOL ok = FALSE;

    sleep_window(TRUE);
    r = AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, text(T_CHOOSE_RECORDING),
                            ASLFR_Window, window, ASLFR_InitialDrawer, view_string(G_DRAWER),
                            ASLFR_InitialPattern, pattern, ASLFR_DoPatterns, TRUE,
                            ASLFR_RejectIcons, TRUE, TAG_DONE);
    if (r) {
        if (AslRequestTags(r, TAG_DONE) && *r->fr_File) {
            strncpy(result, (const char *)r->fr_Drawer, PATH_SIZE - 1);
            result[PATH_SIZE - 1] = 0;
            ok = AddPart((STRPTR)result, r->fr_File, PATH_SIZE) != 0;
        }
        FreeAslRequest(r);
    }
    sleep_window(FALSE);
    return ok;
}

/* choose_drawer() waits for it. */
BOOL view_requester_open(void)
{
    return FALSE;
}

static void choose_drawer(void)
{
    struct FileRequester *r;

    sleep_window(TRUE);
    r = AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, text(T_CHOOSE_DRAWER), ASLFR_Window, window,
                            ASLFR_InitialDrawer, view_string(G_DRAWER), ASLFR_DrawersOnly, TRUE, TAG_DONE);
    if (r) {
        if (AslRequestTags(r, TAG_DONE) && *r->fr_Drawer && strlen((const char *)r->fr_Drawer) < DRAWER_SIZE)
            view_set_string(G_DRAWER, (const char *)r->fr_Drawer);
        FreeAslRequest(r);
    }
    sleep_window(FALSE);
}

/* ---- the settings ---- */

struct Settings {
    char drawer[DRAWER_SIZE];
    int quality, length, stop_key, video;
};

static void save_to(const char *name, const char *data)
{
    BPTR f = Open((CONST_STRPTR)name, MODE_NEWFILE);

    if (f) {
        Write(f, data, strlen(data));
        Close(f);
    }
}

void view_save_settings(void)
{
    char data[PATH_SIZE + 160];

    remember_box();
    snprintf(data, sizeof(data), HEADER "\n%s\n%d %d %d %d\n%d %d %d %d\n", view_string(G_DRAWER),
             (int)view_choice(G_QUALITY), (int)view_choice(G_LENGTH), (int)view_choice(G_STOP_KEY),
             (int)view_choice(G_VIDEO), (int)box.left, (int)box.top, (int)box.width, (int)box.height);
    save_to("ENV:" SETTINGS, data);
    save_to("ENVARC:" SETTINGS, data);
}

static BOOL next_line(BPTR f, char *s, ULONG size)
{
    if (!FGets(f, (STRPTR)s, size))
        return FALSE;
    s[strcspn(s, "\n")] = 0;
    return TRUE;
}

/* What it cannot read or does not believe leaves the defaults. */
static void load_settings(struct Settings *s, int keys)
{
    struct Settings n;
    char data[PATH_SIZE];
    int left, up, width, height;
    BPTR f = Open((CONST_STRPTR)"ENV:" SETTINGS, MODE_OLDFILE);

    if (!f && !(f = Open((CONST_STRPTR)"ENVARC:" SETTINGS, MODE_OLDFILE)))
        return;
    if (next_line(f, data, sizeof(data)) && !strcmp(data, HEADER)
        && next_line(f, data, sizeof(data)) && strlen(data) < sizeof(n.drawer)
        && strcpy(n.drawer, data) && next_line(f, data, sizeof(data))
        && sscanf(data, "%d %d %d %d", &n.quality, &n.length, &n.stop_key, &n.video) == 4
        && n.quality >= 0 && n.quality < 3 && n.length >= 0 && n.length < 6
        && n.stop_key >= 0 && n.stop_key < keys && (n.video & ~1) == 0) {
        *s = n;
        if (next_line(f, data, sizeof(data))
            && sscanf(data, "%d %d %d %d", &left, &up, &width, &height) == 4
            && left >= 0 && up >= 0 && width > 0 && width < 32768 && height > 0 && height < 32768) {
            box.left = left;
            box.top = up;
            box.width = width;
            box.height = height;
        }
    }
    Close(f);
}

/* ---- input ---- */

static const enum Event button_event[G_NONE] = {
    [G_DRAW] = EV_DRAW, [G_RECORD] = EV_RECORD, [G_STOP] = EV_STOP, [G_PLAY] = EV_PLAY, [G_OPEN] = EV_OPEN,
    [G_STOP_KEY] = EV_KEY
};

/* Tab in a string never comes here. */
static void gadget_up(enum Widget g, UWORD code)
{
    focus = G_NONE;
    switch (g) {
    case G_LIST:                /* a single click: view_event() sees it */
        if (value(gadget[G_LIST], LISTBROWSER_RelEvent) == LBRE_DOUBLECLICK)
            post(EV_CHOSEN);
        break;
    case G_DRAWER:
        if (code == RAWKEY_HELP)
            show_help(PAGE_WINDOW);
        else
            view_focus(G_NAME);
        break;
    case G_NONE:                /* the button beside it */
        choose_drawer();
        break;
    case G_NAME:
        if (code == RAWKEY_HELP)
            show_help(PAGE_WINDOW);
        else
            post(EV_CHOSEN);
        break;
    default:
        if (g < G_NONE && button_event[g] != EV_NONE)
            post(button_event[g]);
    }
}

static void menu_picked(UWORD code)
{
    struct MenuItem *item;

    while (code != MENUNULL && window && (item = ItemAddress(window->MenuStrip, code))) {
        post((enum Event)(ULONG)GTMENUITEM_USERDATA(item));
        code = item->NextSelect;
    }
}

/* The keys that no gadget wanted. */
static void key(UWORD code)
{
    int i = view_list_active();
    enum Widget g;

    switch (code) {
    case RAWKEY_CRSRUP:
    case RAWKEY_CRSRDOWN:
        if (count && !disabled[G_LIST]) {
            focus = G_NONE;
            i += code == RAWKEY_CRSRUP ? -1 : 1;
            view_list_select(i < 0 ? 0 : i < count ? i : count - 1);
        }
        break;
    case RAWKEY_RETURN:
    case RAWKEY_ENTER:             /* held down it would choose and record at once */
        if (value(win, WINDOW_Qualifier) & IEQUALIFIER_REPEAT)
            break;
        if (focus == G_RECORD || focus == G_STOP) {
            if (!disabled[focus])
                post(button_event[focus]);
        } else if (i != NO_ENTRY && !disabled[G_LIST])
            post(EV_CHOSEN);
        break;
    case RAWKEY_TAB:               /* from the list to the first gadget */
        for (g = G_DRAW; g < G_OPEN && disabled[g]; g++)
            ;
        if (!disabled[g]) {
            focus = G_NONE;
            IDoMethod(win, WM_ACTIVATEGADGET, gadget[g]);
        }
        break;
    case RAWKEY_HELP:
        show_help(PAGE_WINDOW);
        break;
    }
}

static void poll_app(void)
{
    struct ApplicationMsg *m;

    while (app_port && (m = (struct ApplicationMsg *)GetMsg(app_port))) {
        ULONG type = m->type;

        ReplyMsg((struct Message *)m);
        switch (type) {
        case APPLIBMT_ForceQuit:
            forced = TRUE;
            /* fall through */
        case APPLIBMT_Quit:
            post(EV_CLOSE);
            break;
        case APPLIBMT_Hide:
            view_hide();
            break;
        case APPLIBMT_Unhide:
        case APPLIBMT_ToFront:
        case APPLIBMT_Unique:           /* somebody has started us again */
            post(EV_AGAIN);
            break;
        }
    }
}

enum Event view_event(ULONG *sigs)
{
    enum Event e = EV_NONE;
    ULONG result;
    UWORD code = 0;
    int active, i;

    poll_app();
    poll_help();
    pview_late();
    while ((result = IDoMethod(win, WM_HANDLEINPUT, &code)) != WMHI_LASTMSG)
        switch (result & WMHI_CLASSMASK) {
        case WMHI_CLOSEWINDOW:
            post(EV_CLOSE);
            break;
        case WMHI_ACTIVE:
            if (focus_later)
                view_focus(focus);
            break;
        case WMHI_ICONIFY:
            view_hide();
            break;
        case WMHI_UNICONIFY:
            view_show();
            break;
        case WMHI_MENUPICK:
            menu_picked(result & WMHI_MENUMASK);
            break;
        case WMHI_RAWKEY:
            key(result & WMHI_KEYMASK);
            break;
        case WMHI_GADGETUP:
            gadget_up((enum Widget)((result & WMHI_GADGETMASK) - 1), code);
            break;
        }
    if ((active = view_list_active()) != reported) {
        reported = active;
        post(EV_SELECT);
    }
    if (waiting) {
        e = queue[0];
        waiting--;
        for (i = 0; i < waiting; i++)
            queue[i] = queue[i + 1];
        *sigs = 0;                      /* what is done now can change the list again */
        return e;
    }
    *sigs = value(win, WINDOW_SigMask) | 1UL << icon_port->mp_SigBit;
    if (app_port)
        *sigs |= 1UL << app_port->mp_SigBit;
    if (guide)
        *sigs |= AmigaGuideSignal(guide);
    return e;
}

/* ---- opening and closing ---- */

/* Tab reaches it. The number of a gadget is never 0. */
#define GADGET(g) GA_ID, (g) + 1, GA_RelVerify, TRUE, GA_TabCycle, TRUE

static Object *button(enum Widget g, enum Text label, enum Text hint)
{
    return gadget[g] = NewObject(BUTTON_GetClass(), NULL, GADGET(g), GA_Text, text(label),
                                 BUTTON_SoftStyle, g == G_RECORD ? FSF_BOLD : FS_NORMAL,
                                 hint == label ? TAG_IGNORE : GA_HintInfo, text(hint), TAG_DONE);
}

/* The letters of T_KEYS: for each gadget the one in its label is underlined. */
enum { K_DRAWER, K_NAME, K_QUALITY, K_LENGTH, K_VIDEO, K_STOP_KEY, KEYS };
static char keys[KEYS][2];

static Object *label(int k, enum Text t)
{
    static char copies[KEYS][80];
    const char *s = text(t), *p = s;

    while (*p && ToLower((UBYTE)*p) != (UBYTE)*keys[k])
        p++;
    snprintf(copies[k], sizeof(copies[k]), "%.*s%s%s", (int)(p - s), s, *p ? "_" : "", p);
    return LabelObject, LABEL_Text, copies[k], End;
}

static Object *chooser(enum Widget g, int k, const char *const *choices, int selected, ULONG hint)
{
    return gadget[g] = ChooserObject,
        GADGET(g),
        GA_ActivateKey, keys[k],
        hint ? GA_HintInfo : TAG_IGNORE, hint,
        CHOOSER_PopUp, TRUE,
        CHOOSER_LabelArray, choices,
        CHOOSER_Selected, selected,
    End;
}

static void build_menu(void)
{
    int i = 0;

#define MENU(t, l, k, id) (menu[i].nm_Type = (t), menu[i].nm_Label = (STRPTR)(l), \
                           menu[i].nm_CommKey = (STRPTR)(k), menu[i++].nm_UserData = (APTR)(id))
    MENU(NM_TITLE, text(T_MENU_PROJECT), NULL, 0);
    MENU(NM_ITEM, text(T_MENU_PLAY), "P", EV_PLAY_FILE);        /* enable_item() counts on the order */
    MENU(NM_ITEM, text(T_MENU_VIDEO), "M", EV_VIDEO);
    MENU(NM_ITEM, NM_BARLABEL, NULL, 0);
    MENU(NM_ITEM, text(T_MENU_ABOUT), "?", EV_ABOUT);
    MENU(NM_ITEM, NM_BARLABEL, NULL, 0);
    MENU(NM_ITEM, text(T_MENU_QUIT), "Q", EV_CLOSE);
    MENU(NM_END, NULL, NULL, 0);
#undef MENU
}

static BOOL build(const char *dir, const char *const *stop_keys)
{
    static const char *motions[4], *lengths[7];
    struct Settings s = { "", 1, 0, 0, 1 };
    struct Screen *screen;
    struct DiskObject *icon;
    Object *scroller;
    int font, visible, width, size_width, i;

    for (i = 0; i < KEYS; i++)
        keys[i][0] = text(T_KEYS)[i];
    for (i = 0; i < 3; i++)
        motions[i] = text(T_LIGHT + i);
    for (i = 0; i < 6; i++)
        lengths[i] = text(T_UNTIL_STOP + i);
    for (i = 0; stop_keys[i]; i++)
        ;
    strncpy(s.drawer, dir, sizeof(s.drawer) - 1);
    load_settings(&s, i);
    build_menu();

    if (!(screen = LockPubScreen(NULL)))
        return FALSE;
    font = screen->Font->ta_YSize;
    visible = screen->Height / font < 45 ? 3 : 5;       /* a large font on a small screen */
    width = 40 * font < screen->Width - 40 ? 40 * font : screen->Width - 40;
    size_width = TextLength(&screen->RastPort, (CONST_STRPTR)"00000 x 00000", 13);
    UnlockPubScreen(NULL, screen);

    /* A long title is cut, the size at the right stays. */
    columns = AllocLBColumnInfo(2, LBCIA_Column, 0, LBCIA_Weight, 100, LBCIA_Separator, FALSE,
                                LBCIA_Column, 1, LBCIA_Width, size_width, LBCIA_Separator, FALSE, TAG_DONE);
    if (!columns || !(icon_port = CreateMsgPort()))
        return FALSE;

    if ((icon = GetDiskObject((CONST_STRPTR)"PROGDIR:" TITLE)))
        icon->do_CurrentX = icon->do_CurrentY = NO_ICON_POSITION;       /* not on top of the program */

    scroller = ScrollerObject, SCROLLER_Orientation, SORIENT_VERT, End;
    win = WindowObject,
        WA_Title, TITLE,
        WA_ScreenTitle, version + 6,            /* without $VER: */
        WA_DragBar, TRUE,
        WA_CloseGadget, TRUE,
        WA_DepthGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_SmartRefresh, TRUE,                  /* LAYOUT_DeferLayout needs it */
        WA_Activate, TRUE,
        WA_InnerWidth, width,
        /* Without IDCMP_VANILLAKEY: the keys that no gadget wants come as raw keys. */
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_GADGETDOWN | IDCMP_REFRESHWINDOW | IDCMP_NEWSIZE
                  | IDCMP_RAWKEY | IDCMP_IDCMPUPDATE | IDCMP_MENUPICK | IDCMP_EXTENDEDMOUSE
                  | IDCMP_ACTIVEWINDOW,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_IconifyGadget, TRUE,
        WINDOW_AppPort, icon_port,
        WINDOW_IconTitle, TITLE,
        icon ? WINDOW_Icon : TAG_IGNORE, icon,
        WINDOW_GadgetHelp, TRUE,
        WINDOW_NewMenu, menu,
        WINDOW_MenuUserData, WGUD_IGNORE,
        WINDOW_Layout, VLayoutObject,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_AddChild, VLayoutObject,
                LAYOUT_BevelStyle, BVS_GROUP,
                LAYOUT_Label, text(T_WHAT),
                LAYOUT_SpaceOuter, TRUE,
                /* Without Tab: it has the cursor keys whenever no gadget has the keys. */
                LAYOUT_AddChild, gadget[G_LIST] = ListBrowserObject,
                    GA_ID, G_LIST + 1,
                    GA_RelVerify, TRUE,
                    LISTBROWSER_ColumnInfo, columns,
                    LISTBROWSER_Labels, &lines,
                    LISTBROWSER_ShowSelected, TRUE,
                    LISTBROWSER_MinVisible, visible,
                End,
                LAYOUT_AddChild, button(G_DRAW, T_DRAW, T_HELP_DRAW),
                CHILD_WeightedHeight, 0,
            End,
            LAYOUT_AddChild, VLayoutObject,
                LAYOUT_BevelStyle, BVS_GROUP,
                LAYOUT_Label, text(T_HOW),
                LAYOUT_SpaceOuter, TRUE,
                /* Not getfile.gadget: it takes a drawer typed without a / at the end for a file. */
                LAYOUT_AddChild, HLayoutObject,
                    LAYOUT_InnerSpacing, 0,
                    LAYOUT_AddChild, gadget[G_DRAWER] = StringObject,
                        GADGET(G_DRAWER),
                        GA_ActivateKey, keys[K_DRAWER],
                        GA_HintInfo, text(T_HELP_DRAWER),
                        STRINGA_MaxChars, DRAWER_SIZE,
                        STRINGA_MinVisible, 12,
                        STRINGA_ExitHelp, TRUE,
                        STRINGA_TextVal, s.drawer,
                    End,
                    /* Without Tab, which goes on from the drawer to the name. */
                    LAYOUT_AddChild, drawer_button = ButtonObject,
                        GA_ID, G_NONE + 1,
                        GA_RelVerify, TRUE,
                        GA_HintInfo, text(T_HELP_DRAWER),
                        BUTTON_AutoButton, BAG_POPDRAWER,
                    End,
                    CHILD_WeightedWidth, 0,
                End,
                CHILD_Label, label(K_DRAWER, T_DRAWER),
                LAYOUT_AddChild, gadget[G_NAME] = StringObject,
                    GADGET(G_NAME),
                    GA_ActivateKey, keys[K_NAME],
                    STRINGA_MaxChars, NAME_SIZE,
                    STRINGA_MinVisible, 12,
                    STRINGA_ExitHelp, TRUE,
                End,
                CHILD_Label, label(K_NAME, T_NAME),
                LAYOUT_AddChild, chooser(G_QUALITY, K_QUALITY, motions, s.quality,
                                         (ULONG)text(T_HELP_QUALITY)),
                CHILD_Label, label(K_QUALITY, T_QUALITY),
                LAYOUT_AddChild, chooser(G_LENGTH, K_LENGTH, lengths, s.length, 0),
                CHILD_Label, label(K_LENGTH, T_LENGTH),
                LAYOUT_AddChild, chooser(G_STOP_KEY, K_STOP_KEY, stop_keys, s.stop_key,
                                         (ULONG)text(T_HELP_STOP_KEY)),
                CHILD_Label, label(K_STOP_KEY, T_STOP_KEY),
                LAYOUT_AddChild, gadget[G_VIDEO] = CheckBoxObject,
                    GADGET(G_VIDEO),
                    GA_ActivateKey, keys[K_VIDEO],
                    GA_Text, text(T_VIDEO_HINT),
                    GA_HintInfo, text(T_HELP_VIDEO),
                    GA_Selected, s.video,
                    CHECKBOX_TextPlace, PLACETEXT_RIGHT,
                End,
                CHILD_Label, label(K_VIDEO, T_VIDEO),
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, VLayoutObject,
                /* Without a title, only so that the edges line up with the groups above. */
                LAYOUT_BevelStyle, BVS_GROUP,
                LAYOUT_SpaceOuter, TRUE,
                LAYOUT_AddChild, HLayoutObject,
                    LAYOUT_InnerSpacing, 0,
                    LAYOUT_AddChild, status = TextEditorObject,
                        GA_TabCycle, TRUE,              /* to scroll a long message */
                        GA_ReadOnly, TRUE,
                        GA_TEXTEDITOR_VertScroller, scroller,
                    End,
                    LAYOUT_AddChild, scroller,
                    CHILD_WeightedWidth, 0,
                End,
                CHILD_MinHeight, visible * font + 8,
                CHILD_WeightedHeight, 0,
                LAYOUT_AddChild, row = HLayoutObject,
                    /* The bar takes the place of the button, so nothing else moves. */
                    LAYOUT_AddChild, slot = NewObject(NULL, "page.gadget",
                        PAGE_Add, button(G_RECORD, T_RECORD, T_RECORD),
                        PAGE_Add, gauge = FuelGaugeObject,
                            FUELGAUGE_Percent, FALSE,
                            FUELGAUGE_Justification, FGJ_CENTER,
                            FUELGAUGE_Ticks, 0,
                            FUELGAUGE_TickSize, 0,
                        End,
                    End,
                    CHILD_WeightedWidth, 200,
                    LAYOUT_AddChild, button(G_STOP, T_STOP, T_HELP_STOP),
                End,
                CHILD_WeightedHeight, 0,
                LAYOUT_AddChild, HLayoutObject,
                    LAYOUT_EvenSize, TRUE,
                    LAYOUT_AddChild, button(G_PLAY, T_PLAY, T_HELP_PLAY),
                    LAYOUT_AddChild, button(G_OPEN, T_OPEN_DRAWER, T_HELP_OPEN),
                End,
                CHILD_WeightedHeight, 0,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!win) {
        if (icon)
            FreeDiskObject(icon);       /* else it belongs to the window */
        return FALSE;
    }
    for (i = 0; i < G_MENU_PLAY; i++)
        if (!gadget[i])
            return FALSE;
    return status && gauge && slot && row && drawer_button;
}

BOOL view_open(const char *drawer, const char *const *stop_keys)
{
    /* Not registered means that we run already, and the first one has got the message, or that it
     * does not work: then we go on without. */
    strncpy(program_file, drawer, sizeof(program_file) - 1);
    AddPart((STRPTR)program_file, (CONST_STRPTR)TITLE, sizeof(program_file));
    app = RegisterApplication(TITLE, REGAPP_URLIdentifier, "kaffeine.net", REGAPP_UniqueApplication, TRUE,
                              REGAPP_FileName, program_file, REGAPP_HasIconifyFeature, TRUE,
                              /* with FALSE too it takes the icon away */
                              dock_has_us() ? REGAPP_NoIcon : TAG_IGNORE, TRUE,
                              REGAPP_Description, text(T_DESCRIPTION), TAG_DONE);
    if (app)
        GetApplicationAttrs(app, APPATTR_Port, &app_port, TAG_DONE);
    else if (FindApplication(FINDAPP_Name, TITLE, TAG_DONE))
        return FALSE;

    NewList(&lines);
    return build(drawer, stop_keys) && open_window();
}

void view_close(void)
{
    struct Message *m;

    close_help();
    if (win)
        DisposeObject(win);             /* with its gadgets, the icon and the menu */
    if (lines.lh_Head)
        FreeListBrowserList(&lines);
    if (columns)
        FreeLBColumnInfo(columns);
    if (icon_port) {
        while ((m = GetMsg(icon_port)))
            ReplyMsg(m);
        DeleteMsgPort(icon_port);
    }
    if (app) {
        while (app_port && (m = GetMsg(app_port)))
            ReplyMsg(m);
        UnregisterApplication(app, TAG_DONE);
    }
}
