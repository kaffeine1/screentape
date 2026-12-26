/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Runs screentape-rec or screentape-mp4 in a process of our own, with RunCommand(). That way the process is known,
 * so that CTRL-C can be sent to it, and the return code arrives. */
#include <dos/dostags.h>
#include <proto/alib.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "gui.h"
#include "progress.h"

#define OUTPUT      "T:ScreenTape.out"
#define STACK       16384
#define HIDE_TICKS  25          /* until our own window is gone from the picture */

ULONG engine_signal;

static struct MsgPort *port;
#ifdef __amigaos4__
static struct DeathMessage ended;       /* dos.library sends it when our code is not running any more */
#define CHILD_STACK 65536               /* a filesystem can run on the stack of its caller */
#else
static struct Message ended;
#define CHILD_STACK 8192
#endif
static struct Process *volatile child;  /* NULL when it has ended; change under Forbid() */
static struct Progress progress;        /* public: screentape-mp4 writes there */
static const char *program, *arguments;
static BOOL hide;
static struct EngineEnd result;

static void run(void)
{
    BPTR out, old, seg;

    result.rc = -1;
    if (hide)
        Delay(HIDE_TICKS);
    if (!(out = Open((CONST_STRPTR)OUTPUT, MODE_NEWFILE))) {
        result.error = IoErr();
        return;
    }
    old = SelectOutput(out);
    if ((seg = LoadSeg((CONST_STRPTR)program))) {
        SetProgramName(FilePart((CONST_STRPTR)program));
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
#ifdef __amigaos4__
    Permit();
#else
    PutMsg(port, &ended);
#endif
}

BOOL engine_open(void)
{
    if (!(port = CreateMsgPort()))
        return FALSE;
    engine_signal = 1UL << port->mp_SigBit;
    progress.port.mp_Node.ln_Type = NT_MSGPORT;
    progress.port.mp_Node.ln_Name = PROGRESS_PORT;
    progress.port.mp_Flags = PA_IGNORE;
    NewList(&progress.port.mp_MsgList);
    AddPort(&progress.port);
    return TRUE;
}

void engine_close(void)
{
    if (port) {
        RemPort(&progress.port);
        DeleteMsgPort(port);
    }
    port = NULL;
}

const char *engine_find(enum Program p)
{
    static const char *const names[][2] = {
        { "PROGDIR:screentape-rec", "C:screentape-rec" }, { "PROGDIR:screentape-mp4", "C:screentape-mp4" }
    };
    const char *const *places = names[p];
    BPTR lock;
    int i;

    for (i = 0; i < 2; i++)
        if ((lock = Lock((CONST_STRPTR)places[i], ACCESS_READ))) {
            UnLock(lock);
            return places[i];
        }
    return NULL;
}

BOOL engine_start(enum Program p, const char *prog, const char *args)
{
    program = prog;
    arguments = args;
    hide = p == RECORDER;
    progress.percent = 0;
    progress.left = PROGRESS_UNKNOWN;
    memset(&result, 0, sizeof(result));
#ifdef __amigaos4__
    ended.dm_Msg.mn_ReplyPort = port;
    ended.dm_Msg.mn_Length = sizeof(ended);
#else
    ended.mn_Length = sizeof(ended);
#endif
    Forbid();                   /* it must not end before child is set */
    child = CreateNewProcTags(NP_Entry, (ULONG)child_main, NP_Name, (ULONG)FilePart((CONST_STRPTR)prog),
                              NP_Cli, TRUE, NP_StackSize, CHILD_STACK,
                              /* a video takes long: the Amiga stays free for other work */
                              NP_Priority, p == RECORDER ? 0 : -1,
#ifdef __amigaos4__
                              NP_Child, TRUE, NP_NotifyOnDeathMessage, (ULONG)&ended,
#endif
                              TAG_DONE);
    progress.worker = child ? &child->pr_Task : NULL;
    Permit();
    return child != NULL;
}

ULONG engine_progress(ULONG *left)
{
    *left = progress.left;
    return progress.percent;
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
#ifdef __amigaos4__
    /* CreateNewProcTags() may break Forbid(): the process can be over before child was set. */
    child = NULL;
#endif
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
