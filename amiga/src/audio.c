/* Copies every CMD_WRITE sent to ahi.device. */
#include <exec/memory.h>
#include <proto/exec.h>
#include "btsrec.h"

struct bts_audio audio;

static struct AHIRequest req;
static BOOL opened;

/* Runs in the task of the program that plays, possibly in several at once.
 * Only the reservation is protected; the long copy is not. */
static void record(struct AHIRequest *r)
{
    ULONG len = r->ahir_Std.io_Length, off, t;
    int ok;

    if (r->ahir_Std.io_Command != CMD_WRITE || !r->ahir_Std.io_Data || !len)
        return;
    Disable();
    t = clock_now();            /* in here, so that blocks are in time order */
    ok = bts_audio_reserve(&audio, len, (uint32_t *)&off);
    Enable();
    if (!ok)
        return;
    bts_audio_head(audio.buf + off, t, r->ahir_Type, r->ahir_Frequency,
                   r->ahir_Volume, len, (ULONG)r->ahir_Link);
    CopyMem(r->ahir_Std.io_Data, audio.buf + off + BTS_AUDIO_HEAD, len);
}

BOOL audio_open(ULONG bytes)
{
    req.ahir_Std.io_Message.mn_Node.ln_Type = NT_REPLYMSG;
    req.ahir_Std.io_Message.mn_Length = sizeof(req);
    req.ahir_Version = 4;
    if (OpenDevice((CONST_STRPTR)"ahi.device", AHI_NO_UNIT, (struct IORequest *)&req, 0))
        return FALSE;
    opened = TRUE;
    /* Cleared: a block still being copied must not leave old memory in the file. */
    audio.buf = AllocVec(bytes, MEMF_FAST | MEMF_PUBLIC | MEMF_CLEAR);
    audio.cap = bytes;
    return TRUE;
}

int audio_start(void)
{
    return patch_install(req.ahir_Std.io_Device, record);
}

void audio_close(void)
{
    FreeVec(audio.buf);
    audio.buf = NULL;
    if (opened)
        CloseDevice((struct IORequest *)&req);
    opened = FALSE;
}
