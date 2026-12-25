/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* walkwin: opens a window called "Walk", moves it in steps over all four edges
 * of the screen's middle, makes it smaller, then closes it. For recording a
 * moving window; every step shows its number as a bar. */
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

int main(void)
{
    LONG n;
    struct Window *w = OpenWindowTags(NULL, WA_Title, (ULONG)"Walk", WA_Left, 100, WA_Top, 100,
                                      WA_Width, 240, WA_Height, 160, WA_DragBar, TRUE,
                                      WA_SizeGadget, TRUE, WA_MinWidth, 80, WA_MinHeight, 60,
                                      TAG_DONE);
    if (!w)
        return RETURN_FAIL;
    Delay(50);
    for (n = 1; n <= 10; n++) {
        SetAPen(w->RPort, 2);
        RectFill(w->RPort, 20, 40, 20 + n * 15, 60);
        MoveWindow(w, 40, 20);
        Delay(15);
    }
    SizeWindow(w, -100, -60);
    Delay(50);
    CloseWindow(w);
    return RETURN_OK;
}
