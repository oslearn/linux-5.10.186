/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_PAGE_COUNTER_H
#define _LINUX_PAGE_COUNTER_H

#include <linux/atomic.h>
#include <linux/kernel.h>
#include <asm/page.h>

struct page_counter {
/* 
含义：当前该 cgroup（及其所有子 cgroup，取决于实现细节，通常指直接归属该层级的页面）已使用的页面数量。
特点：
	原子操作：因为多个 CPU 可能同时分配或释放页面属于同一个 cgroup，所以必须使用原子类型以保证并发安全。
	单位：页面数（Pages），而非字节。
作用这是判断是否触发 high节流或 max OOM the 基础数据。
*/
	atomic_long_t usage;
/* 
含义：硬保护下限 (memory.min)。
行为：
	只要 usage < min，内核在内存回收时会极力避免回收该 cgroup 的页面。
	除非系统发生全局 OOM（Out of Memory），否则不会突破此限制。
	这是为关键业务保留的“保命内存”。
*/
	unsigned long min;
/* 
含义：软保护下限 (memory.low)。
行为：
	这是一种“最佳努力”的保护。当系统有内存压力时，内核会优先回收那些 usage > low 的 cgroup。
	如果所有 cgroup 都低于 low，则按公平原则回收。
	用于区分业务优先级，防止低优先级任务挤占高优先级任务的内存。
*/
	unsigned long low;
/* 
含义：软限制上限 (memory.high)。
行为：
	当 usage > high 时，内核不会立即杀死进程，而是采取两个动作：
		Throttling（节流）：减缓该 cgroup 的新内存分配速度。
		Active Reclaim（主动回收）：尝试同步或异步回收该 cgroup 的页面，使其使用量回到 high 以下。
这是推荐的主要运行时限制手段，旨在让应用感知压力并自我调整。s
*/
	unsigned long high;
/* 
含义：硬限制上限 (memory.max)。
行为：
	绝对上限。当 usage >= max 且无法通过回收腾出空间时：
		内存分配失败，返回 `-ENOMEM a>。
		触发 Memcg OOM Killer，杀死该 cgroup 内的进程。
	设置为 ULONG_MAX 表示无限制。
*/
	unsigned long max;
/* 
含义：指向父 cgroup 的 page_counter 指针。
作用：
	构建层级树（Hierarchy）。
	用于向上遍历以检查祖先节点的限制和保护状态。
	子节点的 usage 通常也会反映在父节点的统计中（具体取决于记账方式，v2 中通常是层级累加的视角）。
*/
	struct page_counter *parent;

/* 有效保护值追踪（Effective Protection Tracking）
这部分字段是为了解决 层级继承 和 并行回收竞态 问题而引入的。由于 min 和 low 是层级相关的
（子节点的保护受父节点状态影响），内核需要动态计算每个节点的“有效”保护水位。
*/

	/* effective memory.min and memory.min usage tracking */
/* 
含义：有效的 memory.min 值 (Effective Min)。
来源：由 mem_cgroup_protected() 等函数根据层级关系动态计算得出。
逻辑：
	如果父节点自身的使用量已经超过了它的 min，那么它无法为子节点提供完整的保护，子节点的 emin 可能会被削减。
	在定向回收（Targeted Reclaim，即该 cgroup 自己触发回收）时，emin 通常被设为 0，意味着不享受保护。
*/
	unsigned long emin;
/* 
含义：当前 cgroup 中，受到 min 保护的页面使用量统计。
作用：用于辅助计算父节点的 children_min_usage，从而决定父节点是否能向下传递保护。
*/
	atomic_long_t min_usage;
/* 
含义：所有直接子节点的 min_usage 总和。
作用：
	父节点需要知道子节点总共占用了多少“受保护”的内存。
	如果 children_min_usage 很大，父节点在计算自己的有效保护时，可能需要调整策略，或者在回收时避开这些子节点。
*/
	atomic_long_t children_min_usage;

	/* effective memory.low and memory.low usage tracking */
/* 
含义：有效的 memory.low 值 (Effective Low)。
来源：同样由层级算法动态计算。
逻辑：
	类似于 emin，但针对的是 low 保护。
	如果父节点超额使用了内存，子节点的 elow 可能会降低，导致子节点更容易被回收。
*/
	unsigned long elow;
/* 含义：当前 cgroup 中，受到 low 保护的页面使用量统计。 */
	atomic_long_t low_usage;
/* 
含义：所有直接子节点的 low_usage 总和。
作用：
	用于父节点判断子节点的整体保护状态。
	在之前的代码注释中提到，这个值在并行回收场景下非常关键，用于防止因竞态条件导致的保护失效。
*/
	atomic_long_t children_low_usage;

/* 
为什么需要 e* 和 children_*？
在 Cgroups v2 中，保护是层级传播的。例如，如果父节点 A 设置了 low=1G，但 A 自己只用了 0.5G，
那么剩下的 0.5G 保护额度可以分享给子节点。但如果 A 用了 1.5G（超额了），它就无法保护子节点。
emin/elow 就是计算后实际生效的保护值，而 children_*_usage 帮助父节点了解子节点的负载，从而做出正确的回收决策。
*/

	/* legacy */
	/* 遗留字段（Legacy） */

/* 
含义：水位线。
背景：这是 Cgroups v1 或早期内核版本中用于触发后台回收（kswapd）的阈值。
现状：在 Cgroups v2 中，主要依赖 high 和 low 进行更精细的控制，此字段可能仅用于兼容旧逻辑或内部调试，重要性已降低。
*/
	unsigned long watermark;
/* 
含义：失败计数。
行为：
	每当因为触及 max 限制而导致内存分配失败时，此计数器加 1。
	用户可以通过读取 /sys/fs/cgroup/.../memory.events 中的 oom 或 fail 事件来监控此值。
	它是诊断应用是否因内存限制而被频繁杀死或拒绝服务的重要指标。
*/
	unsigned long failcnt;
};

#if BITS_PER_LONG == 32
#define PAGE_COUNTER_MAX LONG_MAX
#else
#define PAGE_COUNTER_MAX (LONG_MAX / PAGE_SIZE)
#endif

static inline void page_counter_init(struct page_counter *counter,
				     struct page_counter *parent)
{
	atomic_long_set(&counter->usage, 0);
	counter->max = PAGE_COUNTER_MAX;
	counter->parent = parent;
}

static inline unsigned long page_counter_read(struct page_counter *counter)
{
	return atomic_long_read(&counter->usage);
}

void page_counter_cancel(struct page_counter *counter, unsigned long nr_pages);
void page_counter_charge(struct page_counter *counter, unsigned long nr_pages);
bool page_counter_try_charge(struct page_counter *counter,
			     unsigned long nr_pages,
			     struct page_counter **fail);
void page_counter_uncharge(struct page_counter *counter, unsigned long nr_pages);
void page_counter_set_min(struct page_counter *counter, unsigned long nr_pages);
void page_counter_set_low(struct page_counter *counter, unsigned long nr_pages);

static inline void page_counter_set_high(struct page_counter *counter,
					 unsigned long nr_pages)
{
	WRITE_ONCE(counter->high, nr_pages);
}

int page_counter_set_max(struct page_counter *counter, unsigned long nr_pages);
int page_counter_memparse(const char *buf, const char *max,
			  unsigned long *nr_pages);

static inline void page_counter_reset_watermark(struct page_counter *counter)
{
	counter->watermark = page_counter_read(counter);
}

#endif /* _LINUX_PAGE_COUNTER_H */
