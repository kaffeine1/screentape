/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "logic.h"
#include "bts2.h"
#include <string.h>

#define PATTERN_MAX 120         /* video.c has 256 bytes for the parsed pattern: 2 * n + 2 */

/* ---- text buffers that never overflow ---- */

struct Out {
    char *p, *end;              /* end: the last byte, kept for the 0 */
    int full;
};

static void put_char(struct Out *o, char c)
{
    if (o->p < o->end)
        *o->p++ = c;
    else
        o->full = 1;
    *o->p = 0;
}

static void put_text(struct Out *o, const char *s)
{
    while (*s)
        put_char(o, *s++);
}

static void put_number(struct Out *o, uint32_t n)
{
    char digits[11], *d = digits + 10;

    *d = 0;
    do
        *--d = (char)('0' + n % 10);
    while (n /= 10);
    put_text(o, d);
}

static struct Out out_open(char *buf, uint32_t size)
{
    struct Out o;

    o.p = buf;
    o.end = buf + size - 1;
    o.full = 0;
    *buf = 0;
    return o;
}

/* ---- file names ---- */

static int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static int is_plain(char c)
{
    return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* Only characters that no filesystem refuses, on the Amiga or on the computer that
 * makes the video. Everything else becomes one '-'. */
void title_to_name(char *out, const char *title)
{
    uint32_t n = 0;

    for (; *title && n < NAME_MAX_LEN; title++)
        if (is_plain(*title))
            out[n++] = *title;
        else if (n && out[n - 1] != '-')
            out[n++] = '-';
    while (n && out[n - 1] == '-')
        n--;
    out[n] = 0;
}

void strip_number(char *name)
{
    uint32_t n = strlen(name), i = n;

    while (i && is_digit(name[i - 1]))
        i--;
    if (i > 1 && n - i >= 2 && name[i - 1] == '-')
        name[i - 1] = 0;
}

static int ends_with(const char *name, const char *suffix)      /* .xyz in small letters */
{
    uint32_t n = strlen(name), i;

    if (n < 4 || name[n - 4] != '.')
        return 0;
    for (i = 1; i < 4; i++)
        if ((name[n - 4 + i] | 32) != (suffix[i] | 32))
            return 0;
    return 1;
}

static int has_suffix(const char *name)
{
    return ends_with(name, ".dat");
}

void next_base(char *name, int typed)
{
    if (has_suffix(name))
        name[strlen(name) - 4] = 0;
    if (!typed)
        strip_number(name);
}

void add_suffix(char *name, uint32_t size)
{
    if (!has_suffix(name) && strlen(name) + 5 <= size)
        strcat(name, ".dat");
}

#define LONGEST_PATH 512
#define FILE_MAX 30             /* characters in a name on old filesystems */

int video_name(char *out, uint32_t size, const char *recording, uint32_t n)
{
    struct Out o = out_open(out, size);
    uint32_t len = strlen(recording), start = len, room = FILE_MAX - 4, k;

    while (start && recording[start - 1] != '/' && recording[start - 1] != ':')
        start--;
    if (has_suffix(recording + start))
        len -= 4;
    if (n > 1)
        for (room -= 2, k = n; k > 9; k /= 10)
            room--;
    /* a name that is longer already comes from a filesystem that can do that */
    if (n > 1 && len - start > room && strlen(recording + start) <= FILE_MAX)
        len = start + room;
    for (k = 0; k < len; k++)
        put_char(&o, recording[k]);
    if (n > 1) {
        put_char(&o, '-');
        put_number(&o, n);
    }
    put_text(&o, ".mp4");
    return !o.full;
}

int recording_name(char *out, uint32_t size, const char *file, uint32_t n)
{
    struct Out o = out_open(out, size);
    uint32_t len = strlen(file), k;

    if (!ends_with(file, ".mp4")) {
        put_text(&o, file);
        return n == 1 && !o.full;
    }
    len -= 4;
    if (n == 2) {                       /* the number that video_name() can have added, 2 or more */
        for (k = len; k && is_digit(file[k - 1]); k--)
            ;
        if (k == len || file[k] == '0' || (len - k == 1 && file[k] == '1') || k < 2 || file[k - 1] != '-'
            || file[k - 2] == '/' || file[k - 2] == ':')
            return 0;
        len = k - 1;
    }
    for (k = 0; k < len; k++)
        put_char(&o, file[k]);
    put_text(&o, ".dat");
    return n <= 2 && !o.full;
}

int is_video_of(const char *file, const char *recording)
{
    char name[LONGEST_PATH];
    uint32_t len = strlen(file), k, n = 0;

    if (!has_suffix(recording) || !ends_with(file, ".mp4"))
        return 0;
    for (k = len - 4; k && is_digit(file[k - 1]); k--)
        ;
    for (; is_digit(file[k]) && n < 100000; k++)
        n = n * 10 + (uint32_t)(file[k] - '0');
    if (n < 2 || !video_name(name, sizeof(name), recording, n) || strlen(name) != len)
        return 0;
    for (k = 0; k < len; k++)           /* the filesystems do not look at the case either */
        if (file[k] != name[k] && ((file[k] | 32) != (name[k] | 32) || (file[k] | 32) < 'a' || (file[k] | 32) > 'z'))
            return 0;
    return 1;
}

/* ---- areas ---- */

static int clamp(int n, int size)
{
    return n < 0 ? 0 : n >= size ? size - 1 : n;
}

int area_between(struct Area *a, int x1, int y1, int x2, int y2, int width, int height)
{
    x1 = clamp(x1, width);
    x2 = clamp(x2, width);
    y1 = clamp(y1, height);
    y2 = clamp(y2, height);
    a->left = x1 < x2 ? x1 : x2;
    a->top = y1 < y2 ? y1 : y2;
    a->width = (x1 < x2 ? x2 - x1 : x1 - x2) + 1;
    a->height = (y1 < y2 ? y2 - y1 : y1 - y2) + 1;
    return (a->width >= AREA_MIN || a->height >= AREA_MIN) && a->width >= AREA_THIN && a->height >= AREA_THIN;
}

int area_fits(const struct Area *a, int width, int height)
{
    return !a->width || (a->left + a->width <= width && a->top + a->height <= height);
}

/* ---- arguments ---- */

/* Inside quotes ReadArgs() takes '*' as an escape. */
static void put_quoted(struct Out *o, char c)
{
    if (c == '"' || c == '*')
        put_char(o, '*');
    put_char(o, c);
}

int make_command(char *out, uint32_t size, const char *file, uint32_t secs, uint32_t fps,
                 const char *title, const struct Area *area, const char *hotkey)
{
    struct Out o = out_open(out, size);
    uint32_t used = 0;

    put_char(&o, '"');
    while (*file)
        put_quoted(&o, *file++);
    put_text(&o, "\" ");
    put_number(&o, secs);
    put_char(&o, ' ');
    put_number(&o, fps);
    if (title) {
        put_text(&o, " WINDOW \"");
        for (; *title; title++) {
            char c = *title;
            int special = strchr("#?()|~[]%'*", c) != 0;
            if (is_digit(c) && used + 2 <= PATTERN_MAX) {
                while (is_digit(title[1]))
                    title++;
                put_text(&o, "#?");
                used += 2;
                continue;
            }
            if (used + 1 + special > PATTERN_MAX) {     /* the rest can be anything */
                put_text(&o, "#?");
                break;
            }
            if ((unsigned char)c < 32) {        /* cannot be written in a command line */
                put_char(&o, '?');
                used++;
                continue;
            }
            if (special)
                put_char(&o, '\'');
            put_quoted(&o, c);
            used += 1 + special;
        }
        put_char(&o, '"');
    } else if (area) {
        put_text(&o, " LEFT ");
        put_number(&o, area->left);
        put_text(&o, " TOP ");
        put_number(&o, area->top);
        put_text(&o, " WIDTH ");
        put_number(&o, area->width);
        put_text(&o, " HEIGHT ");
        put_number(&o, area->height);
    }
    put_text(&o, " HOTKEY \"");
    put_text(&o, hotkey);
    put_char(&o, '"');
    put_char(&o, '\n');
    return !o.full;
}

int make_video_command(char *out, uint32_t size, const char *from, const char *to)
{
    struct Out o = out_open(out, size);

    put_char(&o, '"');
    while (*from)
        put_quoted(&o, *from++);
    put_text(&o, "\" TO \"");
    while (*to)
        put_quoted(&o, *to++);
    put_text(&o, "\"\n");
    return !o.full;
}

/* ---- the result ---- */

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

int read_result(struct Result *r, const uint8_t head[32], const uint8_t tail[32])
{
    uint32_t rate = get32(head + 16);

    if (get32(head) != 0x42545332UL || !rate
        || get32(tail) != BTS_DONE || get32(tail + 4) != BTS_DONE_SIZE)
        return 0;
    r->seconds = (get32(tail + 8) + rate / 2) / rate;
    r->frames = get32(tail + 12);
    r->frames_lost = get32(tail + 16);
    r->blocks = get32(tail + 20);
    r->blocks_lost = get32(tail + 24);
    return 1;
}

#define PREFIX 16               /* "screentape-rec: ", "screentape-mp4: " */

/* These are in the summary already, or are no news. */
static int is_noise(const char *line, uint32_t len)
{
    static const char *const known[] = {
        "screentape-rec: stopped", "screentape-rec: lost ", " audio blocks, buffers used up to ",
        " s, worst frame ", " pictures, "
    };
    uint32_t i, k, n;

    for (k = 0; k < sizeof(known) / sizeof(*known); k++) {
        n = strlen(known[k]);
        if (k < 2) {
            if (len >= n && !memcmp(line, known[k], n))
                return 1;
        } else
            for (i = 0; i + n <= len; i++)
                if (!memcmp(line + i, known[k], n))
                    return 1;
    }
    return 0;
}

int was_cut_short(const char *printed)
{
    return strstr(printed, "the recording stops there") != NULL;
}

void make_report(char *out, uint32_t size, const char *printed)
{
    struct Out o = out_open(out, size);
    uint32_t len, i;

    for (; *printed; printed += len + (printed[len] != 0)) {
        const char *line = printed;
        uint32_t n;

        for (len = 0; line[len] && line[len] != '\n'; len++)
            ;
        if (!len || is_noise(line, len))
            continue;
        if (o.p > out)
            put_char(&o, '\n');
        n = len;
        if (n > PREFIX && (!memcmp(line, "screentape-rec: ", PREFIX) || !memcmp(line, "screentape-mp4: ", PREFIX))) {
            line += PREFIX;
            n -= PREFIX;
        }
        /* Our programs speak English. tests/test_gui.py checks that no message is missing. */
        for (i = FIRST_MESSAGE; i < TEXTS; i++)
            if (strlen(text_in_english((enum Text)i)) == n && !memcmp(text_in_english((enum Text)i), line, n))
                break;
        if (i < TEXTS)
            put_text(&o, text((enum Text)i));
        else
            while (n--)
                put_char(&o, *line++);
    }
}
