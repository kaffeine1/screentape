/* Interfaces between the modules of btsrec. */
#ifndef BTSREC_H
#define BTSREC_H

#include <exec/types.h>
#include <exec/devices.h>
#include <intuition/intuition.h>
#include "ahireq.h"
#include "bts1.h"

/* clock.c: one EClock for audio and video */
BOOL  clock_open(void);
void  clock_close(void);
void  clock_start(void);
ULONG clock_now(void);          /* ticks since clock_start() */
extern ULONG clock_rate;        /* ticks per second */

/* patch.c: hook on BeginIO() of a device */
typedef void (*PatchHook)(struct AHIRequest *);     /* argument on the stack */
enum { PATCH_OK, PATCH_BUSY, PATCH_NOMEM, PATCH_CONFUSED };

int  patch_install(struct Device *dev, PatchHook hook);
/* Stops new calls to the hook and waits for the running ones, at most ticks/50
 * seconds. TRUE when no task is inside the hook any more. */
BOOL patch_drain(ULONG ticks);
/* Takes the patch out. FALSE if another program patched after us: then a small
 * pass-through stays in memory and the next run uses it again.
 * Call only after patch_drain() returned TRUE. */
BOOL patch_remove(void);

/* audio.c */
extern struct bts_audio audio;
BOOL audio_open(ULONG bytes);   /* opens ahi.device, allocates the buffer */
int  audio_start(void);         /* returns a PATCH_ code */
void audio_close(void);

/* video.c */
struct Video {
    struct Screen *screen;
    WORD  x, y, w, h;
    UBYTE *buf, *cur, *prev;
    ULONG cap, used, frames, frame_max;
};
const char *video_open(struct Video *v, const char *title, ULONG bytes); /* NULL or error */
BOOL video_full(const struct Video *v);
void video_frame(struct Video *v);
void video_close(struct Video *v);

#endif
