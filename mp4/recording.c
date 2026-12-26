/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "bts2.h"
#include "bytes.h"
#include "recording.h"

#define HEADS  512              /* read at once while only the heads of chunks matter */
#define BUFFER 32768            /* more than the longest packed piece of data that is needed at once */

int read_at(struct Recording *r, uint32_t at, void *buf, uint32_t n)
{
    if (at > r->size || n > r->size - at)
        return 0;
    if (r->pos != at)
        file_seek(r->file, at);
    if (file_read(r->file, buf, n) != n) {
        r->pos = NONE;
        return 0;
    }
    r->pos = at + n;
    return 1;
}

static enum Error bad(void)
{
    return file_error ? E_FILE : E_DAMAGED;
}

static struct Block *add_block(struct Recording *r)
{
    if (r->block_count == r->block_room) {
        uint32_t room = r->block_room ? r->block_room * 2 : 256;
        struct Block *b = mem_get(room * sizeof(*b));

        if (!b)
            return NULL;
        if (r->blocks)
            memcpy(b, r->blocks, r->block_count * sizeof(*b));
        mem_free(r->blocks);
        r->blocks = b;
        r->block_room = room;
    }
    return &r->blocks[r->block_count++];
}

static enum Error scan1(struct Recording *r, const uint8_t *head)
{
    uint8_t h[24];
    uint32_t at = 24, end, row, n;
    struct Block *b;

    r->version = 1;
    r->width = get32(head + 4);
    r->height = get32(head + 8);
    r->rate = get32(head + 12);
    if (r->width > 32767 || r->height > 32767 || get32(head + 16) > r->size - 24)
        return E_DAMAGED;
    for (end = 24 + get32(head + 16); at < end; at += ALIGN4(n)) {
        if (stopped())
            return E_STOPPED;
        if (!read_at(r, at, h, 24))
            return bad();
        at += 24;
        n = get32(h + 16);
        if (n > r->size - at)
            return E_DAMAGED;
        if (!(b = add_block(r)))
            return E_MEMORY;
        b->tick = get32(h);
        b->type = get32(h + 4);
        b->freq = get32(h + 8);
        b->volume = (int32_t)get32(h + 12);
        b->position = 0x8000;
        b->link = get32(h + 20);
        b->at = at;
        b->bytes = n;
    }
    if (at > r->size || get32(head + 20) > r->size - end)
        return E_DAMAGED;
    r->video_at = at;
    row = 4 + ALIGN4(r->width * 3);
    for (end += get32(head + 20); at < end; at += n * row) {
        if (stopped())
            return E_STOPPED;
        if (!read_at(r, at, h, 8))
            return bad();
        at += 8;
        n = get32(h + 4);
        if (n > (r->size - at) / row)
            return E_DAMAGED;
        r->last_update = get32(h);
        r->updates++;
    }
    return OK;
}

static enum Error scan2(struct Recording *r, const uint8_t *head)
{
    uint8_t h[8 + BTS_AUDIO_HEAD];
    uint32_t at, n, kind, more;
    struct Block *b;

    r->version = 2;
    if (get32(head + 4) != BTS_VERSION)
        return E_VERSION;
    r->width = get32(head + 8);
    r->height = get32(head + 12);
    r->rate = get32(head + 16);
    r->video_at = BTS_HEADER_SIZE;
    for (at = BTS_HEADER_SIZE; at <= r->size && r->size - at >= 8; at += ALIGN8(n)) {
        if (stopped())
            return E_STOPPED;
        more = r->size - at < sizeof(h) ? r->size - at : sizeof(h);
        if (!read_at(r, at, h, more))
            return bad();
        kind = get32(h);
        n = get32(h + 4);
        at += 8;
        if (n > r->size - at)
            break;                      /* cut off: what is before is good */
        if (kind == BTS_AUDIO) {
            if (n < BTS_AUDIO_HEAD)
                return E_DAMAGED;
            if (!(b = add_block(r)))
                return E_MEMORY;
            b->tick = get32(h + 8);
            b->type = get32(h + 12);
            b->freq = get32(h + 16);
            b->volume = (int32_t)get32(h + 20);
            b->position = get32(h + 24);
            b->link = get32(h + 28);
            b->request = get32(h + 32);
            b->at = at + BTS_AUDIO_HEAD;
            b->bytes = n - BTS_AUDIO_HEAD;
        } else if (kind == BTS_VIDEO) {
            if (n < 8)
                return E_DAMAGED;
            r->last_update = get32(h + 8);
            r->updates++;
        } else if (kind == BTS_DONE) {
            if (n < 20)
                return E_DAMAGED;
            if (r->rate)
                r->duration = (double)get32(h + 8) / r->rate;
            r->frames = get32(h + 12);
            r->complete = 1;
        }
        if (ALIGN8(n) > r->size - at)
            break;                      /* nothing after the last one */
    }
    return OK;
}

