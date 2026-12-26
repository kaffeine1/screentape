/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The window of the player with MUI, see ../pview.h. */
#include <libraries/iffparse.h>
#include <libraries/mui.h>
#include <proto/alib.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <string.h>
#include "app.h"
#include "pview.h"
#include "system.h"

/* From the gadgets to the picture. */
#define METHOD_NOTE (TAG_USER | 0x53540001UL)
#define METHOD_SHOW (TAG_USER | 0x53540002UL)    /* MUI_Redraw() is only allowed in a method */
struct NoteMessage { ULONG MethodID; ULONG note, value; };

ULONG pview_signal;             /* always 0: the window belongs to the application */

static struct MUI_CustomClass *class;
static Object *win, *picture, *slider, *clock_text;
static WORD picture_width, picture_height;

static ULONG dispatcher(IN_REGISTER(struct IClass *, cl, "a0"), IN_REGISTER(Object *, o, "a2"),
                        IN_REGISTER(Msg, msg, "a1"))
{
    ULONG result;

    switch (msg->MethodID) {
    case MUIM_AskMinMax: {
        struct MUI_MinMax *m;
        WORD w = picture_width, h = picture_height;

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
            player_draw(_rp(o), _mleft(o), _mtop(o),
                        (((struct MUIP_Draw *)msg)->flags & MADF_DRAWOBJECT) != 0);
        return result;
    case MUIM_Setup:                    /* it may be another screen after the window was hidden */
        result = DoSuperMethodA(cl, o, msg);
        player_on_screen(result ? _screen(o) : NULL);
        return result;
    case METHOD_SHOW:
        MUI_Redraw(o, MADF_DRAWUPDATE);
        return 0;
    case METHOD_NOTE:
        player_note((enum Note)((struct NoteMessage *)msg)->note, ((struct NoteMessage *)msg)->value);
        return 0;
    }
    return DoSuperMethodA(cl, o, msg);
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

BOOL pview_create(const char *title, ULONG width, ULONG height, ULONG steps)
{
    Object *play, *pause, *stop;

    picture_width = width;
    picture_height = height;
    if (!(class = MUI_CreateCustomClass(NULL, (CONST_STRPTR)MUIC_Area, NULL, 0, (APTR)dispatcher)))
        return FALSE;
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
                    MUIA_Numeric_Max, steps,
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
    DoMethod(app, OM_ADDMEMBER, (ULONG)win);
    return TRUE;
}

BOOL pview_open(void)
{
    set(win, MUIA_Window_Open, TRUE);
    return pview_visible();
}

void pview_close(void)
{
    if (win) {
        set(win, MUIA_Window_Open, FALSE);
        DoMethod(app, OM_REMMEMBER, (ULONG)win);
        MUI_DisposeObject(win);
        win = NULL;
    }
    if (class)
        MUI_DeleteCustomClass(class);
    class = NULL;
}

BOOL pview_visible(void)
{
    ULONG v = 0;                        /* GetAttr() always writes 4 bytes: a BOOL is too small */

    GetAttr(MUIA_Window_Open, win, &v);
    return v != 0;
}

/* view_event() has done it already. */
void pview_poll(void)
{
}

void pview_show(void)
{
    DoMethod(picture, METHOD_SHOW);
}

void pview_slider(ULONG value)
{
    nnset(slider, MUIA_Numeric_Value, value);
}

void pview_time(const char *s)
{
    static char copies[2][40];          /* MUI does not look again at the same address */
    static int which;

    which ^= 1;
    strcpy(copies[which], s);
    set(clock_text, MUIA_Text_Contents, (ULONG)copies[which]);
}
