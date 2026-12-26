/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What amiga.lib does on AmigaOS 3 is in exec.library and intuition.library here. This directory is searched first,
 * only for the build for AmigaOS 4. */
#ifndef PROTO_ALIB_H
#define PROTO_ALIB_H

#include <proto/exec.h>
#include <proto/intuition.h>
#include <utility/hooks.h>

/* There are no registers to turn into arguments. */
static inline ULONG HookEntry(struct Hook *h, APTR object, APTR message)
{
    return h->h_SubEntry(h, object, message);
}

#endif
