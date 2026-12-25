/* btsrec OUT SECONDS FPS: records the window "Say" and what is written to ahi.device */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/devices.h>
#include <exec/io.h>
#include <devices/timer.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Library *CyberGfxBase;
struct Device *TimerBase;
extern struct IntuitionBase *IntuitionBase;

#define ASIZE (4*1024*1024)
#define VSIZE (40*1024*1024)
struct AhiReq { struct IOStdReq std; UWORD ver, pad; ULONG priv[2]; ULONG type, freq, vol, pos; APTR link; };
struct ARec { ULONG t, type, freq, vol, len, link; };

UBYTE *abuf; volatile ULONG apos; ULONG ecl; struct EClockVal t0;
APTR oldBegin;

static ULONG now(void) { struct EClockVal e; ReadEClock(&e); return e.ev_lo - t0.ev_lo; }

void record(struct AhiReq *r)
{
    if (r->std.io_Command == CMD_WRITE && r->std.io_Data && apos + r->std.io_Length + 32 < ASIZE) {
        struct ARec *a = (struct ARec *)(abuf + apos);
        a->t = now(); a->type = r->type; a->freq = r->freq; a->vol = r->vol;
        a->len = r->std.io_Length; a->link = (ULONG)r->link;
        CopyMem(r->std.io_Data, a + 1, a->len);
        apos += sizeof(*a) + ((a->len + 3) & ~3);
    }
}
void patch(void);
/* cybergraphics ReadPixelArray, LVO -120: a0 dst d0 dx d1 dy d2 mod a1 rp d3 sx d4 sy d5 w d6 h d7 fmt */
void readpix(APTR dst, ULONG dx, ULONG dy, ULONG mod, APTR rp, ULONG sx, ULONG sy, ULONG w, ULONG h, ULONG fmt);
asm("\t.text\n\t.even\n\t.globl _readpix\n_readpix:\n"
    "\tmovem.l d2-d7/a2-a6,-(sp)\n"
    "\tmovea.l 48(sp),a0\n\tmovem.l 52(sp),d0-d2\n\tmovea.l 64(sp),a1\n\tmovem.l 68(sp),d3-d7\n"
    "\tmovea.l _CyberGfxBase,a6\n\tjsr -120(a6)\n"
    "\tmovem.l (sp)+,d2-d7/a2-a6\n\trts\n");
asm("\t.text\n\t.even\n\t.globl _patch\n_patch:\n"
    "\tmovem.l d0-d7/a0-a6,-(sp)\n\tmove.l a1,-(sp)\n\tjsr _record\n\taddq.l #4,sp\n"
    "\tmovem.l (sp)+,d0-d7/a0-a6\n\tmove.l _oldBegin,-(sp)\n\trts\n");

int main(int argc, char **argv)
{
    struct MsgPort *mp = 0; struct AhiReq *ar = 0; struct timerequest *tr = 0;
    UBYTE *v = 0, *cur = 0, *prev = 0; ULONG vpos = 0, frames = 0, worst = 0; int rc = 20, ahi = 0, tim = 0;
    struct Screen *s = 0; struct Window *w; WORD x = 0, y = 0, W = 0, H = 0;
    int secs, fps; BPTR f;
    if (argc < 4) return 20;
    secs = atoi(argv[2]); fps = atoi(argv[3]);
    CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
    mp = CreateMsgPort();
    ar = (struct AhiReq *)CreateIORequest(mp, sizeof(*ar));
    tr = (struct timerequest *)CreateIORequest(mp, sizeof(*tr));
    if (!CyberGfxBase || !ar || !tr) { puts("no cgx/req"); goto out; }
    if (OpenDevice("timer.device", UNIT_ECLOCK, (struct IORequest *)tr, 0)) goto out;
    tim = 1; TimerBase = tr->tr_node.io_Device;
    ar->ver = 4;
    if (OpenDevice("ahi.device", 255, (struct IORequest *)ar, 0)) { puts("no ahi"); goto out; }
    ahi = 1;
    s = LockPubScreen("Workbench"); if (!s) goto out;
    { ULONG l = LockIBase(0);
      for (w = s->FirstWindow; w; w = w->NextWindow)
        if (w->Title && !strcmp((char *)w->Title, "Say")) { x = w->LeftEdge; y = w->TopEdge; W = w->Width; H = w->Height; break; }
      UnlockIBase(l); }
    if (!W) { puts("no Say window"); goto out; }
    abuf = AllocVec(ASIZE, MEMF_FAST); v = AllocVec(VSIZE, MEMF_FAST);
    cur = AllocVec(W*H*3, MEMF_FAST); prev = AllocVec(W*H*3, MEMF_FAST|MEMF_CLEAR);
    if (!abuf || !v || !cur || !prev) { puts("no memory"); goto out; }
    ecl = ReadEClock(&t0);
    oldBegin = SetFunction((struct Library *)ar->std.io_Device, -30, (APTR)patch);
    CacheClearU();
    { ULONG step = ecl / fps, next = 0, end = ecl * secs;
      for (;;) {
        ULONG t = now(), t2; int r; UBYTE *cnt;
        if (t >= end || vpos + W*H*3 + H*4 + 16 > VSIZE) break;
        if (SetSignal(0, 0) & SIGBREAKF_CTRL_C) break;
        readpix(cur, 0, 0, W*3, &s->RastPort, x, y, W, H, 0);
        *(ULONG *)(v + vpos) = t; cnt = v + vpos + 4; *(ULONG *)cnt = 0; vpos += 8;
        for (r = 0; r < H; r++)
          if (memcmp(cur + r*W*3, prev + r*W*3, W*3)) {
            *(ULONG *)(v + vpos) = r; CopyMem(cur + r*W*3, v + vpos + 4, W*3);
            vpos += 4 + ((W*3 + 3) & ~3); (*(ULONG *)cnt)++;
          }
        { UBYTE *q = prev; prev = cur; cur = q; }
        frames++; t2 = now(); if (t2 - t > worst) worst = t2 - t;
        next += step;
        if (next > t2) Delay((next - t2) * 50 / ecl ? (next - t2) * 50 / ecl : 1);
        else next = t2;
      } }
    { APTR got = SetFunction((struct Library *)ar->std.io_Device, -30, oldBegin);
      CacheClearU();
      if (got != (APTR)patch) { puts("patched over: putting back, staying"); SetFunction((struct Library *)ar->std.io_Device, -30, got); CacheClearU(); Wait(0); }
      Delay(25); }
    f = Open(argv[1], MODE_NEWFILE);
    if (f) { ULONG h[6]; h[0] = 0x42545331; h[1] = W; h[2] = H; h[3] = ecl; h[4] = apos; h[5] = vpos;
      Write(f, h, sizeof h); Write(f, abuf, apos); Write(f, v, vpos); Close(f); rc = 0; }
    printf("%ld frames %ldx%ld, audio %ld bytes, video %ld bytes, worst frame %ld ms\n",
           frames, (long)W, (long)H, apos, vpos, worst * 1000 / ecl);
out:
    FreeVec(abuf); FreeVec(v); FreeVec(cur); FreeVec(prev);
    if (s) UnlockPubScreen(0, s);
    if (ahi) CloseDevice((struct IORequest *)ar);
    if (tim) CloseDevice((struct IORequest *)tr);
    DeleteIORequest((struct IORequest *)ar); DeleteIORequest((struct IORequest *)tr);
    if (mp) DeleteMsgPort(mp);
    if (CyberGfxBase) CloseLibrary(CyberGfxBase);
    return rc;
}
