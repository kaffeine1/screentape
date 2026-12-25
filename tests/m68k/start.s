| ScreenTape - Copyright (C) 2026 Michele Dipace
| SPDX-License-Identifier: GPL-3.0-or-later
| Bare metal start on the QEMU m68k "virt" machine, and the calls that a C
| compiler cannot make by itself.
	.text
	.even
	.globl	_start
_start:
	lea	0x700000,sp
	jsr	_test_main
	move.l	#2,0xff009004	| virt-ctrl: halt
1:	bra.s	1b

| void call_begin(dev, req, before[15], after[15]): jsr dev-30 with known values
| in all registers, then stores what is left in them. a1 = req, a6 = dev.
	.globl	_call_begin
_call_begin:
	movem.l	d2-d7/a2-a6,-(sp)
	movea.l	56(sp),a0
	move.l	48(sp),56(a0)	| before[14] = a6
	move.l	52(sp),36(a0)	| before[9]  = a1
	movem.l	(a0),d0-d7/a0-a6
	jsr	-30(a6)
	move.l	a0,-(sp)
	movea.l	64(sp),a0
	movem.l	d0-d7/a0-a6,(a0)
	move.l	(sp)+,32(a0)	| a0 itself
	movem.l	(sp)+,d2-d7/a2-a6
	rts
