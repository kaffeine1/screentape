/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* movewin SECONDS ROWS: opens a window called "Say" and moves a bar of this
 * many rows in it, 25 times a second. Stands in for a program to record. */
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

int main(int argc, char **argv)
{
    LONG a[2] = { 0, 0 }, secs, rows, n, y = 0;
    struct RDArgs *rd;
    struct Window *w;

    (void)argv;
    if (!argc || !(rd = ReadArgs((CONST_STRPTR)"SECONDS/A/N,ROWS/A/N", a, NULL)))
        return RETURN_ERROR;
    secs = *(LONG *)a[0];
    rows = *(LONG *)a[1];
    FreeArgs(rd);
    w = OpenWindowTags(NULL, WA_Title, (ULONG)"Say", WA_Left, 40, WA_Top, 60,
                       WA_InnerWidth, 380, WA_InnerHeight, 280, WA_GimmeZeroZero, TRUE,
                       WA_DragBar, TRUE, WA_DepthGadget, TRUE, TAG_DONE);
    if (!w)
        return RETURN_FAIL;
    if (rows > 280)
        rows = 280;
    for (n = 0; n < secs * 25; n++) {
        if (SetSignal(0, 0) & SIGBREAKF_CTRL_C)
            break;
        SetAPen(w->RPort, 1 + (n & 1));
        RectFill(w->RPort, 0, y, 379, y + rows - 1);
        y += rows;
        if (y + rows > 280)
            y = 0;
        Delay(2);
    }
    CloseWindow(w);
    return RETURN_OK;
}
