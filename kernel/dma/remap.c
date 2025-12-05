// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2014 The Linux Foundation
 */
#include <linux/dma-map-ops.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>

struct page **dma_common_find_pages(void *cpu_addr)
{
	struct vm_struct *area = find_vm_area(cpu_addr);

	if (!area || area->flags != VM_DMA_COHERENT)
		return NULL;
	return area->pages;
}

/*
 * Remaps an array of PAGE_SIZE pages into another vm_area.
 * Cannot be used in non-sleeping contexts
 */
void *dma_common_pages_remap(struct page **pages, size_t size,
			 pgprot_t prot, const void *caller)
{
	void *vaddr;

	vaddr = vmap(pages, PAGE_ALIGN(size) >> PAGE_SHIFT,
		     VM_DMA_COHERENT, prot);
	if (vaddr)
		find_vm_area(vaddr)->pages = pages;
	return vaddr;
}

/*
 * Remaps an allocated contiguous region into another vm_area.
 * Cannot be used in non-sleeping contexts
 */
/* 重新将一个已分配的连续区域映射到另一个 vm_area。
不能在非睡眠上下文中（non-sleeping contexts）使用 */

/* 感觉该函数的功能是先分配连续的物理地址空间，该连续空间的起始地址对应的管理结构体也即page
在该函数中需要对该连续的地址空间映射到虚拟地址空间中 */
void *dma_common_contiguous_remap(struct page *page, size_t size,
			pgprot_t prot, const void *caller)
{
	int count = PAGE_ALIGN(size) >> PAGE_SHIFT;
	struct page **pages;
	void *vaddr;
	int i;

	/* 分配指定数目的page指针数组 */
	pages = kmalloc_array(count, sizeof(struct page *), GFP_KERNEL);
	if (!pages)
		return NULL;
	for (i = 0; i < count; i++)
		/* 在该数组中依次保存该连续page对应物理地址对应的page指针
		也即传入的page仅是第一个page的指针，因此需要在数组中保存其他的物理空间对应的page结构体指针 */
		pages[i] = nth_page(page, i);
	/* 对指定物理地址空间进行重新映射到连续的虚拟地址空间 */
	vaddr = vmap(pages, count, VM_DMA_COHERENT, prot);
	/* 释放保存page结构体指针的数组的空间 */
	kfree(pages);

	return vaddr;
}

/*
 * Unmaps a range previously mapped by dma_common_*_remap
 */
void dma_common_free_remap(void *cpu_addr, size_t size)
{
	/* 通过对vm_area红黑树进行查找，获得与指定虚拟地址匹配的vmap_area，然后获得对应的vm_struct */
	struct vm_struct *area = find_vm_area(cpu_addr);

	if (!area || area->flags != VM_DMA_COHERENT) {
		WARN(1, "trying to free invalid coherent area: %p\n", cpu_addr);
		return;
	}

	/* 在页表中解除指定虚拟地址区间的映射 */
	unmap_kernel_range((unsigned long)cpu_addr, PAGE_ALIGN(size));
	/* 释放该虚拟地址空间 */
	vunmap(cpu_addr);
}
