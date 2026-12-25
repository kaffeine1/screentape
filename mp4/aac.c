/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdlib.h>
#include <string.h>
#include "encoders.h"
#include "voAAC.h"
#include "cmnMemory.h"

struct Aac {
    VO_AUDIO_CODECAPI api;
    VO_HANDLE handle;
    VO_MEM_OPERATOR mem;
    uint32_t channels;
};

/* The one of vo-aacenc says that all is well without memory too, and then address 0 is written.
 * malloc and not mem_get: after an error the library forgets some blocks, and only those of malloc
 * are given back when the program ends. */
static VO_U32 get(VO_S32 id, VO_MEM_INFO *i)
{
    (void)id;
    i->VBuffer = malloc(i->Size);
    return i->VBuffer ? VO_ERR_NONE : VO_ERR_OUTOF_MEMORY;
}

struct Aac *aac_open(uint32_t rate, uint32_t channels)
{
    struct Aac *a = mem_get(sizeof(*a));
    VO_CODEC_INIT_USERDATA user;
    AACENC_PARAM par;

    if (!a)
        return NULL;
    voGetAACEncAPI(&a->api);
    a->mem.Alloc = get;
    a->mem.Copy = cmnMemCopy;
    a->mem.Free = cmnMemFree;
    a->mem.Set = cmnMemSet;
    a->mem.Check = cmnMemCheck;
    a->channels = channels;
    memset(&user, 0, sizeof(user));
    user.memflag = VO_IMF_USERMEMOPERATOR;
    user.memData = &a->mem;
    memset(&par, 0, sizeof(par));
    par.sampleRate = rate;
    par.nChannels = (VO_S16)channels;
    par.bitRate = rate < 32000 ? 48000 * channels : channels == 1 ? 96000 : 160000;
    if (a->api.Init(&a->handle, VO_AUDIO_CodingAAC, &user) != VO_ERR_NONE) {
        a->handle = NULL;
        aac_close(a);
        return NULL;
    }
    if (a->api.SetParam(a->handle, VO_PID_AAC_ENCPARAM, &par) != VO_ERR_NONE) {
        aac_close(a);
        return NULL;
    }
    return a;
}

uint32_t aac_encode(struct Aac *a, int16_t *pcm, uint8_t *out)
{
    VO_CODECBUFFER in, ready;
    VO_AUDIO_OUTPUTINFO info;

    memset(&in, 0, sizeof(in));
    memset(&ready, 0, sizeof(ready));
    memset(&info, 0, sizeof(info));
    in.Buffer = (VO_PBYTE)pcm;
    in.Length = AAC_FRAME * 2 * a->channels;
    ready.Buffer = out;
    ready.Length = AAC_MAX;
    if (a->api.SetInputData(a->handle, &in) != VO_ERR_NONE
        || a->api.GetOutputData(a->handle, &ready, &info) != VO_ERR_NONE)
        return 0;
    return ready.Length;
}

void aac_close(struct Aac *a)
{
    if (!a)
        return;
    if (a->handle)
        a->api.Uninit(a->handle);
    mem_free(a);
}
