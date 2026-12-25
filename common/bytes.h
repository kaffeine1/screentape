/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Big endian numbers, as in the files. */
#ifndef BYTES_H
#define BYTES_H

#include <stdint.h>

#define ALIGN4(n) (((uint32_t)(n) + 3) & ~(uint32_t)3)
#define ALIGN8(n) (((uint32_t)(n) + 7) & ~(uint32_t)7)

static inline uint8_t *put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
    return p + 2;
}

static inline uint8_t *put32(uint8_t *p, uint32_t v)
{
    return put16(put16(p, v >> 16), v);
}

static inline uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

#endif
