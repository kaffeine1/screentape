/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* colscreen DEPTH SECONDS: opens the public screen "colscreen" in the first
 * graphics card mode with this depth, at least 640 pixels wide, and draws eight
 * bars of known colours. Record it with PUBSCREEN colscreen, then check the file
 * with tests/amiga/check_colours.py. DEPTH 0 lists the modes. */
#include <graphics/displayinfo.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <stdlib.h>

static const ULONG bars[8] = {
    0x000000, 0xffffff, 0xff0000, 0x00ff00, 0x0000ff, 0xc87828, 0x3c5a78, 0x808080
};

int main(int argc, char **argv)
{
    LONG depth = argc > 1 ? atoi(argv[1]) : 0, secs = argc > 2 ? atoi(argv[2]) : 5, i, w;
    ULONG id = INVALID_ID, best = INVALID_ID;
    struct DimensionInfo d;
    struct Screen *s;

    while ((id = NextDisplayInfo(id)) != (ULONG)INVALID_ID) {
        if (id < 0x00100000 || !GetDisplayInfoData(NULL, (UBYTE *)&d, sizeof(d), DTAG_DIMS, id))
            continue;                   /* below: the modes of the chipset */
        w = d.Nominal.MaxX + 1;
        if (!depth)
            Printf((CONST_STRPTR)"%08lx depth %ld, %ldx%ld\n", id, (LONG)d.MaxDepth, w,
                   (LONG)d.Nominal.MaxY + 1);
        else if (d.MaxDepth == depth && w >= 640 && best == (ULONG)INVALID_ID)
            best = id;
    }
    if (!depth)
        return RETURN_OK;
    if (best == (ULONG)INVALID_ID) {
        Printf((CONST_STRPTR)"no mode with depth %ld\n", depth);
        return RETURN_WARN;
    }
    s = OpenScreenTags(NULL, SA_DisplayID, best, SA_Depth, depth, SA_PubName, (ULONG)"colscreen",
                       SA_Title, (ULONG)"colscreen", SA_ShowTitle, FALSE, SA_Quiet, TRUE,
                       SA_SharePens, TRUE, SA_Type, PUBLICSCREEN, TAG_DONE);
    if (!s)
        return RETURN_FAIL;
    w = s->Width / 8;
    for (i = 0; i < 8; i++) {
        ULONG c = bars[i];
        LONG pen = ObtainBestPen(s->ViewPort.ColorMap, (c >> 16) * 0x01010101,
                                 (c >> 8 & 255) * 0x01010101, (c & 255) * 0x01010101,
                                 OBP_Precision, PRECISION_EXACT, TAG_DONE);
        SetAPen(&s->RastPort, pen);
        RectFill(&s->RastPort, i * w, 0, i * w + w - 1, s->Height - 1);
    }
    PubScreenStatus(s, 0);
    Printf((CONST_STRPTR)"mode %08lx, %ldx%ld, depth %ld\n", best, (LONG)s->Width, (LONG)s->Height,
           depth);
    Delay(secs * 50);
    while (!CloseScreen(s))             /* screentape-rec still has it */
        Delay(10);
    return RETURN_OK;
}
