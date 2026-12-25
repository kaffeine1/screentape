/* btsrec - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Writes to disk without waiting, by sending ACTION_WRITE packets to the
 * filesystem itself. So one process is enough: nothing to shut down, no shared
 * state beyond the rings. */
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "btsrec.h"

#define RUN_MAX (256 * 1024)

ULONG writer_signal;
LONG  writer_error;
ULONG writer_bytes;

static BPTR file;
static struct MsgPort *port;
static struct DosPacket *pkt;
static struct ring *busy;       /* ring that the running write reads from */
static ULONG busy_len;

BOOL writer_open(const char *name, const UBYTE *head, ULONG len)
{
    if (!(port = CreateMsgPort()) || !(pkt = AllocDosObject(DOS_STDPKT, NULL))) {
        writer_error = ERROR_NO_FREE_STORE;
        return FALSE;
    }
    if (!(file = Open((CONST_STRPTR)name, MODE_NEWFILE))
        || Write(file, head, len) != (LONG)len) {
        writer_error = IoErr();
        return FALSE;
    }
    return TRUE;
}

static BOOL start(struct ring *r)
{
    struct FileHandle *fh = BADDR(file);
    UBYTE *run;
    ULONG n = ring_peek(r, &run, RUN_MAX);

    if (!n)
        return FALSE;
    if (!fh->fh_Type) {                 /* NIL: has no filesystem behind it */
        ring_release(r, n);
        writer_bytes += n;
        return FALSE;
    }
    pkt->dp_Type = ACTION_WRITE;
    pkt->dp_Arg1 = fh->fh_Arg1;
    pkt->dp_Arg2 = (LONG)run;
    pkt->dp_Arg3 = n;
    busy = r;
    busy_len = n;
    writer_signal = 1UL << port->mp_SigBit;
    SendPkt(pkt, fh->fh_Type, port);
    return TRUE;
}

void writer_poll(void)
{
    if (busy) {
        if (!GetMsg(port))
            return;
        if (pkt->dp_Res1 == (LONG)busy_len)
            writer_bytes += busy_len;
        else if (!writer_error)
            writer_error = pkt->dp_Res1 < 0 && pkt->dp_Res2 ? pkt->dp_Res2 : ERROR_DISK_FULL;
        ring_release(busy, busy_len);
        busy = NULL;
        writer_signal = 0;
    }
    /* Audio first: it is small, and a hole in it is worse than a lost frame. */
    if (!writer_error && !start(&audio_ring))
        start(&video_ring);
}

void writer_flush(void)
{
    writer_poll();
    while (busy) {
        WaitPort(port);
        writer_poll();
    }
}

BOOL writer_close(const UBYTE *tail, ULONG len)
{
    if (file) {
        if (tail && !writer_error && Write(file, tail, len) != (LONG)len)
            writer_error = IoErr();
        if (!Close(file) && !writer_error)
            writer_error = IoErr();
        file = 0;
    }
    if (pkt)
        FreeDosObject(DOS_STDPKT, pkt);
    if (port)
        DeleteMsgPort(port);
    pkt = NULL;
    port = NULL;
    return !writer_error;
}
