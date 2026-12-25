/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "bytes.h"
#include "container.h"
#include "encoders.h"

#define BUFFER   32768
#define CHUNK    64             /* samples that players read at once */
#define MOVIE    1000           /* ticks a second for the whole movie */
#define MAX_SIZE 0x7FF00000UL   /* dos.library counts with a sign */

/* ---- the file ---- */

static enum Error flush(struct Container *c)
{
    if (c->fill)
        file_write(c->file, c->buf, c->fill);
    c->fill = 0;
    return file_error ? E_FILE : OK;
}

static enum Error put(struct Container *c, const uint8_t *data, uint32_t n)
{
    enum Error e;

    if (n > MAX_SIZE - c->at)
        return E_TOO_BIG;
    c->at += n;
    while (n) {
        uint32_t k = BUFFER - c->fill < n ? BUFFER - c->fill : n;

        memcpy(c->buf + c->fill, data, k);
        c->fill += k;
        data += k;
        n -= k;
        if (c->fill == BUFFER && (e = flush(c)))
            return e;
    }
    return OK;
}

static int add(struct List *l, uint32_t value)
{
    if (l->count == l->room) {
        uint32_t room = l->room ? l->room * 2 : 256, *v = mem_get(room * 4);

        if (!v)
            return 0;
        if (l->v)
            memcpy(v, l->v, l->count * 4);
        mem_free(l->v);
        l->v = v;
        l->room = room;
    }
    l->v[l->count++] = value;
    return 1;
}

#define MDAT 24                 /* where that box begins */

enum Error container_open(struct Container *c, const char *name)
{
    static const uint8_t head[MDAT + 8] = {
        0, 0, 0, MDAT, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm', 0, 0, 2, 0, 'i', 's', 'o', 'm', 'm', 'p', '4', '1',
        0, 0, 0, 0, 'm', 'd', 'a', 't'
    };

    memset(c, 0, sizeof(*c));
    c->video.rate = VIDEO_RATE;
    if (!(c->buf = mem_get(BUFFER)))
        return E_MEMORY;
    if (!(c->file = file_open(name, 1)))
        return E_FILE;
    return put(c, head, sizeof(head));
}

/* A sample of this track begins here. */
static int begin(struct Container *c, struct Track *t)
{
    if ((c->last != t || t->chunk_count.v[t->chunk_count.count - 1] == CHUNK)
        && (!add(&t->chunk_at, c->at) || !add(&t->chunk_count, 0)))
        return 0;
    c->last = t;
    t->chunk_count.v[t->chunk_count.count - 1]++;
    return add(&t->sizes, 0);
}

enum Error container_picture(struct Container *c, const uint8_t *data, uint32_t size, uint32_t time, int key)
{
    struct Track *t = &c->video;
    const uint8_t *end = data + size, *p, *q;
    uint32_t start;
    enum Error e;

    if (!begin(c, t) || !add(&t->times, time) || (key && !add(&t->keys, t->sizes.count)))
        return E_MEMORY;
    start = c->at;
    for (p = data; end - p > 4; p = q) {
        uint8_t length[4];

        p += 4;                         /* 00 00 00 01 */
        for (q = p; end - q >= 4 && (q[0] | q[1] | q[2] || q[3] != 1); q++)
            ;
        if (end - q < 4)
            q = end;
        size = (uint32_t)(q - p);
        if ((*p & 31) == 7 || (*p & 31) == 8) {         /* the same every time: into the head */
            uint8_t *to = (*p & 31) == 7 ? t->sps : t->pps;

            if (size > sizeof(t->sps))
                return E_ENCODER;
            memcpy(to, p, size);
            *(to == t->sps ? &t->sps_size : &t->pps_size) = size;
            continue;
        }
        put32(length, size);
        if ((e = put(c, length, 4)) || (e = put(c, p, size)))
            return e;
    }
    t->sizes.v[t->sizes.count - 1] = c->at - start;
    return OK;
}

enum Error container_sound(struct Container *c, const uint8_t *data, uint32_t size)
{
    if (!begin(c, &c->audio))
        return E_MEMORY;
    c->audio.sizes.v[c->audio.sizes.count - 1] = size;
    return put(c, data, size);
}

/* ---- the boxes at the end ---- */

struct Boxes { uint8_t *buf, *p; };

static void w8(struct Boxes *b, uint32_t v)  { *b->p++ = (uint8_t)v; }
static void w16(struct Boxes *b, uint32_t v) { b->p = put16(b->p, v); }
static void w32(struct Boxes *b, uint32_t v) { b->p = put32(b->p, v); }

static void zeros(struct Boxes *b, uint32_t n)
{
    while (n--)
        *b->p++ = 0;
}

