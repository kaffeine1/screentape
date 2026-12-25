| ScreenTape - Copyright (C) 2026 Michele Dipace
| SPDX-License-Identifier: GPL-3.0-or-later
| BeginIO() patch, position independent: patch.c copies it to memory that is
| never freed, because a task can be stopped inside it at any moment.
|
| In: a1 = IORequest, a6 = device. All registers reach the original unchanged.
|
| users is raised before hook is read. So when hook is 0 and users is 0, no
| task is in the hook, and none can enter it.

	.text
	.even
	.globl	_stub_start
	.globl	_stub_state
	.globl	_stub_end
_stub_start:
	movem.l	d0-d7/a0-a6,-(sp)
	lea	_stub_state(pc),a2
	addq.l	#1,(a2)
	move.l	4(a2),d0
	beq.s	1f
	movea.l	d0,a0
	move.l	a1,-(sp)
	jsr	(a0)
	addq.l	#4,sp
1:	lea	_stub_state(pc),a2
	subq.l	#1,(a2)
	movem.l	(sp)+,d0-d7/a0-a6
	move.l	_stub_state+8(pc),-(sp)
	rts
	.balign	4
_stub_state:
	.long	0		| users
	.long	0		| hook
	.long	0		| original BeginIO
_stub_end:
