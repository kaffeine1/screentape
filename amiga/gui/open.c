/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Shows a drawer to the user: in Directory Opus if it runs in place of the Workbench, else in a
 * window of the Workbench. */
#include <dos/dos.h>
#include <exec/ports.h>
#include <rexx/errors.h>
#include <rexx/storage.h>
#include <workbench/workbench.h>
#include <proto/dos.h>
#include <proto/exec.h>
/* Names of our own: with the usual ones libnix would open both at the start, and need them. */
#define REXXSYSLIB_BASE_NAME rexx_base
#define WB_BASE_NAME         workbench_base
static struct Library *rexx_base, *workbench_base;
#include <proto/rexxsyslib.h>
#include <proto/wb.h>
#include <stdio.h>
#include <string.h>
#include "gui.h"

#define WB_MIN     44                   /* OpenWorkbenchObjectA() */
#define OPUS       "DOPUS.1"
#define PATH_ROOM  300
#define OPUS_TRIES 50                   /* times 1/50 s: it answers at once, or it is busy */

static BOOL on_workbench(const char *dir)
{
    static const struct TagItem tags[] = { { WBOPENA_Show, DDFLAGS_SHOWALL }, { TAG_DONE, 0 } };
    BOOL ok = FALSE;

    if ((workbench_base = OpenLibrary((CONST_STRPTR)"workbench.library", WB_MIN))) {
        ok = OpenWorkbenchObjectA((STRPTR)dir, (struct TagItem *)tags) != 0;
        CloseLibrary(workbench_base);
    }
    return ok;
}

/* Sends one ARexx command. If Opus does not answer soon, the message and its port stay with Opus, so
 * that the window does not hang; the next call takes them back. Until then the port must not signal
 * us: we may have ended when the answer comes.
 * The name goes without quotes: Opus takes the rest of the line, and quotes as part of the name. */
static BOOL in_opus(const char *dir)
{
    static struct MsgPort *reply;       /* stays if a message is still out */
    static char command[PATH_ROOM + 20];
    struct RexxMsg *m, *back = NULL;
    struct MsgPort *port;
    BOOL ok = FALSE;
    int i;

    if (!(rexx_base = OpenLibrary((CONST_STRPTR)"rexxsyslib.library", 0)))
        return FALSE;
    if (reply) {
        if (!(m = (struct RexxMsg *)GetMsg(reply))) {
            CloseLibrary(rexx_base);
            return FALSE;
        }
        DeleteArgstring((UBYTE *)m->rm_Args[0]);
        DeleteRexxMsg(m);
        reply->mp_Flags = PA_SIGNAL;    /* DeleteMsgPort() gives the signal back */
        DeleteMsgPort(reply);
    }
    if ((reply = CreateMsgPort()) && (m = CreateRexxMsg(reply, NULL, NULL))) {
        sprintf(command, "lister new %s", dir);
        if ((m->rm_Args[0] = (STRPTR)CreateArgstring((CONST_STRPTR)command, strlen(command)))) {
            m->rm_Action = RXCOMM;
            Forbid();
            if ((port = FindPort((CONST_STRPTR)OPUS)))
                PutMsg(port, (struct Message *)m);
            Permit();
            if (port) {
                for (i = 0; i < OPUS_TRIES && !(back = (struct RexxMsg *)GetMsg(reply)); i++)
                    Delay(1);
                if (!back) {
                    Forbid();
                    if (!(back = (struct RexxMsg *)GetMsg(reply)))
                        reply->mp_Flags = PA_IGNORE;
                    Permit();
                }
                if (!back) {            /* it will still open the drawer when it can */
                    CloseLibrary(rexx_base);
                    return TRUE;
                }
                ok = back->rm_Result1 == RC_OK;
            }
            DeleteArgstring((UBYTE *)m->rm_Args[0]);
        }
        DeleteRexxMsg(m);
    }
    if (reply)
        DeleteMsgPort(reply);
    reply = NULL;
    CloseLibrary(rexx_base);
    return ok;
}

BOOL open_drawer(const char *dir)
{
    char whole[PATH_ROOM];
    BPTR lock = Lock((CONST_STRPTR)dir, ACCESS_READ);
    BOOL ok;

    if (!lock)
        return FALSE;
    ok = NameFromLock(lock, (STRPTR)whole, sizeof(whole));
    UnLock(lock);
    return ok && (in_opus(whole) || on_workbench(whole));
}
