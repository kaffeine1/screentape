/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The real capture() and writer.c on a clock and a disk that are only numbers.
 * test_capture.py takes them out of the sources, without the #include lines.
 *
 * capture_sim FRAME_MS FRAME_KB DISK_KB_PER_S AUDIO SECONDS DISK_SIZE
 * prints: frames, lost frames, lost audio blocks, times that capture() slept, largest
 * write, error, size of the file, and how much of it is what was sent, in order */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bytes.h"
#include "ring.h"

typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint8_t UBYTE;
typedef int BOOL;
typedef const char *CONST_STRPTR;
#define TRUE 1
#define FALSE 0

void ring_test_lock(void) {}
void ring_test_unlock(void) {}

/* ---- time: frames take some, sound arrives, the disk finishes ---- */
#define RATE   709379
#define AUDIO  4096             /* bytes in a block, 44.1 kHz 16 bit stereo */
#define FRAME_MAX (1280 * 720 * 3 + 720 * 8 + 8)

static struct ring audio_ring, video_ring;
static double now, next_audio, alarm_at, frame_s, disk_rate;
static ULONG frame_bytes;
static int with_audio;

static void advance(double t)
{
    if (t > now)
        now = t;
    for (; with_audio && next_audio <= now; next_audio += AUDIO / 4 / 44100.0) {
        UBYTE *p = ring_reserve(&audio_ring, 32 + AUDIO);
        if (p)
            ring_commit(p, 1);
    }
}

/* ---- dos.library and exec.library, as much as writer.c needs ---- */
struct MsgPort { int mp_SigBit; };
struct Message { struct { char *ln_Name; } mn_Node; };
struct DosPacket { long dp_Type, dp_Arg1, dp_Arg2, dp_Arg3, dp_Res1, dp_Res2; };
struct StandardPacket { struct Message msg; struct DosPacket pkt; double done; };
struct FileHandle { void *fh_Type; long fh_Arg1; };
typedef struct FileHandle *BPTR;
#define BADDR(x) (x)
#define ERROR_NO_FREE_STORE 103
#define ERROR_DISK_FULL 221
#define DOS_STDPKT 0
#define MODE_NEWFILE 0
#define ACTION_WRITE 87
#define OFFSET_BEGINNING (-1)
#define QUEUE 64

static struct MsgPort the_port = { 1 };
static struct FileHandle the_file = { &the_file, 0 };
static struct StandardPacket *queue[QUEUE];     /* at the filesystem, in order */
static unsigned q_in, q_out;
static double disk_free;                        /* when the last one is done */
static ULONG disk_size, file_size, right_size, largest;
static uint64_t sent_bytes;                     /* the stream, also what did not fit */

#define CreateMsgPort()       (&the_port)
#define DeleteMsgPort(p)      ((void)(p))
#define FreeDosObject(t, p)   free((char *)(p) - offsetof(struct StandardPacket, pkt))
#define Open(n, m)            (&the_file)
#define Close(f)              1
#define IoErr()               0
#define SetFileSize(f, n, m)  (file_size = (n), right_size = right_size < (n) ? right_size : (n))

static struct DosPacket *AllocDosObject(int type, void *tags)
{
    struct StandardPacket *sp = calloc(1, sizeof(*sp));
    (void)type; (void)tags;
    sp->msg.mn_Node.ln_Name = (char *)&sp->pkt;
    return &sp->pkt;
}
static LONG Write(BPTR f, const void *b, ULONG n)
{
    ULONG fits = file_size + n <= disk_size ? n : 0;    /* a small one can still fit later */
    (void)f; (void)b;
    if (fits && sent_bytes == file_size)
        right_size = file_size + n;
    file_size += fits;
    sent_bytes += n;
    return fits ? (LONG)n : -1;
}
static void SendPkt(struct DosPacket *p, void *type, struct MsgPort *port)
{
    struct StandardPacket *sp = (void *)((char *)p - offsetof(struct StandardPacket, pkt));
    (void)type; (void)port;
    if (disk_free < now)
        disk_free = now;
    sp->done = disk_free += p->dp_Arg3 / disk_rate;
    p->dp_Res1 = Write(0, 0, p->dp_Arg3);
    p->dp_Res2 = p->dp_Res1 < 0 ? ERROR_DISK_FULL : 0;
    if ((ULONG)p->dp_Arg3 > largest)
        largest = p->dp_Arg3;
    queue[q_in++ % QUEUE] = sp;
}
static struct Message *GetMsg(struct MsgPort *port)
{
    (void)port;
    if (q_in == q_out || queue[q_out % QUEUE]->done > now)
        return 0;
    return &queue[q_out++ % QUEUE]->msg;
}
static void WaitPort(struct MsgPort *port) { (void)port; advance(queue[q_out % QUEUE]->done); }

#include "writer.inc"

/* ---- what capture() calls ---- */
struct Video { ULONG frames, lost; int w, h; };
static struct Video video;
static ULONG clock_rate = RATE, clock_signal = 1, hotkey_signal, sleeps;
#define SIGBREAKF_CTRL_C 4096
#define SetSignal(a, b) ((void)0)
#define Printf(...)     ((void)worst)
#define say(s)          ((void)0)
#define stopped()       0

static ULONG clock_now(void) { return (ULONG)(now * RATE); }
static void clock_alarm(ULONG ticks) { alarm_at = now + (double)ticks / RATE; }
static ULONG Wait(ULONG mask)
{
    (void)mask;
    sleeps++;
    advance(q_in != q_out && queue[q_out % QUEUE]->done < alarm_at ? queue[q_out % QUEUE]->done
                                                                   : alarm_at);
    return 1;
}
static BOOL video_frame(struct Video *v)
{
    UBYTE *p = ring_reserve(&video_ring, FRAME_MAX);
    if (!p) {
        v->lost++;
        return TRUE;
    }
    advance(now + frame_s);
    v->frames++;
    ring_shrink(&video_ring, p, frame_bytes);
    ring_commit(p, 2);
    return TRUE;
}

#include "capture.inc"

int main(int argc, char **argv)
{
    UBYTE head[32];
    if (argc != 7)
        return 1;
    frame_s = atof(argv[1]) / 1000;
    frame_bytes = atoi(argv[2]) * 1024;
    disk_rate = atof(argv[3]) * 1024;
    with_audio = atoi(argv[4]);
    disk_size = strtoul(argv[6], 0, 10);
    ring_init(&audio_ring, calloc(1, 1 << 20), 1 << 20);
    ring_init(&video_ring, calloc(3, FRAME_MAX), 3 * FRAME_MAX);
    writer_open("", head, sizeof(head));
    capture(atoi(argv[5]), 20);
    writer_flush();
    writer_close(head, sizeof(head));
    printf("%u %u %u %u %u %d %u %u\n", video.frames, video.lost, audio_ring.lost, sleeps,
           largest, writer_error, file_size, right_size);
    return 0;
}
