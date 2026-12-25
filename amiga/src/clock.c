#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include "btsrec.h"

struct Device *TimerBase;
ULONG clock_rate;

static struct timerequest req;
static struct EClockVal start;

BOOL clock_open(void)
{
    if (OpenDevice((CONST_STRPTR)"timer.device", UNIT_ECLOCK, (struct IORequest *)&req, 0))
        return FALSE;
    TimerBase = req.tr_node.io_Device;
    clock_start();
    return TRUE;
}

void clock_close(void)
{
    if (TimerBase) {
        CloseDevice((struct IORequest *)&req);
        TimerBase = NULL;
    }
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
