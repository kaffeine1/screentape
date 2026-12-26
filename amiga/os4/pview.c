/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The window of the player with ReAction, see gui/pview.h. It has a port of its own.
 *
 * The hooks and the image class can run in the task of input.device: they do not draw the film and call
 * nothing of the player, they only leave a sign and wake us. */
#include <classes/window.h>
#include <devices/inputevent.h>
#include <gadgets/button.h>
#include <gadgets/layout.h>
#include <gadgets/slider.h>
#include <gadgets/space.h>
#include <images/bevel.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <libraries/keymap.h>
#include <proto/button.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/layout.h>
#include <proto/slider.h>
#include <proto/space.h>
#include <proto/window.h>
#include <string.h>
#include "app.h"
#include "pview.h"
#include "view.h"

#define SHAPE 14                /* pixels: the pictures on the buttons */

/* From O_ROOT on they belong to the window, once everything is put together. The numbers are also the
 * IDs of the gadgets. */
enum { O_PLAY_SHAPE, O_PAUSE_SHAPE, O_STOP_SHAPE, O_WINDOW, O_ROOT, O_ROW, O_PICTURE, O_PLAY, O_PAUSE,
       O_STOP, O_SLIDER, O_CLOCK, OBJECTS };

ULONG pview_signal;

static Object *object[OBJECTS];
static int ours;                /* so many of them we must free */
static Class *shape_class;
static struct Window *window;   /* NULL: not open */
static struct Task *me;
static WORD picture_width, picture_height;
static ULONG last_step;         /* of the slider */
static ULONG level;             /* of the slider, as the player knows it */
static volatile ULONG rendered; /* so often the system has drawn the place of the picture */
static ULONG drawn;             /* `rendered` when the whole picture was drawn */
static BOOL slider_late, time_late;     /* not shown yet: it was no moment for that, see view_calm() */
static ULONG late_level;
static char times[2][40];       /* the button only keeps the address, and may be drawing the other one */
static int time_now;

/* ---- what the system calls ---- */

/* No class has the pictures of a tape deck. IA_Data says which one it is. */
static ULONG shape_dispatcher(Class *cl, Object *o, Msg msg)
{
    struct impDraw *d = (struct impDraw *)msg;
    struct Image *im = (struct Image *)o;
    WORD x, y, i;

    if (msg->MethodID == IM_DOMAINFRAME) {      /* imageclass does not answer it */
        struct impDomainFrame *f = (struct impDomainFrame *)msg;

        f->imp_Domain.Width = f->imp_Domain.Height = SHAPE;
        return 1;
    }
    if (msg->MethodID != IM_DRAW && msg->MethodID != IM_DRAWFRAME)
        return IDoSuperMethodA(cl, o, msg);
    x = im->LeftEdge + d->imp_Offset.X;
    y = im->TopEdge + d->imp_Offset.Y;
    if (msg->MethodID == IM_DRAWFRAME) {
        x += (d->imp_Dimensions.Width - SHAPE) / 2;
        y += (d->imp_Dimensions.Height - SHAPE) / 2;
    }
    SetAPen(d->imp_RPort, !d->imp_DrInfo ? 1 : d->imp_DrInfo->dri_Pens[
            d->imp_State == IDS_SELECTED ? FILLTEXTPEN : TEXTPEN]);
    switch ((ULONG)im->ImageData) {
    case O_PLAY_SHAPE:
        x += SHAPE / 4;
        for (i = 0; i < SHAPE / 2; i++)
            RectFill(d->imp_RPort, x + i, y + i, x + i, y + SHAPE - 1 - i);
        break;
    case O_PAUSE_SHAPE:
        RectFill(d->imp_RPort, x + 1, y, x + SHAPE / 2 - 2, y + SHAPE - 1);
        RectFill(d->imp_RPort, x + SHAPE / 2 + 1, y, x + SHAPE - 2, y + SHAPE - 1);
        break;
    default:
        RectFill(d->imp_RPort, x, y, x + SHAPE - 1, y + SHAPE - 1);
    }
    return 1;
}

