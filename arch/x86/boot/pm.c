// SPDX-License-Identifier: GPL-2.0-only
/* -*- linux-c -*- ------------------------------------------------------- *
 *
 *   Copyright (C) 1991, 1992 Linus Torvalds
 *   Copyright 2007 rPath, Inc. - All Rights Reserved
 *
 * ----------------------------------------------------------------------- */

/*
 * Prepare the machine for transition to protected mode.
 */

#include "boot.h"
#include <asm/segment.h>

/*
 * Invoke the realmode switch hook if present; otherwise
 * disable all interrupts.
 */
/* 这里首先判断realmode_swtch是否存在，如果存在则跳转执行，否则直接通过outb关闭NMI */
static void realmode_switch_hook(void)
{
	if (boot_params.hdr.realmode_swtch) {
		asm volatile("lcallw *%0"
			     : : "m" (boot_params.hdr.realmode_swtch)
			     : "eax", "ebx", "ecx", "edx");
	} else {
		/* 清除中断标识IF，执行后外部中断被禁止 */
		asm volatile("cli");
		/* 禁止NMI中断 */
		outb(0x80, 0x70); /* Disable NMI */
		io_delay();
	}
}

/*
 * Disable all interrupts at the legacy PIC.
 */
static void mask_all_interrupts(void)
{
	outb(0xff, 0xa1);	/* Mask all interrupts on the secondary PIC */
	io_delay();
	outb(0xfb, 0x21);	/* Mask all but cascade on the primary PIC */
	io_delay();
}

/*
 * Reset IGNNE# if asserted in the FPU.
 */
static void reset_coprocessor(void)
{
	outb(0, 0xf0);
	io_delay();
	outb(0, 0xf1);
	io_delay();
}

/*
 * Set up the GDT
 */

struct gdt_ptr {
	u16 len;
	u32 ptr;
} __attribute__((packed));

static void setup_gdt(void)
{
	/* There are machines which are known to not boot with the GDT
	   being 8-byte unaligned.  Intel recommends 16 byte alignment. */
	/* 该数组16字节对齐 */
	static const u64 boot_gdt[] __attribute__((aligned(16))) = {
		/* CS: code, read/execute, 4 GB, base 0 */
		/* 这里GDT_ENTRY_BOOT_CS的值为2，也即前面空了0 1 两个项 */
		/* GDT_ENTRY接收三个字段：标志、基地址、段长度 -》生成段描述符 */
		/* 0xc09b -》1100 0000 1001 1011 */
		/* 
			1 - (G) 这里为 1，表示段的实际长度是 0xfffff * 4kb = 4GB
			1 - (D) 表示这个段是一个32位段
			0 - (L) 这个代码段没有运行在 long mode
			0 - (AVL) Linux 没有使用
			0000 - 段长度的4个位
			1 - (P) 段已经位于内存中
			00 - (DPL) - 段优先级为0
			1 - (S) 说明这个段是一个代码或者数据段
			101 - 段类型为可执行/可读
			1 - 段可访问
		 */
		[GDT_ENTRY_BOOT_CS] = GDT_ENTRY(0xc09b, 0, 0xfffff),
		/* DS: data, read/write, 4 GB, base 0 */
		/* GDT_ENTRY_BOOT_DS = 3 */
		[GDT_ENTRY_BOOT_DS] = GDT_ENTRY(0xc093, 0, 0xfffff),
		/* TSS: 32-bit tss, 104 bytes, base 4096 */
		/* We only have a TSS here to keep Intel VT happy;
		   we don't actually use it for anything. */
		[GDT_ENTRY_BOOT_TSS] = GDT_ENTRY(0x0089, 4096, 103),
	};
	/* Xen HVM incorrectly stores a pointer to the gdt_ptr, instead
	   of the gdt_ptr contents.  Thus, make it static so it will
	   stay in memory, at least long enough that we switch to the
	   proper kernel GDT. */
	static struct gdt_ptr gdt;

	gdt.len = sizeof(boot_gdt)-1;
	/* 计算该全局描述符的实际地址，由于还处于实模式，因此直接进行计算即可 */
	gdt.ptr = (u32)&boot_gdt + (ds() << 4);

	asm volatile("lgdtl %0" : : "m" (gdt));
}

/*
 * Set up the IDT
 */
/* 这里中断描述符表的长度为0，起始地址也为0 */
static void setup_idt(void)
{
	static const struct gdt_ptr null_idt = {0, 0};
	asm volatile("lidtl %0" : : "m" (null_idt));
}

/*
 * Actual invocation sequence
 */
void go_to_protected_mode(void)
{
	/* Hook before leaving real mode, also disables interrupts */
	/* 禁止MNI中断 */
	realmode_switch_hook();

	/* Enable the A20 gate */
	/* 使能a20地址线 */
	if (enable_a20()) {
		puts("A20 gate not responding, unable to boot...\n");
		die();
	}

	/* Reset coprocessor (IGNNE#) */
	/* 重置协处理器 将 0 写入 I/O 端口 0xf0 和 0xf1 以复位数字协处理器 */
	reset_coprocessor();

	/* Mask all interrupts in the PIC */
	/* 屏蔽中断控制器上的所有中断 */
	mask_all_interrupts();

	/* Actual transition to protected mode... */
	/* 设置中断描述符表，但是这里表中的内容为空 */
	setup_idt();
	setup_gdt();
	/* 定义在 arch/x86/boot/pmjump.S */
	protected_mode_jump(boot_params.hdr.code32_start,
			    (u32)&boot_params + (ds() << 4));
}
