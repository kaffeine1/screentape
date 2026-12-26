/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The differences between AmigaOS 3 and AmigaOS 4 that the sources cannot hide. */
#ifndef SYSTEM_H
#define SYSTEM_H

#ifdef __amigaos4__
#include <proto/exec.h>
/* A library is called through an interface. The one is opened after the library, the other one
 * closed before it; both can be NULL. */
#define GET_INTERFACE(iface, base) \
    ((iface = (void *)GetInterface((struct Library *)(base), "main", 1, NULL)) != NULL)
#define DROP_INTERFACE(iface) (DropInterface((struct Interface *)(iface)), (void)(iface = NULL))
#define IN_REGISTER(type, name, reg) type name          /* of a function that the system calls */
#else
#define GET_INTERFACE(iface, base) 1
#define DROP_INTERFACE(iface)      ((void)0)
#define IN_REGISTER(type, name, reg) register type name __asm(reg)
#endif

#endif