enum Error recording_open(struct Recording *r, const char *name)
{
    uint8_t head[32];
    enum Error e;

    memset(r, 0, sizeof(*r));
    if (!(r->file = file_open(name, 0)))
        return E_FILE;
    r->size = file_size(r->file);
    if (r->size >= 24 && !read_at(r, 0, head, r->size < 32 ? 24 : 32))
        return bad();
    if (r->size >= 24 && !memcmp(head, "BTS1", 4))
        e = scan1(r, head);
    else if (r->size >= 32 && !memcmp(head, "BTS2", 4))
        e = scan2(r, head);
    else
        return file_error ? E_FILE : E_NOT_RECORDING;
    if (e)
        return e;
    if (!r->rate || !r->width || !r->height || r->width > 32767 || r->height > 32767)
        return E_DAMAGED;
    if (!r->complete)
        r->frames = r->updates;
    return OK;
}

void recording_close(struct Recording *r)
{
    if (r->file)
        file_close(r->file);
    mem_free(r->blocks);
    memset(r, 0, sizeof(*r));
}

/* ---- the pictures ---- */

void reader_rewind(struct Reader *v)
{
    v->at = v->r->video_at;
    v->left = v->r->updates;
}

enum Error reader_open(struct Reader *v, struct Recording *r)
{
    memset(v, 0, sizeof(*v));
    v->r = r;
    reader_rewind(v);
    return (v->buf = mem_get(BUFFER)) ? OK : E_MEMORY;
}

void reader_close(struct Reader *v)
{
    mem_free(v->buf);
    v->buf = NULL;
}

/* n bytes of the file, at most BUFFER; NULL if they are not there. Reads up to `room` bytes. */
static const uint8_t *look_in(struct Reader *v, uint32_t at, uint32_t n, uint32_t room)
{
    if (at < v->buf_at || at - v->buf_at > v->buf_fill || v->buf_fill - (at - v->buf_at) < n) {
        uint32_t fill = v->r->size - at;

        if (at > v->r->size || n > fill)
            return NULL;
        if (fill > room)
            fill = room;
        v->buf_fill = 0;
        if (!read_at(v->r, at, v->buf, fill))
            return NULL;
        v->buf_at = at;
        v->buf_fill = fill;
    }
    return v->buf + (at - v->buf_at);
}

static const uint8_t *look(struct Reader *v, uint32_t at, uint32_t n)
{
    return look_in(v, at, n, BUFFER);
}

/* Pixels from the file into the picture. */
static int copy_pixels(struct Reader *v, uint32_t at, uint8_t *out, uint32_t bytes)
{
    while (bytes) {
        uint32_t n = bytes < 4096 ? bytes : 4096;
        const uint8_t *p = look(v, at, n);

        if (!p)
            return 0;
        memcpy(out, p, n);
        out += n;
        at += n;
        bytes -= n;
    }
    return 1;
}

/* See pack() in common/bts2.c. */
static int unpack(struct Reader *v, uint32_t at, uint32_t packed, uint8_t *out, uint32_t pixels)
{
    uint8_t *end = out + pixels * 3;

    while (packed) {
        /* the longest piece is 1 + 128 * 3 bytes */
        const uint8_t *p = look(v, at, packed < 385 ? packed : 385);
        uint32_t c, n, used;

        if (!p)
            return 0;
        c = *p++;
        n = c < 128 ? c + 1 : c - 126;
        used = c < 128 ? 1 + n * 3 : 4;
        if (used > packed || n * 3 > (uint32_t)(end - out))
            return 0;
        if (c < 128) {
            memcpy(out, p, n * 3);
            out += n * 3;
        } else {
            uint8_t red = p[0], green = p[1], blue = p[2];

            while (n--) {
                *out++ = red;
                *out++ = green;
                *out++ = blue;
            }
        }
        at += used;
        packed -= used;
    }
    return out == end;
}

/* Goes to the next chunk with pictures. */
static enum Error find_update(struct Reader *v, uint32_t most, int *found)
{
    const uint8_t *h;

    for (*found = v->r->version == 1; !*found; most--) {
        if (!(h = look_in(v, v->at, 8, HEADS)))
            return bad();
        if (get32(h) == BTS_VIDEO)
            *found = 1;
        else if (!most)
            return OK;
        else
            v->at += 8 + ALIGN8(get32(h + 4));
    }
    return OK;
}

enum Error reader_peek(struct Reader *v, uint32_t *tick, uint32_t most, int *found)
{
    const uint8_t *h;
    enum Error e = find_update(v, most, found);

    if (e || !*found)
        return e;
    if (!(h = look(v, v->at + (v->r->version == 1 ? 0 : 8), 4)))
        return bad();
    *tick = get32(h);
    return OK;
}

/* The head of that chunk: how many rows there are, and where it ends. */
static enum Error read_head(struct Reader *v, uint32_t *tick, uint32_t *rows, uint32_t *end)
{
    const uint8_t *h;
    int found;
    enum Error e = find_update(v, NONE, &found);
    uint32_t n = 0;

    if (e)
        return e;
    if (v->r->version != 1) {
        if (!(h = look(v, v->at, 8)))
            return bad();
        n = get32(h + 4);
        v->at += 8;
    }
    if (!(h = look(v, v->at, 8)))
        return bad();
    *tick = get32(h);
    *rows = get32(h + 4);
    *end = v->r->version == 1 ? v->at + 8 + *rows * (4 + ALIGN4(v->r->width * 3)) : v->at + n;
    v->at += 8;
    return OK;
}

enum Error reader_next(struct Reader *v, struct Picture *p, uint32_t *tick)
{
    uint32_t rows = 0, end = 0, at, i;
    enum Error e = read_head(v, tick, &rows, &end);

    if (e)
        return e;
    for (at = v->at; rows; rows--) {
        uint32_t y, x = 0, w = p->width, packed = 0, bytes;
        const uint8_t *h;
        uint8_t *out;

        if (v->r->version == 1) {
            if (!(h = look(v, at, 4)))
                return bad();
            y = get32(h);
            at += 4;
        } else {
            if (at > end || end - at < 8)
                return E_DAMAGED;
            if (!(h = look(v, at, 8)))
                return bad();
            y = (uint32_t)h[0] << 8 | h[1];
            x = (uint32_t)h[2] << 8 | h[3];
            w = (uint32_t)h[4] << 8 | h[5];
            packed = (uint32_t)h[6] << 8 | h[7];
            at += 8;
        }
        bytes = packed ? packed : w * 3;
        if (at > end || bytes > end - at || y >= p->height || x + w > p->width)
            return E_DAMAGED;
        out = p->rgb + (y * p->stride + x) * 3;
        if (!(packed ? unpack(v, at, packed, out, w) : copy_pixels(v, at, out, bytes)))
            return bad();
        if (w)
            for (i = x >> 4; i <= (x + w - 1) >> 4; i++)
                p->touched[(y >> 4) * p->mb_width + i] = 1;
        at += ALIGN4(bytes);
    }
    v->at = v->r->version == 1 ? end : v->at - 8 + ALIGN8(end - (v->at - 8));
    v->left--;
    return OK;
}
