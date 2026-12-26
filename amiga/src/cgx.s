| ScreenTape - Copyright (C) 2026 Michele Dipace
| SPDX-License-Identifier: GPL-3.0-or-later
| cybergraphics.library calls: the toolchain has no CyberGraphX SDK.

	.text
	.even
| ULONG cgx_ReadPixelArray(dst, dx, dy, mod, rp, sx, sy, w, h, fmt)      LVO -120
	.globl	_cgx_ReadPixelArray
_cgx_ReadPixelArray:
	movem.l	d2-d7/a2-a6,-(sp)
	movea.l	48(sp),a0
	movem.l	52(sp),d0-d2
	movea.l	64(sp),a1
	movem.l	68(sp),d3-d7
	movea.l	_CyberGfxBase,a6
	jsr	-120(a6)
	movem.l	(sp)+,d2-d7/a2-a6
	rts

| ULONG cgx_WritePixelArray(src, sx, sy, mod, rp, dx, dy, w, h, fmt)     LVO -126
	.globl	_cgx_WritePixelArray
_cgx_WritePixelArray:
	movem.l	d2-d7/a2-a6,-(sp)
	movea.l	48(sp),a0
	movem.l	52(sp),d0-d2
	movea.l	64(sp),a1
	movem.l	68(sp),d3-d7
	movea.l	_CyberGfxBase,a6
	jsr	-126(a6)
	movem.l	(sp)+,d2-d7/a2-a6
	rts

| ULONG cgx_GetCyberMapAttr(bitmap, attr)                                LVO -96
	.globl	_cgx_GetCyberMapAttr
_cgx_GetCyberMapAttr:
	move.l	a6,-(sp)
	movea.l	8(sp),a0
	move.l	12(sp),d0
	movea.l	_CyberGfxBase,a6
	jsr	-96(a6)
	movea.l	(sp)+,a6
	rts