static ULONG picture_rendered(struct Hook *hook, APTR o, APTR msg)
{
    (void)hook;
    (void)o;
    (void)msg;
    rendered++;
    Signal(me, pview_signal);
    return 0;
}

static ULONG slider_moved(struct Hook *hook, APTR o, APTR msg)
{
    (void)hook;
    (void)o;
    (void)msg;
    Signal(me, pview_signal);
    return 0;
}

static struct Hook picture_hook = { .h_Entry = (HOOKFUNC)picture_rendered };
static struct Hook slider_hook = { .h_Entry = (HOOKFUNC)slider_moved };

/* ---- the picture and the slider ---- */

static void draw(void)
{
    struct IBox box = { 0, 0, 0, 0 };
    ULONG now = rendered;
    WORD x, y;

    if (!window)
        return;
    GetAttr(SPACE_RenderBox, object[O_PICTURE], (ULONG *)&box);
    x = box.Left + (box.Width - picture_width) / 2;
    y = box.Top + (box.Height - picture_height) / 2;
    /* The layer keeps us inside the window, but not off its border. When the user has just made it
     * smaller the box is still the old one. The lock keeps the size until we are done. */
    LockLayerRom(window->WLayer);
    if (x >= window->BorderLeft && x + picture_width <= window->Width - window->BorderRight
        && y >= window->BorderTop && y + picture_height <= window->Height - window->BorderBottom) {
        player_draw(window->RPort, x, y, now != drawn);
        drawn = now;
    } else
        drawn = now - 1;                /* all of it, later */
    UnlockLayerRom(window->WLayer);
}

static void change(int i, ULONG tag, ULONG value)
{
    RefreshSetGadgetAttrs((struct Gadget *)object[i], window, NULL, tag, value, TAG_DONE);
}

static ULONG slider_level(void)
{
    ULONG v = level;

    GetAttr(SLIDER_Level, object[O_SLIDER], &v);
    return v;
}

/* Another level than the one we know comes from the user. */
static void take_slider(void)
{
    ULONG v = slider_level();

    if (v != level) {
        level = v;
        player_note(NOTE_SLIDER, v);
    }
}

/* ---- the window ---- */

static BOOL open_window(void)
{
    struct Screen *screen = view_screen();

    if (!screen)
        return FALSE;
    SetAttrs(object[O_WINDOW], WA_PubScreen, screen, TAG_DONE);
    window = (struct Window *)IDoMethod(object[O_WINDOW], WM_OPEN, NULL);
    if (!window)
        return FALSE;
    player_on_screen(window->WScreen);
    GetAttr(WINDOW_SigMask, object[O_WINDOW], &pview_signal);
    drawn = rendered - 1;
    return TRUE;
}

static void close_window(void)
{
    if (window)
        IDoMethod(object[O_WINDOW], WM_CLOSE, NULL);
    window = NULL;
    pview_signal = 0;
}

static Object *shape(ULONG which)
{
    return NewObject(shape_class, NULL, IA_Width, SHAPE, IA_Height, SHAPE, IA_Data, which, TAG_DONE);
}

static Object *button(ULONG id, Object *image)
{
    return NewObject(BUTTON_GetClass(), NULL, GA_ID, id, GA_RelVerify, TRUE, GA_Image, image, TAG_DONE);
}

