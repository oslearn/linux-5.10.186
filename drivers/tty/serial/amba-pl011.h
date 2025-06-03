/* SPDX-License-Identifier: GPL-2.0 */
#ifndef AMBA_PL011_H
#define AMBA_PL011_H

enum {
	/* 数据寄存器，接收与发送 */
	REG_DR,
	REG_ST_DMAWM,
	REG_ST_TIMEOUT,
	/* 标志寄存器 */
	REG_FR,
	/* 行控制寄存器 */
	REG_LCRH_RX,
	REG_LCRH_TX,
	/* 整数博特率寄存器 */
	REG_IBRD,
	/* 小数部分 */
	REG_FBRD,
	/* 控制寄存器 */
	REG_CR,
	/* 中断fifo级别 */
	REG_IFLS,
	/* 中断掩码设置与清理 */
	REG_IMSC,
	/* 原始中断状态寄存器 */
	REG_RIS,
	/* 掩码后中断状态寄存器 */
	REG_MIS,
	/* 中断清理，同IMSC位 */
	REG_ICR,
	/* DMA中断控制寄存器 */
	REG_DMACR,
	REG_ST_XFCR,
	REG_ST_XON1,
	REG_ST_XON2,
	REG_ST_XOFF1,
	REG_ST_XOFF2,
	REG_ST_ITCR,
	REG_ST_ITIP,
	REG_ST_ABCR,
	REG_ST_ABIMSC,

	/* The size of the array - must be last */
	REG_ARRAY_SIZE,
};

#endif
