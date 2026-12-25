/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The parts of the GUI that need no Amiga, so that the tests can run them. */
#ifndef LOGIC_H
#define LOGIC_H

#include <stdint.h>

enum { ENGLISH, ITALIAN, LANGUAGES };

enum Text {
    T_WHAT, T_HOW, T_SCREEN, T_AREA, T_DRAW, T_DRAWER, T_CHOOSE_DRAWER, T_NAME, T_QUALITY, T_LENGTH,
    T_LIGHT, T_SMOOTH, T_BEST,
    T_UNTIL_STOP, T_10_SEC, T_30_SEC, T_1_MIN, T_5_MIN, T_30_MIN,
    T_RECORD, T_STOP, T_CHOOSE, T_GONE, T_DRAG, T_READY, T_RECORDING, T_STOPPING,
    T_SAVED, T_FACTS, T_WITH_SOUND, T_NO_SOUND, T_NOTHING_LOST, T_LOST, T_SLOW,
    T_FAILED, T_CUT_SHORT, T_CLOSE_REQUESTER, T_NO_ENGINE, T_NO_DRAWER, T_NO_NAME, T_WINDOW_GONE, T_NO_START,
    T_EXISTS, T_EXISTS_BUTTONS, T_QUIT_NOW, T_QUIT_BUTTONS,
    T_MENU_PROJECT, T_MENU_ABOUT, T_MENU_ABOUT_MUI, T_MENU_QUIT,
    T_MENU_SETTINGS, T_MENU_MUI, T_ABOUT, T_DESCRIPTION, T_SCREEN_NAME, T_AREA_NAME, T_NO_MUI,
    T_VIDEO, T_VIDEO_HINT, T_MENU_VIDEO, T_CHOOSE_RECORDING, T_MAKING, T_MAKING_SEC, T_MAKING_MIN,
    T_VIDEO_STOPPING, T_VIDEO_READY, T_VIDEO_FAILED, T_VIDEO_STOPPED, T_NO_VIDEO_MAKER, T_QUIT_VIDEO,
    T_MAKING_TITLE, T_BESIDE, T_KEYS,
    T_HELP_DRAW, T_HELP_DRAWER, T_HELP_QUALITY, T_HELP_VIDEO, T_HELP_STOP,
    TEXTS
};

extern int language;
const char *text(enum Text id);

#define NAME_MAX_LEN 20         /* with -01.dat it fits into the 30 of old filesystems */

/* A file name made of a window title. "" if no character can be used. */
void title_to_name(char *out, const char *title);
/* "Say-01" -> "Say": the name without the number that was added to it. */
void strip_number(char *name);
/* What the next proposed name starts with, from the name just used: without .dat and, unless
 * the user typed the name, without the number. */
void next_base(char *name, int typed);
/* Adds .dat unless it is there. size is the room in name. */
void add_suffix(char *name, uint32_t size);

/* The nth name to try for the video of a recording: Say-01.mp4, Say-01-2.mp4... beside it.
 * Returns 0 if there is not enough room. */
int video_name(char *out, uint32_t size, const char *recording, uint32_t n);
/* The arguments of screentape-mp4, with a line feed at the end. 0: not enough room. */
int make_video_command(char *out, uint32_t size, const char *from, const char *to);

/* A part of the screen; width 0: none. */
struct Area {
    int16_t left, top, width, height;
};
#define AREA_MIN  16            /* less in both directions is a click, not a drag */
#define AREA_THIN 4             /* less in one direction is only a line */
/* Between two corners in any order, both included, cut at the edges of the screen. Returns 0
 * if it is too small to be recorded. */
int area_between(struct Area *a, int x1, int y1, int x2, int y2, int width, int height);
/* Always true for none. */
int area_fits(const struct Area *a, int width, int height);

/* The arguments of screentape-rec, with a line feed at the end. title is NULL for the area,
 * and without an area too it is the whole screen. The title is taken literally, but any number matches where it has one: players and
 * disks change theirs all the time. Returns 0 if there is not enough room. */
int make_command(char *out, uint32_t size, const char *file, uint32_t secs, uint32_t fps,
                 const char *title, const struct Area *area);

struct Result {
    uint32_t seconds, frames, frames_lost, blocks, blocks_lost;
};
/* From the first and the last 32 bytes of a recording. 0 if it is not complete. */
int read_result(struct Result *r, const uint8_t head[32], const uint8_t tail[32]);

/* screentape-rec had to end early (disk full), but the file can be used. */
int was_cut_short(const char *printed);

/* What screentape-rec or screentape-mp4 printed, translated, without the lines that say nothing new. */
void make_report(char *out, uint32_t size, const char *printed);

#endif
