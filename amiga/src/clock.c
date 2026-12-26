/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include "screentape.h"

struct Device *TimerBase;
ULONG clock_rate, clock_signal;

static struct MsgPort *port;
static struct timerequest *req;
static struct EClockVal start;
static BOOL armed;

#ifdef __amigaos4__
/* ReadEClock() gives the timebase of the processor there: 33 MHz on a Pegasos, so 32 bits last
 * two minutes, and less elsewhere. Everybody else gets the EClock of an Amiga. */
#define RATE 709379UL
struct TimerIFace *ITimer;
static ULONG timebase;

/* In two steps: the product cannot overflow, and the result wraps like a counter. */
static ULONG elapsed(const struct EClockVal *e)
{
    unsigned long long n = ((unsigned long long)e->ev_hi << 32 | e->ev_lo)
                         - ((unsigned long long)start.ev_hi << 32 | start.ev_lo);

    return (ULONG)(n / timebase * RATE + n % timebase * RATE / timebase);
}
#endif

BOOL clock_open(void)
{
    if (!(port = CreateMsgPort())
        || !(req = (struct timerequest *)CreateIORequest(port, sizeof(*req)))
        || OpenDevice((CONST_STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)req, 0))
        return FALSE;
    TimerBase = req->tr_node.io_Device;
#ifdef __amigaos4__
    if (!(ITimer = (struct TimerIFace *)GetInterface((struct Library *)TimerBase, "main", 1, NULL)))
        return FALSE;
#endif
    clock_signal = 1UL << port->mp_SigBit;
    clock_start();
    return TRUE;
}

static void disarm(void)
{
    if (armed) {
        AbortIO((struct IORequest *)req);
        WaitIO((struct IORequest *)req);
        armed = FALSE;
    }
}

void clock_close(void)
{
    if (TimerBase) {
        disarm();
#ifdef __amigaos4__
        if (ITimer)
            DropInterface((struct Interface *)ITimer);
        ITimer = NULL;
#endif
        CloseDevice((struct IORequest *)req);
        TimerBase = NULL;
    }
    if (req)
        DeleteIORequest((struct IORequest *)req);
    if (port)
        DeleteMsgPort(port);
    req = NULL;
    port = NULL;
}

void clock_start(void)
{
#ifdef __amigaos4__
    timebase = ReadEClock(&start);
    clock_rate = RATE;
#else
    clock_rate = ReadEClock(&start);
#endif
}

/* The low half is enough: main.c limits a recording to one hour. */
ULONG clock_now(void)
{
    struct EClockVal e;
    ReadEClock(&e);
#ifdef __amigaos4__
    return elapsed(&e);
#else
    return e.ev_lo - start.ev_lo;
#endif
}

void clock_alarm(ULONG ticks)
{
    disarm();
    SetSignal(0, clock_signal);
    req->tr_node.io_Command = TR_ADDREQUEST;
    req->tr_time.tv_secs = ticks / clock_rate;
    /* rate/1000 is about 709 or 715: exact enough for the wait of one frame */
    req->tr_time.tv_micro = ticks % clock_rate * 1000 / (clock_rate / 1000);
    if (req->tr_time.tv_micro > 999999)
        req->tr_time.tv_micro = 999999;
    SendIO((struct IORequest *)req);
    armed = TRUE;
}