BOOL pview_create(const char *title, ULONG width, ULONG height, ULONG steps)
{
    Object **o = object;
    int i;

    picture_width = width;
    picture_height = height;
    last_step = steps;
    level = 0;
    slider_late = time_late = FALSE;
    me = FindTask(NULL);
    if (!(shape_class = MakeClass(NULL, "imageclass", NULL, 0, 0)))
        return FALSE;
    shape_class->cl_Dispatcher.h_Entry = (HOOKFUNC)shape_dispatcher;

    /* First every object alone, then together: so it is always clear who frees them. */
    for (i = O_PLAY_SHAPE; i <= O_STOP_SHAPE; i++)
        o[i] = shape(i);
    o[O_PLAY] = button(O_PLAY, o[O_PLAY_SHAPE]);
    o[O_PAUSE] = button(O_PAUSE, o[O_PAUSE_SHAPE]);
    o[O_STOP] = button(O_STOP, o[O_STOP_SHAPE]);
    o[O_PICTURE] = NewObject(SPACE_GetClass(), NULL,
        SPACE_MinWidth, width,
        SPACE_MinHeight, height,
        SPACE_BevelStyle, BVS_DISPLAY,
        SPACE_DomainBevel, TRUE,
        SPACE_Transparent, TRUE,
        SPACE_RenderHook, &picture_hook,
        TAG_DONE);
    o[O_SLIDER] = NewObject(SLIDER_GetClass(), NULL,
        GA_ID, O_SLIDER,
        GA_RelVerify, TRUE,
        SLIDER_Orientation, SORIENT_HORIZ,
        SLIDER_Min, 0,
        SLIDER_Max, steps,
        SLIDER_KnobDelta, steps / 10 + 1,
        SLIDER_DispHook, &slider_hook,
        TAG_DONE);
    o[O_CLOCK] = NewObject(BUTTON_GetClass(), NULL,
        GA_ReadOnly, TRUE,
        BUTTON_DomainString, "000:00 / 000:00",
        BUTTON_Justification, BCJ_RIGHT,
        BUTTON_BevelStyle, BVS_NONE,
        BUTTON_Transparent, TRUE,
        TAG_DONE);
    o[O_ROW] = NewObject(LAYOUT_GetClass(), NULL,
        LAYOUT_VertAlignment, LALIGN_CENTER,
        TAG_DONE);
    o[O_ROOT] = NewObject(LAYOUT_GetClass(), NULL,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_HorizAlignment, LALIGN_CENTER,
        LAYOUT_SpaceOuter, TRUE,
        LAYOUT_DeferLayout, TRUE,
        TAG_DONE);
    o[O_WINDOW] = NewObject(WINDOW_GetClass(), NULL,
        WA_Title, title,
        WA_Activate, TRUE,
        WA_CloseGadget, TRUE,
        WA_DepthGadget, TRUE,
        WA_DragBar, TRUE,
        WA_SizeGadget, TRUE,
        WA_SizeBBottom, TRUE,
        WA_SmartRefresh, TRUE,          /* LAYOUT_DeferLayout needs it */
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_IDCMPUPDATE | IDCMP_RAWKEY
                  | IDCMP_NEWSIZE | IDCMP_REFRESHWINDOW,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_LockHeight, TRUE,        /* the picture stays as it is, the window may be wider */
        TAG_DONE);
    ours = OBJECTS;
    for (i = 0; i < OBJECTS; i++)
        if (!o[i]) {
            pview_close();
            return FALSE;
        }

    SetAttrs(o[O_ROW],
        LAYOUT_AddChild, o[O_PLAY], CHILD_WeightedWidth, 0,
        LAYOUT_AddChild, o[O_PAUSE], CHILD_WeightedWidth, 0,
        LAYOUT_AddChild, o[O_STOP], CHILD_WeightedWidth, 0,
        LAYOUT_AddChild, o[O_SLIDER], CHILD_MinWidth, 80,
        LAYOUT_AddChild, o[O_CLOCK], CHILD_WeightedWidth, 0,
        TAG_DONE);
    SetAttrs(o[O_ROOT],
        LAYOUT_AddChild, o[O_PICTURE], CHILD_WeightedWidth, 0, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, o[O_ROW], CHILD_WeightedHeight, 0,
        TAG_DONE);
    SetAttrs(o[O_WINDOW], WINDOW_Layout, o[O_ROOT], TAG_DONE);
    ours = O_ROOT;
    return TRUE;
}

