// SPDX-License-Identifier: GPL-2.0-or-later
/* -----------------------------------------------------------------------
 *
 *   Copyright 2009 Intel Corporation; author H. Peter Anvin
 *
 * ----------------------------------------------------------------------- */

/*
 * Simple helper function for initializing a register set.
 *
 * Note that this sets EFLAGS_CF in the input register set; this
 * makes it easier to catch functions which do nothing but don't
 * explicitly set CF.
 */

#include "boot.h"
#include "string.h"

void initregs(struct biosregs *reg)
{
	/* 函数定义在arch/x86/boot/copy.S */
	memset(reg, 0, sizeof(*reg));
	reg->eflags |= X86_EFLAGS_CF;
	/* 这里获取当前对应段寄存器的值并保存在reg结构体中 */
	reg->ds = ds();
	reg->es = ds();
	reg->fs = fs();
	reg->gs = gs();
}
