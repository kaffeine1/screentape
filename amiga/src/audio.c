/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Copies every CMD_WRITE sent to ahi.device. */
#include <exec/memory.h>
#include <proto/exec.h>
#include "screentape.h"

struct ring audio_ring;
ULONG audio_blocks;

static struct AHIRequest req;
static BOOL opened;

/* Runs in the task of the program that plays, possibly in several at once.
 * Only the reservation is protected; the long copy is not. */
static void record(struct AHIRequest *r)
{
    ULONG len = r->ahir_Std.io_Length, t;
    UBYTE *p;

    if (r->ahir_Std.io_Command != CMD_WRITE || !r->ahir_Std.io_Data || !len)
        return;
    Disable();
    t = clock_now();            /* in here, so that blocks are in time order */
    p = len < audio_ring.cap ? ring_reserve(&audio_ring, BTS_AUDIO_HEAD + len) : NULL;
    if (p)
        audio_blocks++;
    else if (len >= audio_ring.cap)
        audio_ring.lost++;
    Enable();
    if (!p)
        return;
    bts_audio_head(p, t, r->ahir_Type, r->ahir_Frequency, r->ahir_Volume,
                   r->ahir_Position, (ULONG)r->ahir_Link, (ULONG)r,
                   (ULONG)r->ahir_Std.io_Message.mn_ReplyPort);
    CopyMem(r->ahir_Std.io_Data, p + BTS_AUDIO_HEAD, len);
    ring_commit(p, BTS_AUDIO);
}

BOOL audio_open(ULONG bytes)
{
    req.ahir_Std.io_Message.mn_Node.ln_Type = NT_REPLYMSG;
    req.ahir_Std.io_Message.mn_Length = sizeof(req);
    req.ahir_Version = 4;
    if (OpenDevice((CONST_STRPTR)"ahi.device", AHI_NO_UNIT, (struct IORequest *)&req, 0))
        return FALSE;
    opened = TRUE;
    /* Cleared: the padding of the chunks must not carry old memory into the file. */
    ring_init(&audio_ring, AllocVec(bytes, MEMF_FAST | MEMF_PUBLIC | MEMF_CLEAR), bytes);
    return TRUE;
}

int audio_start(void)
{
    return patch_install(req.ahir_Std.io_Device, record);
}

void audio_close(void)
{
    FreeVec(audio_ring.buf);
    audio_ring.buf = NULL;
    if (opened)
        CloseDevice((struct IORequest *)&req);
    opened = FALSE;
}
