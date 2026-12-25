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

BOOL clock_open(void)
{
    if (!(port = CreateMsgPort())
        || !(req = (struct timerequest *)CreateIORequest(port, sizeof(*req)))
        || OpenDevice((CONST_STRPTR)"timer.device", UNIT_MICROHZ, (struct IORequest *)req, 0))
        return FALSE;
    TimerBase = req->tr_node.io_Device;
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
    clock_rate = ReadEClock(&start);
}

/* The low half is enough: main.c limits a recording to one hour. */
ULONG clock_now(void)
{
    struct EClockVal e;
    ReadEClock(&e);
    return e.ev_lo - start.ev_lo;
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
