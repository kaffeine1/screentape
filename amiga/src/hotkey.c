/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Commodity: a hotkey to start and stop, and control from Exchange. */
#include <libraries/commodities.h>
#include <proto/exec.h>
#include <proto/commodities.h>
#include <devices/inputevent.h>
#include <string.h>
#include "screentape.h"

#define EITHER   "amiga "       /* our own word: the left or the right Amiga key */
#define PRIORITY 100            /* before other commodities, which could take the key for themselves */

/* libnix opens and closes commodities.library. A CxBase of our own would be the same
 * variable, and clearing it makes libnix skip the libraries it closes after it. */
ULONG hotkey_signal;

static struct MsgPort *port;
static CxObj *broker;

/* One description, with CAPS LOCK on or off. */
static BOOL add_filter(const char *key)
{
    IX ix;
    CxObj *filter;

    memset(&ix, 0, sizeof(ix));
    ix.ix_Version = IX_VERSION;
    if (ParseIX((CONST_STRPTR)key, &ix))
        return FALSE;
    ix.ix_QualMask &= ~IEQUALIFIER_CAPSLOCK;
    ix.ix_Qualifier &= ~IEQUALIFIER_CAPSLOCK;
    filter = CxFilter(NULL);
    AttachCxObj(broker, filter);
    SetFilterIX(filter, &ix);
    AttachCxObj(filter, CxSender(port, 1));
    AttachCxObj(filter, CxTranslate(NULL));     /* the programs do not see the key */
    return !CxObjError(filter);
}

/* commodities.library has a word for each Amiga key, but none for both. In small letters, because
 * "R" would mean the key with SHIFT. */
static BOOL add_key(const char *key)
{
    static const char *const side[] = { "lcommand ", "rcommand " };
    char small[80], one[90];
    ULONG i;

    if (strlen(key) >= sizeof(small))
        return FALSE;
    for (i = 0; i <= strlen(key); i++)
        small[i] = key[i] >= 'A' && key[i] <= 'Z' ? key[i] + 32 : key[i];
    if (strncmp(small, EITHER, sizeof(EITHER) - 1))
        return add_filter(small);
    for (i = 0; i < 2; i++)
        if (!add_filter(strcat(strcpy(one, side[i]), small + sizeof(EITHER) - 1)))
            return FALSE;
    return TRUE;
}

const char *hotkey_open(const char *key)
{
    static struct NewBroker nb = {
        NB_VERSION, (STRPTR)"screentape-rec", (STRPTR)"screentape-rec", (STRPTR)"Records a window and AHI sound",
        NBU_UNIQUE, 0, PRIORITY, NULL, 0
    };

    if (!(port = CreateMsgPort()))
        return "not enough memory";
    nb.nb_Port = port;
    if (!(broker = CxBroker(&nb, NULL)))
        return "screentape-rec is running already";
    if (!add_key(key))
        return "HOTKEY is not a valid key, try for example \"amiga r\"";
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
