// SPDX-License-Identifier: GPL-2.0
/*
 * Based on arch/arm/mm/extable.c
 */

#include <linux/extable.h>
#include <linux/uaccess.h>

/* 异常修复
存在fixup方法，则返回1
否则返回0*/
int fixup_exception(struct pt_regs *regs)
{
	const struct exception_table_entry *fixup;

	/* 在异常表中根据触发异常的指令地址查找对应的修复项 */
	fixup = search_exception_tables(instruction_pointer(regs));
	/* 不存在fixup，则返回0 */
	if (!fixup)
		return 0;

	if (in_bpf_jit(regs))
		/* 如果是bpf，则进入到bpf修复流程 */
		return arm64_bpf_fixup_exception(fixup, regs);

	/* 修改pc地址，返回到fixup进行修复 */
	regs->pc = (unsigned long)&fixup->fixup + fixup->fixup;
	return 1;
}
