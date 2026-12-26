/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* amiga/gui/logic.c for test_gui.py: one function a call, the result on stdout. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "logic.h"

/* As if a catalog had every text, with <> around it. */
static const char *marked(enum Text id, const char *english)
{
    static char out[500];

    (void)id;
    snprintf(out, sizeof(out), "<%s>", english);
    return out;
}

int main(int argc, char **argv)
{
    char buf[1024];
    const char *what = argv[1];

    if (atoi(argv[2]))
        translate = marked;
    if (!strcmp(what, "name"))
        title_to_name(buf, argv[3]);
    else if (!strcmp(what, "strip"))
        strip_number(strcpy(buf, argv[3]));
    else if (!strcmp(what, "next"))
        next_base(strcpy(buf, argv[3]), atoi(argv[4]));
    else if (!strcmp(what, "short"))
        strcpy(buf, was_cut_short(argv[3]) ? "yes" : "no");
    else if (!strcmp(what, "suffix"))
        add_suffix(strcpy(buf, argv[3]), (uint32_t)atoi(argv[4]));
    else if (!strcmp(what, "command")) {
        if (!make_command(buf, (uint32_t)atoi(argv[3]), argv[4], (uint32_t)atoi(argv[5]),
                          (uint32_t)atoi(argv[6]), argc > 7 ? argv[7] : NULL, NULL, "Amiga R"))
            return 1;
    } else if (!strcmp(what, "video")) {        /* size recording number */
        if (!video_name(buf, (uint32_t)atoi(argv[3]), argv[4], (uint32_t)atoi(argv[5])))
            return 1;
    } else if (!strcmp(what, "recording")) {    /* size file number */
        if (!recording_name(buf, (uint32_t)atoi(argv[3]), argv[4], (uint32_t)atoi(argv[5])))
            return 1;
    } else if (!strcmp(what, "of")) {           /* file recording */
        strcpy(buf, is_video_of(argv[3], argv[4]) ? "yes" : "no");
    } else if (!strcmp(what, "make")) {         /* size from to */
        if (!make_video_command(buf, (uint32_t)atoi(argv[3]), argv[4], argv[5]))
            return 1;
    } else if (!strcmp(what, "area")) {         /* x1 y1 x2 y2 width height */
        struct Area a;
        int n[6], i, ok;
        for (i = 0; i < 6; i++)
            n[i] = atoi(argv[3 + i]);
        ok = area_between(&a, n[0], n[1], n[2], n[3], n[4], n[5]);
        if (!area_fits(&a, n[4], n[5]) || area_fits(&a, a.left + a.width - 1, n[5])
            || area_fits(&a, n[4], a.top + a.height - 1))
            return 3;
        a.width = 0;                            /* none: fits everywhere */
        if (!area_fits(&a, 1, 1))
            return 3;
        area_between(&a, n[0], n[1], n[2], n[3], n[4], n[5]);
        if (!ok)
            return 1;
        make_command(buf, sizeof(buf), "RAM:a", 5, 20, NULL, &a, "Amiga Esc");
    } else if (!strcmp(what, "report"))
        make_report(buf, (uint32_t)atoi(argv[3]), argv[4]);
    else if (!strcmp(what, "result")) {
        uint8_t head[32], tail[32];
        struct Result r;
        FILE *f = fopen(argv[3], "rb");
        if (!f || fread(head, 1, 32, f) != 32 || fseek(f, -32, SEEK_END) || fread(tail, 1, 32, f) != 32
            || !read_result(&r, head, tail))
            return 1;
        snprintf(buf, sizeof(buf), "%u %u %u %u %u", r.seconds, r.frames, r.frames_lost, r.blocks, r.blocks_lost);
    } else
        return 2;
    fputs(buf, stdout);
    return 0;
}
