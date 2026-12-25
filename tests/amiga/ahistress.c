/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* ahistress ID SECONDS BYTES: sends silent blocks to ahi.device as fast as it
 * takes them, all filled with the byte ID. Run several at once during a
 * recording, then check it with tests/amiga/check_stress.py. */
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "ahireq.h"

int main(int argc, char **argv)
{
    LONG a[3] = { 0, 0, 0 };
    struct RDArgs *rd;
    struct MsgPort *mp;
    struct AHIRequest *io[2] = { 0, 0 };
    struct DateStamp t0, t;
    UBYTE *buf;
    LONG id, secs, len, sent = 0, errors = 0;
    int i, open = 0;

    (void)argv;
    if (!argc || !(rd = ReadArgs((CONST_STRPTR)"ID/A/N,SECONDS/A/N,BYTES/A/N", a, NULL)))
        return RETURN_ERROR;
    id = *(LONG *)a[0]; secs = *(LONG *)a[1]; len = *(LONG *)a[2];
    FreeArgs(rd);
    if (len < 2)
        return RETURN_ERROR;

    mp = CreateMsgPort();
    buf = AllocVec(len, MEMF_PUBLIC);
    io[0] = (struct AHIRequest *)CreateIORequest(mp, sizeof(struct AHIRequest));
    io[1] = (struct AHIRequest *)CreateIORequest(mp, sizeof(struct AHIRequest));
    if (buf && io[0] && io[1]) {
        io[0]->ahir_Version = 4;
        open = !OpenDevice((CONST_STRPTR)"ahi.device", 0, (struct IORequest *)io[0], 0);
    }
    if (open) {
        memset(buf, id, len);
        CopyMem(io[0], io[1], sizeof(struct AHIRequest));
        DateStamp(&t0);
        for (i = 0; ; i ^= 1) {
            struct AHIRequest *r = io[i];
            if (sent > 1 && WaitIO((struct IORequest *)r))
                errors++;
            DateStamp(&t);
            if ((t.ds_Days - t0.ds_Days) * 86400 + (t.ds_Minute - t0.ds_Minute) * 60
                + (t.ds_Tick - t0.ds_Tick) / 50 >= secs)
                break;
            r->ahir_Std.io_Command = CMD_WRITE;
            r->ahir_Std.io_Data = buf;
            r->ahir_Std.io_Length = len;
            r->ahir_Std.io_Offset = 0;
            r->ahir_Type = 0;           /* 8 bit mono */
            r->ahir_Frequency = 22050;
            r->ahir_Volume = 0;         /* silent */
            r->ahir_Position = 0x8000;
            r->ahir_Link = sent ? io[i ^ 1] : NULL;
            SendIO((struct IORequest *)r);
            sent++;
        }
        if (sent)
            WaitIO((struct IORequest *)io[i ^ 1]);
        CloseDevice((struct IORequest *)io[0]);
    }
    Printf((CONST_STRPTR)"id %ld: %ld blocks of %ld bytes, %ld errors%s\n", id, sent, len,
           errors, (LONG)(open ? "" : ", not opened"));
    DeleteIORequest((struct IORequest *)io[0]);
    DeleteIORequest((struct IORequest *)io[1]);
    FreeVec(buf);
    DeleteMsgPort(mp);
    return open ? RETURN_OK : RETURN_FAIL;
}
