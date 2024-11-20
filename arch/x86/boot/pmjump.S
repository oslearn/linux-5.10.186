/* SPDX-License-Identifier: GPL-2.0-only */
/* ----------------------------------------------------------------------- *
 *
 *   Copyright (C) 1991, 1992 Linus Torvalds
 *   Copyright 2007 rPath, Inc. - All Rights Reserved
 *
 * ----------------------------------------------------------------------- */

/*
 * The actual transition into protected mode
 */

#include <asm/boot.h>
#include <asm/processor-flags.h>
#include <asm/segment.h>
#include <linux/linkage.h>

	.text
	.code16

/*
 * void protected_mode_jump(u32 entrypoint, u32 bootparams);
 */
 /*
 protected_mode_jump(boot_params.hdr.code32_start, (u32)&boot_params + (ds() << 4));
 接受下面2个参数:
- 保护模式代码的入口  eax
- boot_params 结构的地址   edx */
SYM_FUNC_START_NOALIGN(protected_mode_jump)
	/*  将boot_params 地址放入 esi 寄存器 */
	movl	%edx, %esi		# Pointer to boot_params table

	xorl	%ebx, %ebx
	/*将 cs 寄存器内容放入 bx 寄存器 */
	movw	%cs, %bx
	/* bx = cx << 4 + 标号为2的代码的地址，也即bx保存标号为2的代码的地址 */
	shll	$4, %ebx
	addl	%ebx, 2f
	jmp	1f			# Short jump to serialize on 386/486
1:

	/* 从全局描述符表中获取 ds段的索引并保存到cx寄存器中 */
	/* cx = GDT_ENTRY_BOOT_DS*8 = 3*8 = 24 */
	movw	$__BOOT_DS, %cx
	/* di = 4*8 = 32 */
	movw	$__BOOT_TSS, %di

	/* 修改cr中的pe位为1，也即使能保护模式 */
	movl	%cr0, %edx
	orb	$X86_CR0_PE, %dl	# Protected mode
	movl	%edx, %cr0

	# Transition to 32-bit mode
	/* 通过一个长跳转进入 32 位代码 也即： 0x66 0xea cs:.Lin_pm32/
	.byte	0x66, 0xea		# ljmpl opcode
2:	.long	.Lin_pm32		# offset
	.word	__BOOT_CS		# segment
SYM_FUNC_END(protected_mode_jump)

	.code32
	.section ".text32","ax"
SYM_FUNC_START_LOCAL_NOALIGN(.Lin_pm32)
	/* 进入32位模式开始执行 */
	# Set up data segments for flat 32-bit mode
	/* 这里设置所有的段寄存器指向数据段DS */
	movl	%ecx, %ds
	movl	%ecx, %es
	movl	%ecx, %fs
	movl	%ecx, %gs
	movl	%ecx, %ss
	# The 32-bit code sets up its own stack, but this way we do have
	# a valid stack if some debugging hack wants to use it.
	/* 32 位代码设置了自己的堆栈，但这样，如果某些调试黑客想要使用它，我们确实有一个有效的堆栈。 */
	addl	%ebx, %esp

	# Set up TR to make Intel VT happy
	ltr	%di

	# Clear registers to allow for future extensions to the
	# 32-bit boot protocol
	xorl	%ecx, %ecx
	xorl	%edx, %edx
	xorl	%ebx, %ebx
	xorl	%ebp, %ebp
	xorl	%edi, %edi

	# Set up LDTR to make Intel VT happy
	lldt	%cx

	jmpl	*%eax			# Jump to the 32-bit entrypoint
SYM_FUNC_END(.Lin_pm32)
