/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Runs screentape-rec in a process of our own, with RunCommand(). That way the process is known,
 * so that CTRL-C can be sent to it, and the return code arrives. */
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "gui.h"

#define OUTPUT      "T:ScreenTape.out"
#define STACK       16384
#define HIDE_TICKS  25          /* until our own window is gone from the picture */

ULONG engine_signal;

static struct MsgPort *port;
static struct Message ended;
static struct Process *volatile child;  /* NULL when it has ended; change under Forbid() */
static const char *program, *arguments;
static struct EngineEnd result;

static void run(void)
{
    BPTR out, old, seg;

    result.rc = -1;
    Delay(HIDE_TICKS);
    if (!(out = Open((CONST_STRPTR)OUTPUT, MODE_NEWFILE))) {
        result.error = IoErr();
        return;
    }
    old = SelectOutput(out);
    if ((seg = LoadSeg((CONST_STRPTR)program))) {
        SetProgramName((CONST_STRPTR)"screentape-rec");
        result.rc = RunCommand(seg, STACK, (CONST_STRPTR)arguments, strlen(arguments));
        if (result.rc == -1)    /* no memory for the stack */
            result.error = ERROR_NO_FREE_STORE;
        UnLoadSeg(seg);
    } else
        result.error = IoErr();
    SelectOutput(old);
    Close(out);
}

static void child_main(void)
{
    run();
    /* Until this process is gone nobody may remove its code: no Permit(). */
    Forbid();
    child = NULL;
    PutMsg(port, &ended);
}

BOOL engine_open(void)
{
    if (!(port = CreateMsgPort()))
        return FALSE;
    engine_signal = 1UL << port->mp_SigBit;
    return TRUE;
}

void engine_close(void)
{
    if (port)
        DeleteMsgPort(port);
    port = NULL;
}

const char *engine_find(void)
{
    static const char *const places[] = { "PROGDIR:screentape-rec", "C:screentape-rec" };
    BPTR lock;
    int i;

    for (i = 0; i < 2; i++)
        if ((lock = Lock((CONST_STRPTR)places[i], ACCESS_READ))) {
            UnLock(lock);
            return places[i];
        }
    return NULL;
}

BOOL engine_start(const char *prog, const char *args)
{
    program = prog;
    arguments = args;
    memset(&result, 0, sizeof(result));
    ended.mn_Length = sizeof(ended);
    Forbid();                   /* it must not end before child is set */
    child = CreateNewProcTags(NP_Entry, (ULONG)child_main, NP_Name, (ULONG)"screentape-rec",
                              NP_Cli, TRUE, NP_StackSize, 8192, NP_Priority, 0, TAG_DONE);
    Permit();
    return child != NULL;
}

void engine_stop(void)
{
    Forbid();
    if (child)
        Signal(&child->pr_Task, SIGBREAKF_CTRL_C);
    Permit();
}

BOOL engine_poll(struct EngineEnd *end)
{
    if (!GetMsg(port))
        return FALSE;
    *end = result;
    return TRUE;
}

void engine_output(char *buf, LONG size)
{
    BPTR f = Open((CONST_STRPTR)OUTPUT, MODE_OLDFILE);
    LONG n = 0;

    if (f) {
        n = Read(f, buf, size - 1);
        Close(f);
        DeleteFile((CONST_STRPTR)OUTPUT);
    }
    buf[n > 0 ? n : 0] = 0;
}
