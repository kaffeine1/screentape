/* ScreenTape - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* stub.s for AmigaOS 4: the BeginIO method of the device interface.
 *
 * In: r3 = DeviceManagerInterface, r4 = IORequest. The original gets both, the stack
 * and the return address unchanged. Uses 32 bytes of the caller's stack.
 *
 * As in stub.s, users is raised before hook is read: when hook is 0 and users is 0,
 * no task is in the hook, and none can enter it. */
	.text
	.balign	4
	.globl	stub_start
	.globl	stub_state
	.globl	stub_end
stub_start:
	stwu	1,-32(1)
	mflr	0
	stw	0,36(1)
	stw	31,28(1)
	stw	3,8(1)
	stw	4,12(1)
	bcl	20,31,1f		/* own address, kept in a register calls preserve */
1:	mflr	31
	addi	31,31,stub_state-1b
2:	lwarx	9,0,31
	addi	9,9,1
	stwcx.	9,0,31
	bne-	2b
	sync
	lwz	12,4(31)
	cmpwi	12,0
	beq	3f
	mtctr	12
	mr	3,4
	bctrl
	sync
3:	lwarx	9,0,31
	addi	9,9,-1
	stwcx.	9,0,31
	bne-	3b
	lwz	12,8(31)
	mtctr	12
	lwz	3,8(1)
	lwz	4,12(1)
	lwz	31,28(1)
	lwz	0,36(1)
	mtlr	0
	addi	1,1,32
	bctr
	.balign	4
stub_state:
	.long	0			/* users */
	.long	0			/* hook */
	.long	0			/* original BeginIO */
stub_end:
