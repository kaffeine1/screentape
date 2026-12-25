/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Writes an MP4 file: the pictures and the sound as they come, and at the end where they are. */
#ifndef CONTAINER_H
#define CONTAINER_H

#include "recording.h"

#define VIDEO_RATE 90000        /* ticks a second for the times of the pictures */

struct List {
    uint32_t *v, count, room;
};

struct Track {
    struct List sizes;          /* bytes of every sample */
    struct List times;          /* of the pictures */
    struct List keys;           /* numbers of the key pictures, from 1 */
    struct List chunk_at, chunk_count;  /* samples that follow each other in the file */
    uint32_t length;            /* pictures: ticks; sound: samples without the delay */
    uint32_t rate, channels;    /* sound; pictures: rate only */
    uint32_t width, height;     /* pictures */
    uint8_t  sps[64], pps[64];
    uint32_t sps_size, pps_size;
};

struct Container {
    struct File *file;
    uint32_t at;                /* bytes written, with those that wait in buf */
    uint8_t *buf;
    uint32_t fill;
    struct Track *last;         /* of the last sample */
    struct Track video, audio;
};

enum Error container_open(struct Container *c, const char *name);
/* One picture as it comes from h264_encode(). time in ticks of VIDEO_RATE, growing. */
enum Error container_picture(struct Container *c, const uint8_t *data, uint32_t size, uint32_t time, int key);
enum Error container_sound(struct Container *c, const uint8_t *data, uint32_t size);
/* Without sound audio.channels is 0. */
enum Error container_finish(struct Container *c);
void container_close(struct Container *c);      /* also after an error */

#endif
