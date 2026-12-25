#include "bts1.h"
#include <string.h>

static uint8_t *put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
    return p + 4;
}

void bts_header(uint8_t *out, uint32_t w, uint32_t h, uint32_t eclock,
                uint32_t audio_bytes, uint32_t video_bytes)
{
    out = put32(out, BTS_MAGIC);
    out = put32(out, w);
    out = put32(out, h);
    out = put32(out, eclock);
    out = put32(out, audio_bytes);
    put32(out, video_bytes);
}

int bts_audio_reserve(struct bts_audio *a, uint32_t len, uint32_t *offset)
{
    uint32_t left = a->cap - a->used;

    /* The first test also keeps the sum in the second from wrapping. */
    if (len > left || BTS_AUDIO_HEAD + BTS_ALIGN4(len) > left) {
        a->lost++;
        return 0;
    }
    *offset = a->used;
    a->used += BTS_AUDIO_HEAD + BTS_ALIGN4(len);
    a->blocks++;
    return 1;
}

void bts_audio_head(uint8_t *out, uint32_t tick, uint32_t type, uint32_t freq,
                    uint32_t volume, uint32_t len, uint32_t link)
{
    out = put32(out, tick);
    out = put32(out, type);
    out = put32(out, freq);
    out = put32(out, volume);
    out = put32(out, len);
    put32(out, link);
}

uint32_t bts_frame_max(uint32_t w, uint32_t h)
{
    return 8 + h * (4 + BTS_ALIGN4(w * 3));
}

uint32_t bts_frame(uint8_t *out, uint32_t tick, const uint8_t *cur,
                   const uint8_t *prev, uint32_t w, uint32_t h)
{
    uint32_t row = w * 3, padded = BTS_ALIGN4(row), r, changed = 0;
    uint8_t *p = out + 8;

    for (r = 0; r < h; r++, cur += row, prev += row) {
        if (!memcmp(cur, prev, row))
            continue;
        p = put32(p, r);
        memcpy(p, cur, row);
        memset(p + row, 0, padded - row);
        p += padded;
        changed++;
    }
    put32(put32(out, tick), changed);
    return (uint32_t)(p - out);
}
