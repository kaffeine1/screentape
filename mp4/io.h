/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What screentape-mp4 needs from the system: io_amiga.c, and io_host.c for the tests.
 * Everything else in this directory is portable and gives the same file everywhere. */
#ifndef IO_H
#define IO_H

#include <stdint.h>

struct File;

struct File *file_open(const char *name, int write);    /* NULL: file_error says why */
/* Bytes read, less at the end of the file. After an error file_error is set. */
uint32_t file_read(struct File *f, void *buf, uint32_t n);
void     file_write(struct File *f, const void *buf, uint32_t n);
void     file_seek(struct File *f, uint32_t pos);       /* from the start */
uint32_t file_size(struct File *f);
void     file_close(struct File *f);
int      file_same(const char *a, const char *b);       /* two names of one file */
void     file_delete(const char *name);
extern long file_error;         /* code of the first failure, or 0 */

void    *mem_get(uint32_t n);   /* cleared, or NULL */
void     mem_free(void *p);

int      stopped(void);         /* the user wants to stop */
uint32_t milliseconds(void);    /* any start */
/* How much is done, 0 to 100, and how long the rest will take. */
void     progress(uint32_t percent, uint32_t seconds_left);

#endif
