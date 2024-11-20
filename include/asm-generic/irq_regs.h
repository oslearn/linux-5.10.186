/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Fallback per-CPU frame pointer holder
 *
 * Copyright (C) 2006 Red Hat, Inc. All Rights Reserved.
 * Written by David Howells (dhowells@redhat.com)
 */

#ifndef _ASM_GENERIC_IRQ_REGS_H
#define _ASM_GENERIC_IRQ_REGS_H

#include <linux/percpu.h>

/*
 * Per-cpu current frame pointer - the location of the last exception frame on
 * the stack
 */
/* 每个 CPU 的当前帧指针 - 堆栈上最后一个异常帧的位置。 */
DECLARE_PER_CPU(struct pt_regs *, __irq_regs);

static inline struct pt_regs *get_irq_regs(void)
{
	return __this_cpu_read(__irq_regs);
}

/* 也即保存new_regs的值，并返回之前保存在__irq_regs中的值 */
static inline struct pt_regs *set_irq_regs(struct pt_regs *new_regs)
{
	struct pt_regs *old_regs;

	/* 获取__irq_regs的值 */
	old_regs = __this_cpu_read(__irq_regs);
	/* 设置__irq_regs = new_regs */
	__this_cpu_write(__irq_regs, new_regs);
	/* 返回原__irq_regs的值 */
	return old_regs;
}

#endif /* _ASM_GENERIC_IRQ_REGS_H */
