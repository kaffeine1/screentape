/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* AmigaOS 4 only: the Makefile includes this before every source of ours that calls the system, so
 * that the calls written for AmigaOS 3 compile as they are. */
#ifndef OS4_H
#define OS4_H

#define __USE_INLINE__                  /* Open() is IDOS->Open() */
#define __USE_BASETYPE__                /* struct ExecBase *SysBase, as in AmigaOS 3 */
#define __USE_OLD_TIMEVAL__             /* struct timerequest with tr_node, tr_time */
#define __REPLACE_MEMF_PUBLIC           /* MEMF_PUBLIC would ask for physically contiguous memory */

#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/obsolete.h>               /* DeleteFile(), Flush(), CurrentDir(): the names of AmigaOS 3 */

#undef Segment                          /* ours, in mp4/mix.h */

/* These two would stop at 2 GB. Nobody here uses the old position that Seek() returned. */
#undef Seek
#define Seek(file, pos, mode) (ChangeFilePosition(file, (mode) == OFFSET_BEGINNING ? (int64)(uint32)(pos) \
                                                                               : (int64)(int32)(pos), mode) ? 0 : -1)
#undef SetFileSize
#define SetFileSize(file, size, mode) ChangeFileSize(file, (uint32)(size), mode)

/* disk.c: a process that does the ACTION_WRITE packets of writer.c with Write() */
struct MsgPort *disk_open(BPTR file, struct MsgPort *reply);    /* NULL: no memory */
void disk_close(void);                  /* only when all packets are back */

#endif
