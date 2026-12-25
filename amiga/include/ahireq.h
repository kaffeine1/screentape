/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The part of devices/ahi.h that screentape-rec needs: the toolchain has no AHI SDK. */
#ifndef AHIREQ_H
#define AHIREQ_H

#include <exec/io.h>

#define AHI_NO_UNIT 255

struct AHIRequest {
    struct IOStdReq ahir_Std;
    UWORD ahir_Version;
    UWORD ahir_Pad1;
    ULONG ahir_Private[2];
    ULONG ahir_Type;
    ULONG ahir_Frequency;
    LONG  ahir_Volume;          /* Fixed 16.16 */
    LONG  ahir_Position;
    struct AHIRequest *ahir_Link;
};

#endif