static void bytes(struct Boxes *b, const void *data, uint32_t n)
{
    memcpy(b->p, data, n);
    b->p += n;
}

static uint32_t box(struct Boxes *b, const char *type)
{
    uint32_t at = (uint32_t)(b->p - b->buf);

    w32(b, 0);
    bytes(b, type, 4);
    return at;
}

static void end(struct Boxes *b, uint32_t at)
{
    put32(b->buf + at, (uint32_t)(b->p - b->buf) - at);
}

static void matrix(struct Boxes *b)
{
    w32(b, 0x10000);
    zeros(b, 12);
    w32(b, 0x10000);
    zeros(b, 12);
    w32(b, 0x40000000);
}

static uint32_t to_movie(uint32_t length, uint32_t rate)
{
    return (uint32_t)(((unsigned long long)length * MOVIE + rate / 2) / rate);
}

static void video_entry(struct Boxes *b, const struct Track *t)
{
    uint32_t e = box(b, "avc1"), i;

    zeros(b, 6);
    w16(b, 1);
    zeros(b, 16);
    w16(b, t->width);
    w16(b, t->height);
    w32(b, 0x480000);                   /* 72 dpi */
    w32(b, 0x480000);
    zeros(b, 4);
    w16(b, 1);
    zeros(b, 32);
    w16(b, 24);
    w16(b, 0xFFFF);
    i = box(b, "avcC");
    w8(b, 1);
    bytes(b, t->sps + 1, 3);            /* profile and level */
    w8(b, 0xFF);                        /* the lengths have 4 bytes */
    w8(b, 0xE1);
    w16(b, t->sps_size);
    bytes(b, t->sps, t->sps_size);
    w8(b, 1);
    w16(b, t->pps_size);
    bytes(b, t->pps, t->pps_size);
    end(b, i);
    i = box(b, "colr");                 /* BT.709, 16 to 235 */
    bytes(b, "nclx", 4);
    w16(b, 1);
    w16(b, 1);
    w16(b, 1);
    w8(b, 0);
    end(b, i);
    end(b, e);
}

static void audio_entry(struct Boxes *b, const struct Track *t)
{
    static const uint32_t rates[] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050 };
    uint32_t e = box(b, "mp4a"), i, n = 0;

    while (n < 7 && rates[n] != t->rate)
        n++;
    zeros(b, 6);
    w16(b, 1);
    zeros(b, 8);
    w16(b, t->channels);
    w16(b, 16);
    zeros(b, 4);
    w32(b, t->rate << 16);
    i = box(b, "esds");
    zeros(b, 4);
    w8(b, 3);                           /* ES_Descriptor */
    w8(b, 25);
    w16(b, 2);
    w8(b, 0);
    w8(b, 4);                           /* DecoderConfigDescriptor */
    w8(b, 17);
    w8(b, 0x40);
    w8(b, 0x15);
    zeros(b, 11);
    w8(b, 5);                           /* AudioSpecificConfig: AAC-LC */
    w8(b, 2);
    w16(b, 2 << 11 | n << 7 | t->channels << 3);
    w8(b, 6);
    w8(b, 1);
    w8(b, 2);
    end(b, i);
    end(b, e);
}

/* How long every sample lasts; equal ones are counted. */
static void durations(struct Boxes *b, const struct Track *t, int audio)
{
    uint32_t e = box(b, "stts"), at, i, runs = 0, count = 0, length = 0;

    zeros(b, 4);
    at = (uint32_t)(b->p - b->buf);
    w32(b, 0);
    if (audio) {
        w32(b, t->sizes.count);
        w32(b, AAC_FRAME);
        runs = 1;
    } else
        for (i = 0; i < t->times.count; i++) {
            uint32_t d = (i + 1 < t->times.count ? t->times.v[i + 1] : t->length) - t->times.v[i];

            if (d != length || !count) {
                w32(b, 0);
                w32(b, d);
                runs++;
                count = 0;
                length = d;
            }
            put32(b->p - 8, ++count);
        }
    put32(b->buf + at, runs);
    end(b, e);
}

static void numbers(struct Boxes *b, const char *type, const struct List *l)
{
    uint32_t e = box(b, type), i;

    zeros(b, 4);
    if (!memcmp(type, "stsz", 4))
        w32(b, 0);
    w32(b, l->count);
    for (i = 0; i < l->count; i++)
        w32(b, l->v[i]);
    end(b, e);
}

static void chunks(struct Boxes *b, const struct Track *t)
{
    uint32_t e = box(b, "stsc"), at, i, runs = 0;

    zeros(b, 4);
    at = (uint32_t)(b->p - b->buf);
    w32(b, 0);
    for (i = 0; i < t->chunk_count.count; i++)
        if (!i || t->chunk_count.v[i] != t->chunk_count.v[i - 1]) {
            w32(b, i + 1);
            w32(b, t->chunk_count.v[i]);
            w32(b, 1);
            runs++;
        }
    put32(b->buf + at, runs);
    end(b, e);
}

