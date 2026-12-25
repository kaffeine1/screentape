/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* readtest FILE...: reads each file in 4 KB pieces and in larger ones, and compares.
 * Never writes. For disks that spoil large transfers: docs/disco-maxtransfer.md */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
static LONG rd(char *name, UBYTE *b, LONG size, LONG piece)
{
    BPTR f = Open((CONST_STRPTR)name, MODE_OLDFILE); LONG at = 0, n;
    if (!f) return -1;
    while (at < size && (n = Read(f, b + at, size - at < piece ? size - at : piece)) > 0) at += n;
    Close(f); return at;
}
int main(int argc, char **argv)
{
    static LONG pieces[] = { 65536, 130560, 131072, 200704, 0x7fffffff };
    int k, j;
    for (k = 1; k < argc; k++) {
        BPTR f = Open((CONST_STRPTR)argv[k], MODE_OLDFILE); LONG size, i; UBYTE *a, *b;
        if (!f) { Printf((CONST_STRPTR)"%s: not there\n", (ULONG)argv[k]); continue; }
        Seek(f, 0, OFFSET_END); size = Seek(f, 0, OFFSET_BEGINNING); Close(f);
        a = AllocVec(size + 4, MEMF_FAST); b = AllocVec(size + 4, MEMF_FAST);
        Printf((CONST_STRPTR)"%s, %ld bytes\n", (ULONG)argv[k], size);
        if (a && b) {
            rd(argv[k], a, size, 4096);
            for (j = 0; j < 5; j++) {
                LONG bad = 0, first = -1, got, run = 0, d; ULONG t[3], t2[3];
                for (i = 0; i < size; i++) b[i] = 0xa5;
                DateStamp((struct DateStamp *)t);
                got = rd(argv[k], b, size, pieces[j]);
                DateStamp((struct DateStamp *)t2);
                for (i = 0; i < size; i++) if (a[i] != b[i]) { bad++; if (first < 0) first = i; }
                Printf((CONST_STRPTR)"  pieces %ld: read %ld, wrong %ld, first %ld, ticks %ld", pieces[j], got, bad, first, (LONG)((t2[1]-t[1])*3000+t2[2]-t[2]));
                if (bad) {
                    /* where does what is there belong? */
                    for (d = -(first & ~511); first + d + 64 < size; d += 512) {
                        for (run = 0; run < 64 && b[first+run] == a[first+d+run]; run++) ;
                        if (d && run == 64) { Printf((CONST_STRPTR)", data of %ld", first + d); break; }
                    }
                    for (i = first, run = 0; i < size && b[i] == 0xa5; i++) run++;
                    if (run > 16) Printf((CONST_STRPTR)", %ld bytes never written", run);
                }
                Printf((CONST_STRPTR)"\n");
            }
        }
        FreeVec(a); FreeVec(b);
    }
    return 0;
}
