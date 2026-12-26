/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* AmigaOS 4: programs must not send packets to a filesystem themselves any more, and Write() runs the
 * filesystem in the process that calls it. So a process of ours takes the packets that writer.c sends,
 * and it is the one that waits for the disk. */
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <exec/tasks.h>

static struct DeathMessage gone;        /* dos.library sends it when the process does not run our code any more */
static struct DosPacket *hello;         /* goes out when the process starts, and back to end it */
static struct MsgPort *server, *back;
static BPTR out;

static int32 serve(void)
{
    /* Not pr_MsgPort: Write() waits there for the answer of an old filesystem, and would take our packets. */
    struct MsgPort *port = CreateMsgPort();
    struct Message *msg;
    BOOL end = !port;

    hello->dp_Res1 = (LONG)port;
    PutMsg(back, hello->dp_Link);
    while (!end) {
        WaitPort(port);
        while (!end && (msg = GetMsg(port))) {
            struct DosPacket *pkt = (struct DosPacket *)msg->mn_Node.ln_Name;

            if (pkt == hello)
                end = TRUE;
            else {
                pkt->dp_Res1 = Write(out, (APTR)pkt->dp_Arg2, pkt->dp_Arg3);
                pkt->dp_Res2 = pkt->dp_Res1 == pkt->dp_Arg3 ? 0 : IoErr();
                ReplyMsg(msg);
            }
        }
    }
    if (port)
        DeleteMsgPort(port);
    return RETURN_OK;
}

/* NP_Child is not enough: it keeps the code of a process that ends, not that of a program that a Shell or
 * our window ran with RunCommand() and unloads as soon as it is back. */
static void wait_gone(void)
{
    WaitPort(back);
    GetMsg(back);
}

struct MsgPort *disk_open(BPTR file, struct MsgPort *reply)
{
    out = file;
    back = reply;
    if (!(hello = AllocDosObject(DOS_STDPKT, NULL)))
        return NULL;
    gone.dm_Msg.mn_ReplyPort = reply;
    gone.dm_Msg.mn_Length = sizeof(gone);
    if (CreateNewProcTags(NP_Start, (ULONG)serve, NP_Name, (ULONG)"screentape-rec disk",
                          NP_Child, TRUE, NP_NotifyOnDeathMessage, (ULONG)&gone,
                          /* above the recorder: it mostly waits, and must not be late when frames are slow */
                          NP_Priority, FindTask(NULL)->tc_Node.ln_Pri + 1,
                          NP_StackSize, 65536,          /* the filesystem runs on it */
                          NP_WindowPtr, -1,             /* a full disk is an error, not a question */
                          TAG_DONE)) {
        WaitPort(reply);
        GetMsg(reply);
        if (!(server = (struct MsgPort *)hello->dp_Res1))
            wait_gone();
    }
    if (!server) {
        FreeDosObject(DOS_STDPKT, hello);
        hello = NULL;
    }
    return server;
}

void disk_close(void)
{
    if (!server)
        return;
    SendPkt(hello, server, back);
    wait_gone();
    FreeDosObject(DOS_STDPKT, hello);
    hello = NULL;
    server = NULL;
}
