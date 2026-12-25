/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "container.h"
#include "encoders.h"
#include "mix.h"
#include "movie.h"

#define LONGEST     43200.0     /* seconds; more is a damaged file: ScreenTape stops after an hour */
#define MACROBLOCKS 36864       /* the most that H.264 allows (level 5.1) */
#define LONGEST_SIDE 512        /* macroblocks: minih264 keeps positions in 16 bits */
#define KEY_EVERY   (30 * VIDEO_RATE)   /* a key picture of a whole screen takes seconds */
#define SETTLED     8           /* after so many silent frames AAC gives the same one again and again */
#define SOON        (VIDEO_RATE / 10)
#define AHEAD       (VIDEO_RATE / 2)    /* the sound is written so much before the pictures */
#define UNKNOWN     0xFFFFFFFFUL

struct Movie {
    struct Recording r;
    struct Mixer m;
    struct Reader v;
    struct Picture p;
    struct H264 *h;
    struct Aac *a;
    struct Container c;
    uint32_t length;            /* ticks of VIDEO_RATE */
    uint32_t last, last_key;    /* time of the last picture, and of the last key picture */
    uint32_t sounds, sounds_done;       /* frames of AAC */
    uint32_t start, sound_time;         /* milliseconds */
    uint32_t first;             /* what the first picture took: far more than the others */
    uint32_t percent;
    uint32_t silent, size;      /* frames of silence until now; of the last AAC frame */
    int16_t pcm[AAC_FRAME * 2];
    uint8_t aac[AAC_MAX];
};

const char *movie_error(enum Error e)
{
    switch (e) {
    case OK:              return NULL;
    case E_FILE:          return "cannot read or write";
    case E_MEMORY:        return "not enough memory";
    case E_NOT_RECORDING: return "this is not a recording of ScreenTape";
    case E_VERSION:       return "this recording needs a newer version of ScreenTape";
    case E_DAMAGED:       return "the recording is damaged";
    case E_NO_PICTURES:   return "there are no pictures in the recording";
    case E_STOPPED:       return "stopped, no video has been made";
    case E_TOO_BIG:       return "the video would be larger than 2 GB";
    case E_SIZE:          return "the pictures are too large for a video";
    case E_SAME:          return "the video needs another name than the recording";
    case E_ENCODER:       break;
    }
    return "the pictures or the sound cannot be encoded";
}

/* From what the pictures after the first one and the sound have taken so far. */
static void tell(struct Movie *w)
{
    uint32_t spent = milliseconds() - w->start, done = w->r.updates - w->v.left, percent;
    double left = 0;

    if (done > 1)
        left += (double)(spent - w->sound_time - w->first) / (done - 1) * w->v.left;
    else if (w->v.left)
        return;
    if (w->sounds_done)
        left += (double)w->sound_time / w->sounds_done * (w->sounds - w->sounds_done);
    percent = spent + left > 0 ? (uint32_t)(spent * 100.0 / (spent + left)) : 0;
    if (percent > w->percent)           /* the guess can change, but nobody wants to see it go back */
        w->percent = percent;
    progress(w->percent, spent < 1000 ? UNKNOWN : (uint32_t)(left / 1000));
}

static int is_silent(const int16_t *pcm, uint32_t n)
{
    while (n && !*pcm) {
        pcm++;
        n--;
    }
    return !n;
}

/* The sound up to this time. */
static enum Error write_sound(struct Movie *w, uint32_t time)
{
    double until = (double)time / VIDEO_RATE * w->m.rate;
    uint32_t begin = milliseconds();
    enum Error e;

    while (w->sounds_done < w->sounds && (double)w->sounds_done * AAC_FRAME < until) {
        if (stopped())
            return E_STOPPED;
        if ((e = mixer_read(&w->m, w->pcm, AAC_FRAME)))
            return e;
        w->silent = is_silent(w->pcm, AAC_FRAME * w->m.channels) ? w->silent + 1 : 0;
        if (w->silent <= SETTLED && !(w->size = aac_encode(w->a, w->pcm, w->aac)))
            return E_ENCODER;
        if ((e = container_sound(&w->c, w->aac, w->size)))
            return e;
        if (!(++w->sounds_done & 63)) {
            uint32_t now = milliseconds();

            w->sound_time += now - begin;
            begin = now;
            tell(w);
        }
    }
    w->sound_time += milliseconds() - begin;
    return OK;
}

/* What h has taken becomes a picture of the video. */
static enum Error write_picture(struct Movie *w, uint32_t time)
{
    const uint8_t *data;
    uint32_t size, count = w->c.video.times.count;
    int key = !count || time - w->last_key >= KEY_EVERY;
    enum Error e;

    if (count && time <= w->last)       /* only in a damaged file */
        time = w->last + 1;
    if (!(size = h264_encode(w->h, key, &data)))
        return E_ENCODER;
    if (!count)
        w->first = milliseconds() - w->start - w->sound_time;
    if ((e = container_picture(&w->c, data, size, time, key)))
        return e;
    w->last = time;
    if (key)
        w->last_key = time;
    if (time >= w->length)
        w->length = time + 1;
    return OK;
}

