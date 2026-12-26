/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Writes to disk without waiting, by sending ACTION_WRITE packets to the
 * filesystem itself. So one process is enough: nothing to shut down, no shared
 * state beyond the rings.
 *
 * Never more than 64 KB in one packet: larger writes are divided further down, by
 * MaxTransfer, and there are disks where the second part lands on the first
 * (docs/prove-hardware.md). Several packets wait at the filesystem instead, which
 * does them one after the other. */
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "screentape.h"

#define PIECE   (64 * 1024)
#define PIECES  16
#define RUN_MAX (PIECE * PIECES)

#ifdef __amigaos4__
static struct MsgPort *disk;            /* our own process, amiga/os4/disk.c */
#define DISK    disk
#else
#define DISK    fh->fh_Type
#endif

ULONG writer_signal;
LONG  writer_error;
ULONG writer_bytes;             /* written for sure, without the header */

static BPTR file;
static struct MsgPort *port;
static struct DosPacket *idle[PIECES];  /* packets that are not at the filesystem */
static int idle_n, all_n;
static struct ring *busy;       /* ring that the running writes read from */
static ULONG busy_len;
static UBYTE *run;              /* what is still to send of it */
static ULONG run_left;
static ULONG head_len, sent;    /* bytes of the header, and position in the file */

BOOL writer_open(const char *name, const UBYTE *head, ULONG len)
{
    if (!(port = CreateMsgPort())) {
        writer_error = ERROR_NO_FREE_STORE;
        return FALSE;
    }
    for (; all_n < PIECES; all_n++)
        if (!(idle[idle_n++] = AllocDosObject(DOS_STDPKT, NULL))) {
            idle_n--;
            writer_error = ERROR_NO_FREE_STORE;
            return FALSE;
        }
    if (!(file = Open((CONST_STRPTR)name, MODE_NEWFILE))
        || Write(file, head, len) != (LONG)len) {
        writer_error = IoErr();
        return FALSE;
    }
#ifdef __amigaos4__
    if (!(disk = disk_open(file, port))) {
        writer_error = ERROR_NO_FREE_STORE;
        return FALSE;
    }
#endif
    head_len = sent = len;
    return TRUE;
}

static void send(void)
{
#ifndef __amigaos4__
    struct FileHandle *fh = BADDR(file);
#endif

    while (run_left && idle_n && !writer_error) {
        struct DosPacket *pkt = idle[--idle_n];
        ULONG n = PIECE - sent % PIECE;         /* the next one starts on a disk block */
        if (n > run_left)
            n = run_left;
        pkt->dp_Type = ACTION_WRITE;
#ifndef __amigaos4__
        pkt->dp_Arg1 = fh->fh_Arg1;
#endif
        pkt->dp_Arg2 = (LONG)run;
        pkt->dp_Arg3 = n;
        run += n;
        run_left -= n;
        sent += n;
        SendPkt(pkt, DISK, port);
    }
}

static BOOL start(struct ring *r)
{
#ifndef __amigaos4__
    struct FileHandle *fh = BADDR(file);
#endif
    ULONG n = ring_peek(r, &run, RUN_MAX);

    if (!n)
        return FALSE;
#ifdef __amigaos4__
    if (n > ~sent) {                    /* no recording is longer than 4 GB */
        writer_error = ERROR_OBJECT_TOO_LARGE;
        return FALSE;
    }
#else
    if (!fh->fh_Type) {                 /* NIL: has no filesystem behind it */
        ring_release(r, n);
        writer_bytes += n;
        return FALSE;
    }
#endif
    busy = r;
    busy_len = run_left = n;
    writer_signal = 1UL << port->mp_SigBit;
    send();
    return TRUE;
}

static ULONG level(const struct ring *r)        /* percent */
{
    return r->used / (r->cap / 100);
}

void writer_poll(void)
{
    struct Message *msg;

    if (busy) {
        while ((msg = GetMsg(port))) {
            struct DosPacket *pkt = (struct DosPacket *)msg->mn_Node.ln_Name;
            idle[idle_n++] = pkt;
            if (writer_error)
                continue;               /* sent before the one that failed was back */
            if (pkt->dp_Res1 > 0)
                writer_bytes += pkt->dp_Res1;
            if (pkt->dp_Res1 != pkt->dp_Arg3)
                writer_error = pkt->dp_Res1 < 0 && pkt->dp_Res2 ? pkt->dp_Res2 : ERROR_DISK_FULL;
        }
        send();
        if (idle_n < all_n)
            return;
        ring_release(busy, busy_len);
        busy = NULL;
        writer_signal = 0;
    }
    /* The fuller one first. With audio always first the pictures would never get a turn
     * when frames are slow: new sound has arrived every time this is called. */
    if (!writer_error) {
        BOOL video = level(&video_ring) > level(&audio_ring);
        if (!start(video ? &video_ring : &audio_ring))
            start(video ? &audio_ring : &video_ring);
    }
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
#ifdef __amigaos4__
    disk_close();                       /* from here on the file is only ours */
#endif
    if (file) {
        /* What came after a failed piece does not belong there. */
        if (writer_error)
            SetFileSize(file, head_len + writer_bytes, OFFSET_BEGINNING);
        else if (tail && Write(file, tail, len) != (LONG)len)
            writer_error = IoErr();
#ifdef __amigaos4__
        SetIoErr(0);                    /* Close() of NIL: says FALSE, but without an error */
#endif
        if (!Close(file) && !writer_error)
            writer_error = IoErr();
        file = 0;
    }
    while (idle_n)
        FreeDosObject(DOS_STDPKT, idle[--idle_n]);
    all_n = 0;
    if (port)
        DeleteMsgPort(port);
    port = NULL;
    return !writer_error;
}
