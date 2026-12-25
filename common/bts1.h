/* BTS1 file format, writer side (docs/formato.md).
 * Portable: no Amiga includes, so the tests can run it on the Mac. */
#ifndef BTS1_H
#define BTS1_H

#include <stdint.h>

#define BTS_MAGIC       0x42545331UL    /* 'BTS1' */
#define BTS_HEADER_SIZE 24
#define BTS_AUDIO_HEAD  24
#define BTS_ALIGN4(n)   (((uint32_t)(n) + 3) & ~(uint32_t)3)

struct bts_audio {
    uint8_t *buf;
    uint32_t cap, used;
    uint32_t blocks, lost;      /* stored and dropped blocks */
};

void bts_header(uint8_t *out, uint32_t w, uint32_t h, uint32_t eclock,
                uint32_t audio_bytes, uint32_t video_bytes);

/* Reserves room for a block of len bytes. Returns 1 and its offset, or 0 if it
 * does not fit (counted in lost). The caller must make this call atomic. */
int bts_audio_reserve(struct bts_audio *a, uint32_t len, uint32_t *offset);

void bts_audio_head(uint8_t *out, uint32_t tick, uint32_t type, uint32_t freq,
                    uint32_t volume, uint32_t len, uint32_t link);

/* Largest size of one frame. */
uint32_t bts_frame_max(uint32_t w, uint32_t h);

/* Writes the rows of cur that differ from prev. Returns the bytes written. */
uint32_t bts_frame(uint8_t *out, uint32_t tick, const uint8_t *cur,
                   const uint8_t *prev, uint32_t w, uint32_t h);

#endif
