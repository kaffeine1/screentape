/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The parts of the GUI that need no Amiga, so that the tests can run them. */
#ifndef LOGIC_H
#define LOGIC_H

#include <stdint.h>

/* Every text has a number; made from catalogs/ScreenTape.cd. Those from FIRST_MESSAGE on are what
 * our other programs say. */
#include "texts.h"

/* Gives the text in the user's language, or the English one. NULL: English. */
extern const char *(*translate)(enum Text id, const char *english);
const char *text_in_english(enum Text id);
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
/* The nth place where the recording of a video can be, the other way round: beside Say-01-2.mp4 it is
 * Say-01-2.dat or Say-01.dat. Any other file is itself a recording. 0: there is no nth place. */
int recording_name(char *out, uint32_t size, const char *file, uint32_t n);
/* 1: video_name() makes this file name from the recording. For names that it had to cut. */
int is_video_of(const char *file, const char *recording);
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
 * and without an area too it is the whole screen. The title is taken literally, but any number
 * matches where it has one: players and disks change theirs all the time. Returns 0 if there is
 * not enough room. */
int make_command(char *out, uint32_t size, const char *file, uint32_t secs, uint32_t fps,
                 const char *title, const struct Area *area, const char *hotkey);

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
