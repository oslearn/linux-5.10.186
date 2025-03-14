/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __MM_CMA_H__
#define __MM_CMA_H__

#include <linux/debugfs.h>

struct cma {
	/* CMA区域物理地址的起始页帧号 */
	unsigned long   base_pfn;
	/* CMA区域的总页数 */
	unsigned long   count;
	/* 位图，用于描述页的分配情况，0表示free，1表示已经分配 
	在 cma_activate_area 中根据内存大小分配bitmap空间*/
	unsigned long   *bitmap;
	/* 位图中每个Bit描述的物理页面的order值，其中页面数为2^order值 */
	unsigned int order_per_bit; /* Order of pages represented by one bit */
	struct mutex    lock;
#ifdef CONFIG_CMA_DEBUGFS
	struct hlist_head mem_head;
	spinlock_t mem_head_lock;
	struct debugfs_u32_array dfs_bitmap;
#endif
	char name[CMA_MAX_NAME];
};

/* CMA区域 数组 默认为7，如果使能了NUMA则为19 */
extern struct cma cma_areas[MAX_CMA_AREAS];
/* CMA区域个数 */
extern unsigned cma_area_count;

static inline unsigned long cma_bitmap_maxno(struct cma *cma)
{
	return cma->count >> cma->order_per_bit;
}

#endif