static enum Error write_all(struct Movie *w)
{
    /* What a picture shows was there already some time before it was taken: half the time between
     * two pictures on average. */
    double step = w->r.frames ? w->r.duration / w->r.frames : 0, x;
    uint32_t tick, time;
    enum Error e;

    if (!w->r.complete && step > 0.05)
        step = 0.05;                    /* pictures without a change are not counted there */
    while (w->v.left) {
        if (stopped())
            return E_STOPPED;
        if ((e = reader_next(&w->v, &w->p, &tick)))
            return e;
        x = ((double)tick / w->r.rate - step / 2) * VIDEO_RATE;
        time = x <= 0 ? 0 : x >= w->length ? w->length : (uint32_t)x;
        if (!w->c.video.times.count) {
            if (time <= SOON)
                time = 0;
            else if ((e = write_picture(w, 0)))         /* black before the first one */
                return e;
        }
        if (!h264_take(w->h, &w->p) && w->c.video.times.count)
            continue;                   /* nothing that can be seen in the video */
        if (w->sounds && (double)w->sounds_done * AAC_FRAME * VIDEO_RATE < (double)time * w->m.rate
            && (e = write_sound(w, time > UNKNOWN - AHEAD ? time : time + AHEAD)))
            return e;
        if ((e = write_picture(w, time)))
            return e;
        tell(w);
    }
    if (!w->c.video.times.count && (e = write_picture(w, 0)))
        return e;
    return write_sound(w, UNKNOWN);
}

static enum Error prepare(struct Movie *w, const char *from)
{
    struct Picture *p = &w->p;
    uint32_t mbs;
    enum Error e;

    if ((e = recording_open(&w->r, from)) || (e = segments_make(&w->m, &w->r)))
        return e;
    if (w->r.duration > LONGEST)
        return E_DAMAGED;
    if (!w->r.updates && !w->r.frames)      /* with frames but no updates it is always black */
        return E_NO_PICTURES;
    w->length = (uint32_t)(w->r.duration * VIDEO_RATE + 0.5);
    p->width = w->r.width;
    p->height = w->r.height;
    p->mb_width = (p->width + 15) >> 4;
    p->mb_height = (p->height + 15) >> 4;
    p->stride = p->mb_width * 16;
    mbs = p->mb_width * p->mb_height;
    if (mbs > MACROBLOCKS || p->mb_width > LONGEST_SIDE || p->mb_height > LONGEST_SIDE)
        return E_SIZE;
    if (!(p->rgb = mem_get(mbs * 768)) || !(p->touched = mem_get(mbs)))
        return E_MEMORY;
    w->c.video.width = (p->width + 1) & ~1UL;
    w->c.video.height = (p->height + 1) & ~1UL;
    if (!(w->h = h264_open(w->c.video.width, w->c.video.height)))
        return E_MEMORY;
    if ((e = mixer_open(&w->m, 0, 0)) || (e = reader_open(&w->v, &w->r)))
        return e;
    if (w->m.channels && w->m.total) {
        if (!(w->a = aac_open(w->m.rate, w->m.channels)))
            return E_MEMORY;
        w->sounds = (w->m.total + AAC_DELAY + AAC_FRAME - 1) / AAC_FRAME;
    }
    return OK;
}

enum Error movie_make(const char *from, const char *to, struct Summary *s)
{
    struct Movie *w;
    uint32_t width, height;
    enum Error e;
    int made = 0;

    memset(s, 0, sizeof(*s));
    if (file_same(from, to))
        return E_SAME;
    if (!(w = mem_get(sizeof(*w))))
        return E_MEMORY;
    progress(0, UNKNOWN);
    if (!(e = prepare(w, from))) {
        width = w->c.video.width;
        height = w->c.video.height;
        e = container_open(&w->c, to);
        made = w->c.file != NULL;
        w->c.video.width = width;
        w->c.video.height = height;
        w->start = milliseconds();
        if (!e)
            e = write_all(w);
        if (!e) {
            w->c.video.length = w->length;
            if (w->sounds) {
                w->c.audio.length = w->m.total;
                w->c.audio.rate = w->m.rate;
                w->c.audio.channels = w->m.channels;
            }
            e = container_finish(&w->c);
            s->pictures = w->c.video.times.count;
            s->seconds = (w->length + VIDEO_RATE / 2) / VIDEO_RATE;
            s->bytes = w->c.at;
            s->sound = w->sounds != 0;
            s->complete = w->r.complete;
        }
        if (!e)
            progress(100, 0);
    }
    container_close(&w->c);
    if (e && made)
        file_delete(to);
    aac_close(w->a);
    h264_close(w->h);
    reader_close(&w->v);
    mixer_close(&w->m);
    recording_close(&w->r);
    mem_free(w->p.rgb);
    mem_free(w->p.touched);
    mem_free(w);
    return e;
}
