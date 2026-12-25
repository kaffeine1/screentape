/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Commodity: a hotkey to start and stop, and control from Exchange. */
#include <libraries/commodities.h>
#include <proto/exec.h>
#include <proto/commodities.h>
#include "screentape.h"

/* libnix opens and closes commodities.library. A CxBase of our own would be the same
 * variable, and clearing it makes libnix skip the libraries it closes after it. */
ULONG hotkey_signal;

static struct MsgPort *port;
static CxObj *broker;

const char *hotkey_open(const char *key)
{
    static struct NewBroker nb = {
        NB_VERSION, (STRPTR)"screentape-rec", (STRPTR)"screentape-rec", (STRPTR)"Records a window and AHI sound",
        NBU_UNIQUE, 0, 0, NULL, 0
    };
    CxObj *filter;

    if (!(port = CreateMsgPort()))
        return "not enough memory";
    nb.nb_Port = port;
    if (!(broker = CxBroker(&nb, NULL)))
        return "screentape-rec is running already";
    filter = CxFilter((ULONG)key);
    AttachCxObj(broker, filter);
    AttachCxObj(filter, CxSender(port, 1));
    AttachCxObj(filter, CxTranslate(NULL));     /* the programs do not see the key */
    if (CxObjError(filter))
        return "HOTKEY is not a valid key, try for example \"ctrl alt r\"";
    ActivateCxObj(broker, TRUE);
    hotkey_signal = 1UL << port->mp_SigBit;
    return NULL;
}

int hotkey_poll(void)
{
    CxMsg *msg;
    int got = HOTKEY_NONE;

    while (port && (msg = (CxMsg *)GetMsg(port))) {
        ULONG type = CxMsgType(msg), id = CxMsgID(msg);
        ReplyMsg((struct Message *)msg);
        if (type == CXM_IEVENT && got != HOTKEY_QUIT)
            got = HOTKEY_PRESSED;
        else if (type == CXM_COMMAND)
            switch (id) {
            case CXCMD_DISABLE:
                ActivateCxObj(broker, FALSE);
                break;
            case CXCMD_ENABLE:
                ActivateCxObj(broker, TRUE);
                break;
            case CXCMD_KILL:
                got = HOTKEY_QUIT;
                break;
            }
    }
    return got;
}

void hotkey_close(void)
{
    struct Message *msg;

    if (broker)
        DeleteCxObjAll(broker);
    if (port) {
        while ((msg = GetMsg(port)))
            ReplyMsg(msg);
        DeleteMsgPort(port);
    }
    broker = NULL;
    port = NULL;
    hotkey_signal = 0;
}
