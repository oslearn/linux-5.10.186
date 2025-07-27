/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_SLAB_DEF_H
#define	_LINUX_SLAB_DEF_H

#include <linux/reciprocal_div.h>

/*
 * Definitions unique to the original Linux SLAB allocator.
 */

struct kmem_cache {
	/* 为每cpu分配一个缓存，用于后进先出分配，也即优先分配刚释放的对象 */
	struct array_cache __percpu *cpu_cache;

/* 1) Cache tunables. Protected by slab_mutex */
	/* 批处理数 */
	unsigned int batchcount;
	unsigned int limit;
	unsigned int shared;

	/* 成员大小 */
	/* 在slab中计算成员的起始地址的时候，会根据s_sem+size*idx 计算 */
	unsigned int size;
	struct reciprocal_value reciprocal_buffer_size;
/* 2) touched by every alloc & free from the backend */

	slab_flags_t flags;		/* constant flags */
	/* 每个slab支持的对象个数 指定order内存的可容纳对象数 */
	unsigned int num;		/* # of objs per slab */

/* 3) cache_grow/shrink */
	/* order of pgs per slab (2^n) */
	/* 每个slab对应的order大小 */
	unsigned int gfporder;

	/* force GFP flags, e.g. GFP_DMA */
	/* 分配order大小的空间时的内存分配的标识 */
	gfp_t allocflags;

	/* 该kmem_cache允许的着色区个数 */
	size_t colour;			/* cache colouring range */
	/* 着色区长度，这里本质上就是L1 cache的倍数长度，最小是1 L1cacheline */
	/* 也即每一个着色区偏移的长度，按cache line宽度进行偏移 */
	unsigned int colour_off;	/* colour offset */
	struct kmem_cache *freelist_cache;
	/* 用于freelist管理的空间大小 */
	unsigned int freelist_size;

	/* constructor func */
	/* 为该slab分配order大小的空间后，会依次对该slab的num个obj进行初始化
	若该函数指针不为NULL，则调用 */
	void (*ctor)(void *obj);

/* 4) cache creation/removal */
	const char *name;
	struct list_head list;
	int refcount;
	/* 对象大小 */
	int object_size;
	/* 对象对齐后的大小 */
	int align;

/* 5) statistics */
#ifdef CONFIG_DEBUG_SLAB
	unsigned long num_active;
	unsigned long num_allocations;
	unsigned long high_mark;
	unsigned long grown;
	unsigned long reaped;
	unsigned long errors;
	unsigned long max_freeable;
	unsigned long node_allocs;
	unsigned long node_frees;
	unsigned long node_overflow;
	atomic_t allochit;
	atomic_t allocmiss;
	atomic_t freehit;
	atomic_t freemiss;

	/*
	 * If debugging is enabled, then the allocator can add additional
	 * fields and/or padding to every object. 'size' contains the total
	 * object size including these internal fields, while 'obj_offset'
	 * and 'object_size' contain the offset to the user object and its
	 * size.
	 */
	int obj_offset;
#endif /* CONFIG_DEBUG_SLAB */

#ifdef CONFIG_KASAN
	struct kasan_cache kasan_info;
#endif

#ifdef CONFIG_SLAB_FREELIST_RANDOM
	/* 保存的freelist的随机序列 */
	unsigned int *random_seq;
#endif

	unsigned int useroffset;	/* Usercopy region offset */
	unsigned int usersize;		/* Usercopy region size */

	struct kmem_cache_node *node[MAX_NUMNODES];
};

static inline void *nearest_obj(struct kmem_cache *cache, struct page *page,
				void *x)
{
	void *object = x - (x - page->s_mem) % cache->size;
	void *last_object = page->s_mem + (cache->num - 1) * cache->size;

	if (unlikely(object > last_object))
		return last_object;
	else
		return object;
}

/*
 * We want to avoid an expensive divide : (offset / cache->size)
 *   Using the fact that size is a constant for a particular cache,
 *   we can replace (offset / cache->size) by
 *   reciprocal_divide(offset, cache->reciprocal_buffer_size)
 */
static inline unsigned int obj_to_index(const struct kmem_cache *cache,
					const struct page *page, void *obj)
{
	u32 offset = (obj - page->s_mem);
	return reciprocal_divide(offset, cache->reciprocal_buffer_size);
}

static inline int objs_per_slab_page(const struct kmem_cache *cache,
				     const struct page *page)
{
	return cache->num;
}

#endif	/* _LINUX_SLAB_DEF_H */
