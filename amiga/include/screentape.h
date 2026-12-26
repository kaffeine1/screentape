/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Interfaces between the modules of screentape-rec. */
#ifndef SCREENTAPE_H
#define SCREENTAPE_H

#include <exec/types.h>
#include <exec/devices.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include "ahireq.h"
#include "bts2.h"
#include "ring.h"

/* clock.c: one EClock for audio and video, and an alarm */
BOOL  clock_open(void);
void  clock_close(void);
void  clock_start(void);
ULONG clock_now(void);          /* ticks since clock_start() */
void  clock_alarm(ULONG ticks); /* sends clock_signal after this time */
extern ULONG clock_rate;        /* ticks per second */
extern ULONG clock_signal;      /* signal mask */

/* patch.c: hook on BeginIO() of a device */
typedef void (*PatchHook)(struct AHIRequest *);     /* argument on the stack */
enum { PATCH_OK, PATCH_BUSY, PATCH_NOMEM, PATCH_CONFUSED,
       PATCH_FOREIGN };         /* AmigaOS 4: a 68k ahi.device, or a protected one */

int  patch_install(struct Device *dev, PatchHook hook);
/* Stops new calls to the hook and waits for the running ones, at most ticks/50
 * seconds. TRUE when no task is inside the hook any more. */
BOOL patch_drain(ULONG ticks);
/* Takes the patch out. FALSE if another program patched after us: then a small
 * pass-through stays in memory and the next run uses it again.
 * Call only after patch_drain() returned TRUE. */
BOOL patch_remove(void);

/* Memory for a ring: other tasks write to it, partly under Disable(), so it must never be paged
 * out. On AmigaOS 4 MEMF_SHARED is locked by default; MEMF_PUBLIC would also ask for contiguous
 * physical memory. */
#ifdef __amigaos4__
#define ring_memory(bytes) AllocVecTags(bytes, AVT_Type, MEMF_SHARED, AVT_ClearWithValue, 0, TAG_DONE)
#else
#define ring_memory(bytes) AllocVec(bytes, MEMF_FAST | MEMF_PUBLIC | MEMF_CLEAR)
#endif

/* audio.c */
extern struct ring audio_ring;
extern ULONG audio_blocks;
BOOL audio_open(ULONG bytes);   /* opens ahi.device, allocates the ring */
int  audio_start(void);         /* returns a PATCH_ code */
void audio_close(void);

/* video.c */
struct Source {                 /* what to record; all zero: the whole screen */
    const char *pubscreen;      /* NULL: the default public screen */
    const char *window;         /* AmigaDOS pattern for the title, or NULL */
    LONG left, top;             /* area on the screen, when there is no window */
    LONG width, height;         /* 0: up to the edge */
};
struct Video {
    struct Screen *screen;
    struct Window *window;      /* only compared, never read outside LockIBase() */
    LONG  x, y;                 /* place on the screen, can be partly outside */
    WORD  w, h;                 /* fixed for the whole recording */
    UBYTE *cur, *prev;
    ULONG size, frame_max;
    ULONG frames, lost;         /* taken, and skipped because the ring was full */
};
extern struct ring video_ring;
const char *video_open(struct Video *v, const struct Source *src, ULONG bytes); /* NULL or error */
BOOL video_frame(struct Video *v);      /* FALSE when the window has been closed */
void video_close(struct Video *v);

/* hotkey.c */
enum { HOTKEY_NONE, HOTKEY_PRESSED, HOTKEY_QUIT };
extern ULONG hotkey_signal;     /* signal mask, 0 without a hotkey */
const char *hotkey_open(const char *key);       /* NULL or error */
int  hotkey_poll(void);
void hotkey_close(void);

/* writer.c: writes the rings to the file while recording goes on */
extern ULONG writer_signal;     /* signal mask, 0 when no write is running */
extern LONG  writer_error;      /* IoErr() code of the first failure, or 0 */
extern ULONG writer_bytes;
BOOL writer_open(const char *name, const UBYTE *head, ULONG len);
void writer_poll(void);         /* takes a finished write, starts the next one */
void writer_flush(void);        /* waits until all finished chunks are written */
BOOL writer_close(const UBYTE *tail, ULONG len);

#endif
