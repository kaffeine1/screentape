/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* bigwrite FILE BYTES PIECE: writes a file with plain Write() calls of PIECE bytes,
 * after 32 bytes like screentape-rec, reads it back 4 KB at a time and says where the data
 * is wrong. Some disks spoil what is written in one piece larger than MaxTransfer.
 * Every longword holds its own offset. Deletes the file at the end. */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdlib.h>

#define HEAD 32

int main(int argc, char **argv)
{
    static ULONG in[1024];
    LONG size, piece, n, i, at, bad = 0, first = 0, held = 0;
    ULONG *buf;
    BPTR f;

    if (argc != 4 || (size = atoi(argv[2]) & ~3) <= HEAD || (piece = atoi(argv[3]) & ~3) < 4)
        return RETURN_ERROR;
    if ((f = Lock((CONST_STRPTR)argv[1], ACCESS_READ))) {
        UnLock(f);
        Printf((CONST_STRPTR)"%s exists already\n", (ULONG)argv[1]);
        return RETURN_ERROR;
    }
    if (!(buf = AllocVec(size, MEMF_FAST)))
        return RETURN_FAIL;
    for (i = 0; i < size / 4; i++)
        buf[i] = i * 4;
    if (!(f = Open((CONST_STRPTR)argv[1], MODE_NEWFILE))) {
        FreeVec(buf);
        return RETURN_FAIL;
    }
    Write(f, buf, HEAD);
    for (at = HEAD; at < size; at += n) {
        n = size - at < piece ? size - at : piece;
        if (Write(f, (UBYTE *)buf + at, n) != n) {
            Printf((CONST_STRPTR)"write error %ld at %ld\n", IoErr(), at);
            break;
        }
    }
    Close(f);
    FreeVec(buf);
    if ((f = Open((CONST_STRPTR)argv[1], MODE_OLDFILE))) {
        for (at = 0; (n = Read(f, in, sizeof(in))) > 0; at += n)
            for (i = 0; i < n / 4; i++)
                if (in[i] != (ULONG)(at + i * 4)) {
                    if (!bad) {
                        first = at + i * 4;
                        held = in[i];
                    }
                    bad += 4;
                }
        Close(f);
    }
    DeleteFile((CONST_STRPTR)argv[1]);
    if (bad)
        Printf((CONST_STRPTR)"pieces of %ld: %ld bytes wrong, first at %ld, which holds the data of %ld\n",
               piece, bad, first, held);
    else
        Printf((CONST_STRPTR)"pieces of %ld: all %ld bytes right\n", piece, size);
    return bad ? RETURN_WARN : RETURN_OK;
}
