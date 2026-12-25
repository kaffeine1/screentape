/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "encoders.h"

#define H264E_SVC_API 0
#define H264E_MAX_THREADS 0
#define MINIH264_ONLY_C
#define H264E_ENABLE_DENOISE 0
#define MINIH264_IMPLEMENTATION
#include "minih264/minih264e.h"

#define QP    26                /* quality: smaller is better and larger */
#define SPEED 10                /* the fastest */

struct H264 {
    uint32_t mb_width, mb_height, stride;
    uint8_t *y, *u, *v;
    uint8_t *changed, *still;   /* one byte for each macroblock; still belongs to the encoder */
    H264E_persist_t *persist;
    H264E_scratch_t *scratch;
};

struct H264 *h264_open(uint32_t width, uint32_t height)
{
    struct H264 *h = mem_get(sizeof(*h));
    H264E_create_param_t par;
    uint32_t mbs;
    int persist, scratch;

    if (!h)
        return NULL;
    h->mb_width = (width + 15) >> 4;
    h->mb_height = (height + 15) >> 4;
    h->stride = h->mb_width * 16;
    mbs = h->mb_width * h->mb_height;
    memset(&par, 0, sizeof(par));
    par.width = width;
    par.height = height;
    par.const_input_flag = 1;
    if (H264E_sizeof(&par, &persist, &scratch)
        || !(h->y = mem_get(mbs * 384)) || !(h->changed = mem_get(mbs * 2))
        || !(h->persist = mem_get(persist)) || !(h->scratch = mem_get(scratch))
        || H264E_init(h->persist, &par)) {
        h264_close(h);
        return NULL;
    }
    h->u = h->y + mbs * 256;
    h->v = h->u + mbs * 64;
    h->still = h->changed + mbs;
    memset(h->y, 16, mbs * 256);        /* black */
    memset(h->u, 128, mbs * 128);
    return h;
}

/* One macroblock to BT.709 with 16 to 235. Returns if it is different from what was there. */
static int convert(const uint8_t *rgb, uint32_t row, uint8_t *y, uint32_t stride, uint8_t *u, uint8_t *v)
{
    uint32_t i, j, k, skip = row - 48;
    uint8_t diff = 0;

    for (j = 0; j < 8; j++) {
        for (i = 0; i < 8; i++, rgb += 6, y += 2) {
            int32_t r = 0, g = 0, b = 0;
            uint8_t x;

#define PIXEL(p, out) { int32_t c0 = (p)[0], c1 = (p)[1], c2 = (p)[2]; \
                        r += c0; g += c1; b += c2; \
                        x = (uint8_t)((47 * c0 + 157 * c1 + 16 * c2 + 4224) >> 8); \
                        diff |= x ^ (out); (out) = x; }
            PIXEL(rgb, y[0])
            PIXEL(rgb + 3, y[1])
            PIXEL(rgb + row, y[stride])
            PIXEL(rgb + row + 3, y[stride + 1])
#undef PIXEL
            k = j * (stride >> 1) + i;
            x = (uint8_t)((-26 * r - 87 * g + 113 * b + 131584) >> 10);
            diff |= x ^ u[k];
            u[k] = x;
            x = (uint8_t)((112 * r - 102 * g - 10 * b + 131584) >> 10);
            diff |= x ^ v[k];
            v[k] = x;
        }
        rgb += row + skip;
        y += stride * 2 - 16;
    }
    return diff != 0;
}

uint32_t h264_take(struct H264 *h, struct Picture *p)
{
    uint32_t mx, my, i, row = p->stride * 3, different = 0;
    uint8_t *touched = p->touched, *changed = h->changed;

    for (my = 0; my < h->mb_height; my++)
        for (mx = 0; mx < h->mb_width; mx++, touched++, changed++) {
            uint8_t *rgb = p->rgb + my * 16 * row + mx * 48;

            if (!*touched)
                continue;
            *touched = 0;
            /* an odd size gets its last line twice */
            if ((p->width & 1) && mx == h->mb_width - 1)
                for (i = 0; i < 16; i++) {
                    uint8_t *q = rgb + i * row + (p->width & 15) * 3;
                    q[0] = q[-3];
                    q[1] = q[-2];
                    q[2] = q[-1];
                }
            if ((p->height & 1) && my == h->mb_height - 1) {
                uint8_t *q = rgb + (p->height & 15) * row;
                memcpy(q, q - row, 48);
            }
            i = my * 16 * h->stride + mx * 16;
            if (convert(rgb, row, h->y + i, h->stride, h->u + my * 4 * h->stride + mx * 8,
                        h->v + my * 4 * h->stride + mx * 8) && !*changed)
                *changed = 1;
            different += *changed;
        }
    return different;
}

uint32_t h264_encode(struct H264 *h, int key, const uint8_t **data)
{
    H264E_run_param_t run;
    H264E_io_yuv_t in;
    unsigned char *out;
    int size;

    memset(&run, 0, sizeof(run));
    run.encode_speed = SPEED;
    run.frame_type = key ? H264E_FRAME_TYPE_KEY : H264E_FRAME_TYPE_P;
    run.desired_frame_bytes = 100000;   /* not used: the quality is fixed */
    run.qp_min = run.qp_max = QP;
    in.yuv[0] = h->y;
    in.yuv[1] = h->u;
    in.yuv[2] = h->v;
    in.stride[0] = h->stride;
    in.stride[1] = in.stride[2] = h->stride / 2;
    in.touched = h->changed;
    in.still = h->still;
    if (H264E_encode(h->persist, h->scratch, &run, &in, &out, &size) || size <= 0)
        return 0;
    memset(h->changed, 0, h->mb_width * h->mb_height);
    *data = out;
    return size;
}

void h264_close(struct H264 *h)
{
    if (!h)
        return;
    mem_free(h->y);
    mem_free(h->changed);
    mem_free(h->persist);
    mem_free(h->scratch);
    mem_free(h);
}
