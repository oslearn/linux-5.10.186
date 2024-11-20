/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Chained IRQ handlers support.
 *
 * Copyright (C) 2011 ARM Ltd.
 */
#ifndef __IRQCHIP_CHAINED_IRQ_H
#define __IRQCHIP_CHAINED_IRQ_H

#include <linux/irq.h>

/*
 * Entry/exit functions for chained handlers where the primary IRQ chip
 * may implement either fasteoi or level-trigger flow control.
 */
/* 链式处理程序的进入/退出功能，其中主 IRQ 芯片可以实现 fasteoi 或电平触发流量控制。 */
static inline void chained_irq_enter(struct irq_chip *chip,
				     struct irq_desc *desc)
{
	/* FastEOI controllers require no action on entry. */
	/* 也即电平类型，则直接返回了 */
	if (chip->irq_eoi)
		return;

	/* 脉冲类型 */
	if (chip->irq_mask_ack) {
		/* 不为空，则执行 */
		chip->irq_mask_ack(&desc->irq_data);
	} else {
		/* 由于irq_mask_ack为NULL，走该分支，这里调用mask函数，设置当前中断的优先级为0，也即不再处理 */
		chip->irq_mask(&desc->irq_data);
		/* 调用ack函数 */
		if (chip->irq_ack)
			/* 这里调用ack函数写claim寄存器 */
			chip->irq_ack(&desc->irq_data);
	}
}

/**
 * @brief 
 * 
 * @param[] chip 
 * @param[] desc 
 */
static inline void chained_irq_exit(struct irq_chip *chip,
				    struct irq_desc *desc)
{
	/* 这里不为空，也即为电平类型，执行对应的退出操作 */
	if (chip->irq_eoi)
		chip->irq_eoi(&desc->irq_data);
	else
		/* 如果是脉冲类型，则设置该中断的优先级为7 */
		chip->irq_unmask(&desc->irq_data);
}

#endif /* __IRQCHIP_CHAINED_IRQ_H */
