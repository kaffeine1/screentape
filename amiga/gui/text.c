/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The words of the window: English here, other languages in the catalogs, see catalogs/. */
#define WITH_TEXTS
#include <stddef.h>
#include "logic.h"

const char *(*translate)(enum Text id, const char *english_text);

const char *text_in_english(enum Text id)
{
    return english[id];
}

const char *text(enum Text id)
{
    return translate ? translate(id, english[id]) : english[id];
}
