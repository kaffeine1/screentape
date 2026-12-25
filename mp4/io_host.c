/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* screentape-mp4 for the computer where the tests run. Not in the package.
 *   screentape-mp4 FROM TO
 *   screentape-mp4 -pcm RATE CHANNELS FROM TO     only the sound, for tests/test_mp4.py */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "mix.h"
#include "movie.h"

struct File { FILE *f; };

long file_error;
static long stop_after = -1;            /* STOP_AFTER: like CTRL-C at the nth question */

struct File *file_open(const char *name, int write)
{
    struct File *f = malloc(sizeof(*f));

    if (f && !(f->f = fopen(name, write ? "wb" : "rb"))) {
        file_error = errno;
        free(f);
        f = NULL;
    }
    return f;
}

uint32_t file_read(struct File *f, void *buf, uint32_t n)
{
    uint32_t got = (uint32_t)fread(buf, 1, n, f->f);

    if (ferror(f->f) && !file_error)
        file_error = EIO;
    return got;
}

void file_write(struct File *f, const void *buf, uint32_t n)
{
    if (!file_error && fwrite(buf, 1, n, f->f) != n)
        file_error = errno ? errno : EIO;
}

void file_seek(struct File *f, uint32_t pos)
{
    if (fseek(f->f, pos, SEEK_SET) && !file_error)
        file_error = errno;
}

uint32_t file_size(struct File *f)
{
    struct stat s;

    return fstat(fileno(f->f), &s) ? 0 : (uint32_t)s.st_size;
}

void file_close(struct File *f)
{
    if (fclose(f->f) && !file_error)
        file_error = errno;
    free(f);
}

int file_same(const char *a, const char *b)
{
    struct stat x, y;

    return !stat(a, &x) && !stat(b, &y) && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

void file_delete(const char *name) { remove(name); }
void *mem_get(uint32_t n) { return calloc(1, n); }
void mem_free(void *p) { free(p); }
int stopped(void) { return stop_after >= 0 && !stop_after--; }
uint32_t milliseconds(void) { return (uint32_t)(clock() / (CLOCKS_PER_SEC / 1000)); }

void progress(uint32_t percent, uint32_t left)
{
    if (getenv("SHOW_PROGRESS"))
        printf("%u %d\n", percent, (int)left);
}

static enum Error write_pcm(char **arg)
{
    static int16_t pcm[MIX_PIECE * 2];
    struct Recording r;
    struct Mixer m;
    FILE *f = fopen(arg[3], "wb");
    enum Error e;

    memset(&m, 0, sizeof(m));
    if (!f)
        return E_FILE;
    if (!(e = recording_open(&r, arg[2])) && !(e = segments_make(&m, &r))
        && !(e = mixer_open(&m, atoi(arg[0]), atoi(arg[1]))))
        while (!e && m.channels && m.at < m.total) {
            uint32_t n = m.total - m.at < MIX_PIECE ? m.total - m.at : MIX_PIECE;

            if (!(e = mixer_read(&m, pcm, n)))
                fwrite(pcm, 2 * m.channels, n, f);
        }
    printf("duration %.6f, %u segments, %u Hz, %u channels\n", r.duration, m.seg_count, m.rate, m.channels);
    mixer_close(&m);
    recording_close(&r);
    fclose(f);
    return e;
}

int main(int argc, char **argv)
{
    struct Summary s;
    enum Error e;

    if (getenv("STOP_AFTER"))
        stop_after = atol(getenv("STOP_AFTER"));
    if (argc == 6 && !strcmp(argv[1], "-pcm"))
        e = write_pcm(argv + 2);
    else if (argc == 3) {
        if (!(e = movie_make(argv[1], argv[2], &s)))
            printf("%s: %u s, %u pictures, %s, %u KB\n", argv[2], s.seconds, s.pictures,
                   s.sound ? "with sound" : "no sound", s.bytes / 1024);
    } else {
        fprintf(stderr, "usage: screentape-mp4 FROM TO\n");
        return 2;
    }
    if (e)
        fprintf(stderr, "screentape-mp4: %s%s%s\n", movie_error(e), file_error ? ": " : "",
                file_error ? strerror((int)file_error) : "");
    return e != OK;
}