static void track(struct Boxes *b, const struct Track *t, uint32_t id, int audio)
{
    uint32_t trak = box(b, "trak"), mdia, minf, stbl, i, k, length = to_movie(t->length, t->rate);

    i = box(b, "tkhd");
    w32(b, 7);                          /* used in the movie and in the preview */
    zeros(b, 8);
    w32(b, id);
    zeros(b, 4);
    w32(b, length);
    zeros(b, 12);
    w16(b, audio ? 0x100 : 0);
    w16(b, 0);
    matrix(b);
    w32(b, t->width << 16);
    w32(b, t->height << 16);
    end(b, i);
    if (audio) {                        /* the sound begins after the delay of the encoder */
        i = box(b, "edts");
        k = box(b, "elst");
        zeros(b, 4);
        w32(b, 1);
        w32(b, length);
        w32(b, AAC_DELAY);
        w32(b, 0x10000);
        end(b, k);
        end(b, i);
    }
    mdia = box(b, "mdia");
    i = box(b, "mdhd");
    zeros(b, 12);
    w32(b, t->rate);
    w32(b, audio ? t->sizes.count * AAC_FRAME : t->length);
    w16(b, 0x55C4);                     /* no language */
    w16(b, 0);
    end(b, i);
    i = box(b, "hdlr");
    zeros(b, 8);
    bytes(b, audio ? "soun" : "vide", 4);
    zeros(b, 13);
    end(b, i);
    minf = box(b, "minf");
    i = box(b, audio ? "smhd" : "vmhd");
    w32(b, !audio);
    zeros(b, audio ? 4 : 8);
    end(b, i);
    i = box(b, "dinf");
    k = box(b, "dref");
    zeros(b, 4);
    w32(b, 1);
    w32(b, 12);
    bytes(b, "url ", 4);
    w32(b, 1);                          /* in this file */
    end(b, k);
    end(b, i);
    stbl = box(b, "stbl");
    i = box(b, "stsd");
    zeros(b, 4);
    w32(b, 1);
    if (audio)
        audio_entry(b, t);
    else
        video_entry(b, t);
    end(b, i);
    durations(b, t, audio);
    if (!audio)
        numbers(b, "stss", &t->keys);
    chunks(b, t);
    numbers(b, "stsz", &t->sizes);
    numbers(b, "stco", &t->chunk_at);
    end(b, stbl);
    end(b, minf);
    end(b, mdia);
    end(b, trak);
}

static uint32_t room_for(const struct Track *t)
{
    return 1024 + t->sizes.count * 4 + t->times.count * 8 + t->keys.count * 4 + t->chunk_at.count * 16;
}

enum Error container_finish(struct Container *c)
{
    struct Boxes b;
    uint32_t moov, i, a, v;
    uint8_t size[4];
    enum Error e;

    put32(size, c->at - MDAT);
    if (!(b.buf = b.p = mem_get(1024 + room_for(&c->video) + room_for(&c->audio))))
        return E_MEMORY;
    v = to_movie(c->video.length, c->video.rate);
    a = c->audio.channels ? to_movie(c->audio.length, c->audio.rate) : 0;
    moov = box(&b, "moov");
    i = box(&b, "mvhd");
    zeros(&b, 12);
    w32(&b, MOVIE);
    w32(&b, a > v ? a : v);
    w32(&b, 0x10000);
    w16(&b, 0x100);
    zeros(&b, 10);
    matrix(&b);
    zeros(&b, 24);
    w32(&b, 3);                         /* the next number of a track */
    end(&b, i);
    track(&b, &c->video, 1, 0);
    if (c->audio.channels)
        track(&b, &c->audio, 2, 1);
    end(&b, moov);
    e = put(c, b.buf, (uint32_t)(b.p - b.buf));
    mem_free(b.buf);
    if (e || (e = flush(c)))
        return e;
    file_seek(c->file, MDAT);
    file_write(c->file, size, 4);
    file_close(c->file);
    c->file = NULL;
    return file_error ? E_FILE : OK;
}

static void clear(struct Track *t)
{
    mem_free(t->sizes.v);
    mem_free(t->times.v);
    mem_free(t->keys.v);
    mem_free(t->chunk_at.v);
    mem_free(t->chunk_count.v);
}

void container_close(struct Container *c)
{
    if (c->file)
        file_close(c->file);
    mem_free(c->buf);
    clear(&c->video);
    clear(&c->audio);
    memset(c, 0, sizeof(*c));
}