BOOL pview_open(void)
{
    return open_window();
}

void pview_close(void)
{
    close_window();
    while (ours > 0)                    /* backwards: a picture after its button */
        if (object[--ours])
            DisposeObject(object[ours]);
    memset(object, 0, sizeof(object));
    if (shape_class)
        FreeClass(shape_class);
    shape_class = NULL;
}

BOOL pview_visible(void)
{
    return window != NULL;
}

/* The slider is not made active: then it would get the space bar and ESC, and we would not. */
static void key(ULONG code)
{
    struct InputEvent *event = NULL;

    switch (code) {
    case RAWKEY_SPACE:
        GetAttr(WINDOW_InputEvent, object[O_WINDOW], (ULONG *)&event);
        if (!event || !(event->ie_Qualifier & IEQUALIFIER_REPEAT))
            player_note(NOTE_TOGGLE, 0);
        break;
    case RAWKEY_ESC:
        player_note(NOTE_CLOSE, 0);
        break;
    case RAWKEY_HELP:
        show_help(PAGE_PLAYER);
        break;
    case RAWKEY_CRSRLEFT:
        if (level > 0)
            change(O_SLIDER, SLIDER_Level, level - 1);
        take_slider();
        break;
    case RAWKEY_CRSRRIGHT:
        if (level < last_step)
            change(O_SLIDER, SLIDER_Level, level + 1);
        take_slider();
        break;
    }
}

static void pressed(ULONG id)
{
    switch (id) {
    case O_PLAY:
        player_note(NOTE_PLAY, 0);
        break;
    case O_PAUSE:
        player_note(NOTE_PAUSE, 0);
        break;
    case O_STOP:
        player_note(NOTE_STOP, 0);
        break;
    case O_SLIDER:
        take_slider();
        break;
    }
}

void pview_poll(void)
{
    ULONG result;
    WORD code;

    if (view_hidden()) {
        close_window();
        return;
    }
    if (!window && !open_window())      /* it was hidden */
        return;
    take_slider();                      /* also while the user still moves it */
    while ((result = IDoMethod(object[O_WINDOW], WM_HANDLEINPUT, &code)) != WMHI_LASTMSG)
        switch (result & WMHI_CLASSMASK) {
        case WMHI_CLOSEWINDOW:
            player_note(NOTE_CLOSE, 0);
            break;
        case WMHI_GADGETUP:
            pressed(result & WMHI_GADGETMASK);
            break;
        case WMHI_RAWKEY:
            key(result & WMHI_KEYMASK);
            break;
        }
    if (rendered != drawn)
        draw();
}

void pview_show(void)
{
    draw();
}

/* Not while the user has a hand on it. The system does not promise that the flag is right at every
 * moment: at the worst the knob moves once too often, or a moment later. */
void pview_slider(ULONG value)
{
    if (value == level || slider_level() != level
        || (window && (((struct Gadget *)object[O_ROOT])->Activation & GACT_ACTIVEGADGET))) {
        slider_late = FALSE;
        return;
    }
    late_level = value;
    if ((slider_late = window && !view_calm()))
        return;
    change(O_SLIDER, SLIDER_Level, value);
    level = slider_level();             /* asked, or a rounded one would look like the user's */
}

void pview_time(const char *s)
{
    if (!time_late)                     /* else the button does not have the last one yet */
        time_now ^= 1;
    strcpy(times[time_now], s);
    if (!(time_late = window && !view_calm()))
        change(O_CLOCK, GA_Text, (ULONG)times[time_now]);
}

void pview_late(void)
{
    if (!window)
        return;
    if (slider_late)
        pview_slider(late_level);
    if (time_late && view_calm()) {
        time_late = FALSE;
        change(O_CLOCK, GA_Text, (ULONG)times[time_now]);
    }
}
