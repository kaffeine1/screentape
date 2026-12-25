/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* mountinfo: prints how every partition is mounted (MaxTransfer, Mask, ...) and the
 * filesystems in filesystem.resource. Only reads memory. */
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <resources/filesysres.h>
#include <exec/execbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
static void ver(ULONG seg)
{
    int h = 0;
    while (seg) {
        ULONG *s = BADDR(seg), len, i; char *p = (char *)(s + 1);
        /* ROM segments have no length in front */
        if (!TypeOfMem(s) || (len = s[-1] - 8) > 300000 || !TypeOfMem(p + len) || h > 20) {
            Printf((CONST_STRPTR)"   hunk at %08lx, in ROM\n", (ULONG)p);
            return;
        }
        Printf((CONST_STRPTR)"   hunk %ld at %08lx size %ld\n", (LONG)h, (ULONG)p, len);
        for (i = 0; i + 6 < len; i++)
            if (!memcmp(p + i, "$VER:", 5) || (!memcmp(p + i, "SFS", 3) && p[i+3] == ' ')) {
                char b[90]; int k;
                for (k = 0; k < 89 && p[i+k] >= 32; k++) b[k] = p[i+k];
                b[k] = 0; Printf((CONST_STRPTR)"   \"%s\"\n", (ULONG)b); break;
            }
        seg = s[0]; h++;
    }
}
int main(void)
{
    struct DosList *dl = LockDosList(LDF_DEVICES | LDF_READ);
    struct FileSysResource *r;
    while ((dl = NextDosEntry(dl, LDF_DEVICES))) {
        struct DeviceNode *dn = (struct DeviceNode *)dl;
        UBYTE *n = BADDR(dn->dn_Name);
        struct FileSysStartupMsg *f = BADDR(dn->dn_Startup);
        ULONG *e; char dev[64]; UBYTE *d; int i;
        if ((ULONG)dn->dn_Startup < 1024 || !TypeOfMem(f) || !TypeOfMem(e = BADDR(f->fssm_Environ))) continue;
        d = BADDR(f->fssm_Device); if (!TypeOfMem(d) || d[0] > 60 || e[0] < 8 || e[0] > 32) continue;
        memcpy(dev, d + 1, d[0]); dev[d[0]] = 0;
        Printf((CONST_STRPTR)"%s: %s unit %ld flags %lx task %08lx seg %08lx\n", (ULONG)n + 1, (ULONG)dev,
            f->fssm_Unit, f->fssm_Flags, (ULONG)dn->dn_Task, (ULONG)dn->dn_SegList << 2);
        Printf((CONST_STRPTR)"   env size %ld:", e[0]);
        for (i = 1; i <= (int)e[0]; i++) Printf((CONST_STRPTR)" %lx", e[i]);
        Printf((CONST_STRPTR)"\n   block %ld heads %ld spt %ld low %ld high %ld buffers %ld memtype %lx maxtransfer %lx mask %lx dostype %lx\n",
            e[1] * 4, e[3], e[5], e[9], e[10], e[11], e[12], e[0] >= 13 ? e[13] : 0, e[0] >= 14 ? e[14] : 0, e[0] >= 16 ? e[16] : 0);
    }
    UnLockDosList(LDF_DEVICES | LDF_READ);
    if ((r = OpenResource((CONST_STRPTR)FSRNAME))) {
        struct FileSysEntry *fe;
        for (fe = (void *)r->fsr_FileSysEntries.lh_Head; fe->fse_Node.ln_Succ; fe = (void *)fe->fse_Node.ln_Succ) {
            Printf((CONST_STRPTR)"FS %lx version %ld.%ld seg %08lx\n", fe->fse_DosType, fe->fse_Version >> 16, fe->fse_Version & 65535, (ULONG)fe->fse_SegList << 2);
            if (fe->fse_SegList) ver(fe->fse_SegList);
        }
    }
    return 0;
}
