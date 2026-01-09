// SPDX-License-Identifier: GPL-2.0-only
/*
 * Generic helpers for smp ipi calls
 *
 * (C) Jens Axboe <jens.axboe@oracle.com> 2008
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/irq_work.h>
#include <linux/rcupdate.h>
#include <linux/rculist.h>
#include <linux/kernel.h>
#include <linux/export.h>
#include <linux/percpu.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/gfp.h>
#include <linux/smp.h>
#include <linux/cpu.h>
#include <linux/sched.h>
#include <linux/sched/idle.h>
#include <linux/hypervisor.h>
#include <linux/sched/clock.h>
#include <linux/nmi.h>
#include <linux/sched/debug.h>

#include "smpboot.h"
#include "sched/smp.h"

#define CSD_TYPE(_csd)	((_csd)->flags & CSD_FLAG_TYPE_MASK)

struct call_function_data {
	call_single_data_t	__percpu *csd;
	/* 要作用的cpu掩码 */
	cpumask_var_t		cpumask;
	/* 已经加入指定cpu的队列的cpu掩码 */
	cpumask_var_t		cpumask_ipi;
};

static DEFINE_PER_CPU_ALIGNED(struct call_function_data, cfd_data);

static DEFINE_PER_CPU_SHARED_ALIGNED(struct llist_head, call_single_queue);

static void flush_smp_call_function_queue(bool warn_cpu_offline);

/* 初始化函数，为指定CPU的cfd结构体中的成员进行清空，并对csd结构进行分配 */
int smpcfd_prepare_cpu(unsigned int cpu)
{
	struct call_function_data *cfd = &per_cpu(cfd_data, cpu);

	if (!zalloc_cpumask_var_node(&cfd->cpumask, GFP_KERNEL,
				     cpu_to_node(cpu)))
		return -ENOMEM;
	if (!zalloc_cpumask_var_node(&cfd->cpumask_ipi, GFP_KERNEL,
				     cpu_to_node(cpu))) {
		free_cpumask_var(cfd->cpumask);
		return -ENOMEM;
	}
	cfd->csd = alloc_percpu(call_single_data_t);
	if (!cfd->csd) {
		free_cpumask_var(cfd->cpumask);
		free_cpumask_var(cfd->cpumask_ipi);
		return -ENOMEM;
	}

	return 0;
}

/* 与上面的函数相反，也即内存释放工作 */
int smpcfd_dead_cpu(unsigned int cpu)
{
	struct call_function_data *cfd = &per_cpu(cfd_data, cpu);

	free_cpumask_var(cfd->cpumask);
	free_cpumask_var(cfd->cpumask_ipi);
	free_percpu(cfd->csd);
	return 0;
}

int smpcfd_dying_cpu(unsigned int cpu)
{
	/*
	 * The IPIs for the smp-call-function callbacks queued by other
	 * CPUs might arrive late, either due to hardware latencies or
	 * because this CPU disabled interrupts (inside stop-machine)
	 * before the IPIs were sent. So flush out any pending callbacks
	 * explicitly (without waiting for the IPIs to arrive), to
	 * ensure that the outgoing CPU doesn't go offline with work
	 * still pending.
	 */
	/* 由其他CPU排队的smp-call-function回调的IPIs可能会延迟到达，这可能是由于硬件延迟，
	或者因为这个CPU在发送IPIs之前禁用了中断（在stop-machine内部）。因此，明确地清除任何
	待处理的回调（不等待IPIs到达），以确保即将离线的CPU不会在仍有工作待处理的情况下离线。 */

	/* 带函数对当前cpu的所有csd进行处理 */
	flush_smp_call_function_queue(false);
	irq_work_run();
	return 0;
}

void __init call_function_init(void)
{
	int i;

	for_each_possible_cpu(i)
		init_llist_head(&per_cpu(call_single_queue, i));

	smpcfd_prepare_cpu(smp_processor_id());
}

#ifdef CONFIG_CSD_LOCK_WAIT_DEBUG

static DEFINE_PER_CPU(call_single_data_t *, cur_csd);
/* 函数指针 */
static DEFINE_PER_CPU(smp_call_func_t, cur_csd_func);
/* 函数参数 */
static DEFINE_PER_CPU(void *, cur_csd_info);

/* 设置时间为4ns */
#define CSD_LOCK_TIMEOUT (5ULL * NSEC_PER_SEC)
/* 使用csd判断的id */
static atomic_t csd_bug_count = ATOMIC_INIT(0);

/* Record current CSD work for current CPU, NULL to erase. */
/* 也即记录当前cpu的CSD work */
static void csd_lock_record(struct __call_single_data *csd)
{
	if (!csd) {
	/* 如果为NULL，则设置当前正在处理的csd为NULL */
		smp_mb(); /* NULL cur_csd after unlock. */
		__this_cpu_write(cur_csd, NULL);
		return;
	}
	/* 记录当前正在处理的csd */
	__this_cpu_write(cur_csd_func, csd->func);
	__this_cpu_write(cur_csd_info, csd->info);
	smp_wmb(); /* func and info before csd. */
	__this_cpu_write(cur_csd, csd);
	smp_mb(); /* Update cur_csd before function call. */
		  /* Or before unlock, as the case may be. */
}


/* 获取当前call_single_data_t结构体的目标CPU */
static __always_inline int csd_lock_wait_getcpu(struct __call_single_data *csd)
{
	unsigned int csd_type;

	csd_type = CSD_TYPE(csd);
	if (csd_type == CSD_TYPE_ASYNC || csd_type == CSD_TYPE_SYNC)
		return csd->dst; /* Other CSD_TYPE_ values might not have ->dst. */
	return -1;
}

/*
 * Complain if too much time spent waiting.  Note that only
 * the CSD_TYPE_SYNC/ASYNC types provide the destination CPU,
 * so waiting on other types gets much less information.
 */
/* 如果等待花费了太多时间，请抱怨。 请注意，只有 CSD_TYPE_SYNC/ASYNC 
类型提供目标 CPU，因此等待其他类型获得的信息要少得多。 */

/**
 * @brief 
 * 
 * @param[] csd 等待的csd
 * @param[] ts0 等待开始时间
 * @param[] ts1 等待的当前时间，指针
 * @param[] bug_id 返回值
 * @return bool  
 */
static __always_inline bool csd_lock_wait_toolong(struct __call_single_data *csd, u64 ts0, u64 *ts1, int *bug_id)
{
	int cpu = -1;
	int cpux;
	bool firsttime;
	u64 ts2, ts_delta;
	call_single_data_t *cpu_cur_csd;
	/* 获取当前标识 */
	unsigned int flags = READ_ONCE(csd->flags);

	/* 判断当前是否加锁 */
	if (!(flags & CSD_FLAG_LOCK)) {
	/* 如果没有加锁，且bug_id为0，则返回true，说明还没进入循环等待就已经释放了 */
		if (!unlikely(*bug_id))
			return true;
		

		/* 如果bug_id不为0，说明已经是进入了循环，且前面的循环，
		返回的是false，也即已经超时并打印过异常信息了获取目标cpu id */
		cpu = csd_lock_wait_getcpu(csd);
		/* 打印告警信息 */
		pr_alert("csd: CSD lock (#%d) got unstuck on CPU#%02d, CPU#%02d released the lock.\n",
			 *bug_id, raw_smp_processor_id(), cpu);
		return true;
	}

	/* 也即当前仍然加锁状态 */

	/* 获取当前时间 */
	ts2 = sched_clock();
	ts_delta = ts2 - *ts1;
	/* 计算当前已等待时间，如果比阈值小，则返回，继续循环等待 */
	if (likely(ts_delta <= CSD_LOCK_TIMEOUT))
		return false;

	/*  */
	firsttime = !*bug_id;
	/* 如果第一次进来 */
	if (firsttime)
		/*  */
		*bug_id = atomic_inc_return(&csd_bug_count);
	/* 获取当前csd的目标cpu */
	cpu = csd_lock_wait_getcpu(csd);
	/* LQ：这里为啥还需要再次获取cpu呢？ */
	if (WARN_ONCE(cpu < 0 || cpu >= nr_cpu_ids, "%s: cpu = %d\n", __func__, cpu))
		/* 也即type不是同步或者异步类型 */
		cpux = 0;
	else
		cpux = cpu;

	/* 带内存屏障的加载函数，获取目标cpu的csd */
	cpu_cur_csd = smp_load_acquire(&per_cpu(cur_csd, cpux)); /* Before func and info. */
	/* 打印告警信息 如果第一次进来，则Detected，否则continued， */
	pr_alert("csd: %s non-responsive CSD lock (#%d) on CPU#%d, waiting %llu ns for CPU#%02d %pS(%ps).\n",
		 firsttime ? "Detected" : "Continued", *bug_id, raw_smp_processor_id(), ts2 - ts0,
		 cpu, csd->func, csd->info);
	
	/*  */
	if (cpu_cur_csd && csd != cpu_cur_csd) {
		pr_alert("\tcsd: CSD lock (#%d) handling prior %pS(%ps) request.\n",
			 *bug_id, READ_ONCE(per_cpu(cur_csd_func, cpux)),
			 READ_ONCE(per_cpu(cur_csd_info, cpux)));
	} else {
	/* cpu_cur_csd为空，或者不为空，且当前和记录的是一致的 */
	/* 如果为空：则打印unresponsive，不为空，则handling this request */
		pr_alert("\tcsd: CSD lock (#%d) %s.\n",
			 *bug_id, !cpu_cur_csd ? "unresponsive" : "handling this request");
	}
	/*  */
	if (cpu >= 0) {
		if (!trigger_single_cpu_backtrace(cpu))
			dump_cpu_task(cpu);
		if (!cpu_cur_csd) {
			/* 如果目标cpu的csd为空，这里已重新发送ipi */
			pr_alert("csd: Re-sending CSD lock (#%d) IPI from CPU#%02d to CPU#%02d\n", *bug_id, raw_smp_processor_id(), cpu);
			arch_send_call_function_single_ipi(cpu);
		}
	}
	/* 输出栈信息 */
	dump_stack();
	*ts1 = ts2;

	return false;
}

/*
 * csd_lock/csd_unlock used to serialize access to per-cpu csd resources
 *
 * For non-synchronous ipi calls the csd can still be in use by the
 * previous function call. For multi-cpu calls its even more interesting
 * as we'll have to ensure no other cpu is observing our csd.
 */
static __always_inline void csd_lock_wait(struct __call_single_data *csd)
{
	int bug_id = 0;
	u64 ts0, ts1;

	/* 已开启调度的时长 */
	ts1 = ts0 = sched_clock();
	for (;;) {
		if (csd_lock_wait_toolong(csd, ts0, &ts1, &bug_id))
			break;
		/* 同步 */
		cpu_relax();
	}
	/* 同步 */
	smp_acquire__after_ctrl_dep();
}

#else
static void csd_lock_record(struct __call_single_data *csd)
{
}

/* 补丁前的锁等待：持续等待flags中的指定位置位*/
static __always_inline void csd_lock_wait(struct __call_single_data *csd)
{
	smp_cond_load_acquire(&csd->flags, !(VAL & CSD_FLAG_LOCK));
}
#endif

static __always_inline void csd_lock(struct __call_single_data *csd)
{
	/* 先等锁 */
	csd_lock_wait(csd);
	/* 加锁 */
	csd->flags |= CSD_FLAG_LOCK;

	/*
	 * prevent CPU from reordering the above assignment
	 * to ->flags with any subsequent assignments to other
	 * fields of the specified call_single_data_t structure:
	 */
	/* 防止 CPU 对指定 call_single_data_t 结构的 ->flags 字段的赋值与对其他字段的后续赋值进行重新排序 */
	smp_wmb();
}

static __always_inline void csd_unlock(struct __call_single_data *csd)
{
	/* 如果此时已经解锁了，则告警 */
	WARN_ON(!(csd->flags & CSD_FLAG_LOCK));

	/*
	 * ensure we're all done before releasing data:
	 */
	/* 释放锁 */
	smp_store_release(&csd->flags, 0);
}

static DEFINE_PER_CPU_SHARED_ALIGNED(call_single_data_t, csd_data);

void __smp_call_single_queue(int cpu, struct llist_node *node)
{
	/*
	 * The list addition should be visible before sending the IPI
	 * handler locks the list to pull the entry off it because of
	 * normal cache coherency rules implied by spinlocks.
	 *
	 * If IPIs can go out of order to the cache coherency protocol
	 * in an architecture, sufficient synchronisation should be added
	 * to arch code to make it appear to obey cache coherency WRT
	 * locking and barrier primitives. Generic code isn't really
	 * equipped to do the right thing...
	 */
/* 
在发送IPI（中断处理）之前，应该确保列表添加操作是可见的。
由于自旋锁所隐含的普通缓存一致性规则，处理程序会锁定列表以从中提取条目。

如果在某个架构中，IPI可能会违反缓存一致性协议的顺序，那么应该向架构代码添
加足够的同步，使其看起来遵守了缓存一致性关于锁定和屏障原语的要求。通用代码
实际上并不具备正确处理的能力...
 */
	if (llist_add(node, &per_cpu(call_single_queue, cpu)))
		send_call_function_single_ipi(cpu);
}

/*
 * Insert a previously allocated call_single_data_t element
 * for execution on the given CPU. data must already have
 * ->func, ->info, and ->flags set.
 */
/* 在给定的CPU上插入一个预先分配的call_single_data_t元素以执行。data必须已经设置了->func、->info和->flags。 */
static int generic_exec_single(int cpu, struct __call_single_data *csd)
{
	if (cpu == smp_processor_id()) {
		smp_call_func_t func = csd->func;
		void *info = csd->info;
		unsigned long flags;

		/*
		 * We can unlock early even for the synchronous on-stack case,
		 * since we're doing this from the same CPU..
		 */
		/* 即使是同步栈上的情况，我们也可以提前解锁，因为我们是在同一CPU上执行这个操作。 */
		csd_lock_record(csd);
		csd_unlock(csd);
		local_irq_save(flags);
		func(info);
		csd_lock_record(NULL);
		local_irq_restore(flags);
		return 0;
	}

	if ((unsigned)cpu >= nr_cpu_ids || !cpu_online(cpu)) {
		csd_unlock(csd);
		return -ENXIO;
	}

	__smp_call_single_queue(cpu, &csd->llist);

	return 0;
}

/**
 * generic_smp_call_function_single_interrupt - Execute SMP IPI callbacks
 *
 * Invoked by arch to handle an IPI for call function single.
 * Must be called with interrupts disabled.
 */
/* 
由 arch 调用以处理 single 调用函数的 IPI。
必须在禁用中断的情况下调用。
 */
void generic_smp_call_function_single_interrupt(void)
{
	flush_smp_call_function_queue(true);
}

/**
 * flush_smp_call_function_queue - Flush pending smp-call-function callbacks
 *
 * @warn_cpu_offline: If set to 'true', warn if callbacks were queued on an
 *		      offline CPU. Skip this check if set to 'false'.
 *
 * Flush any pending smp-call-function callbacks queued on this CPU. This is
 * invoked by the generic IPI handler, as well as by a CPU about to go offline,
 * to ensure that all pending IPI callbacks are run before it goes completely
 * offline.
 *
 * Loop through the call_single_queue and run all the queued callbacks.
 * Must be called with interrupts disabled.
 */
/* 
刷新挂起的smp-call-function回调

@warn_cpu_offline: 如果设置为'true',则在离线CPU上队列化回调时发出警告。如果设置为'false',则跳过此检查。

刷新在此CPU上排队的任何待处理的smp-call-function回调。这是由通用IPI处理程序以及即将离线的CPU调用的，
以确保在完全离线之前运行所有待处理的IPI回调。

遍历call_single_queue并运行所有排队的回调。必须在禁用中断的情况下调用。
 */
static void flush_smp_call_function_queue(bool warn_cpu_offline)
{
	call_single_data_t *csd, *csd_next;
	struct llist_node *entry, *prev;
	struct llist_head *head;
	static bool warned;

	lockdep_assert_irqs_disabled();

	/* 获得单链表头部 */
	head = this_cpu_ptr(&call_single_queue);
	/* 将链表从head中清除 */
	entry = llist_del_all(head);
	/* 对链表的顺序进行翻转 */
	entry = llist_reverse_order(entry);

	/* There shouldn't be any pending callbacks on an offline CPU. */
	/* 离线CPU上不应有任何待处理的回调。 */
	/* 如果warn_cpu_offline为真且当前CPU处于离线状态，并且之前没有发出警告，
	那么会发出警告，表示在离线CPU上不应该有待处理的回调。 */
	if (unlikely(warn_cpu_offline && !cpu_online(smp_processor_id()) &&
		     !warned && entry != NULL)) {
		warned = true;
		WARN(1, "IPI on offline CPU %d\n", smp_processor_id());

		/*
		 * We don't have to use the _safe() variant here
		 * because we are not invoking the IPI handlers yet.
		 */
		/* 我们不必在这里使用_safe()变体，因为我们还没有调用IPI处理程序。 */
		llist_for_each_entry(csd, entry, llist) {
			switch (CSD_TYPE(csd)) {
			case CSD_TYPE_ASYNC:
			case CSD_TYPE_SYNC:
			case CSD_TYPE_IRQ_WORK:
				pr_warn("IPI callback %pS sent to offline CPU\n",
					csd->func);
				break;

			case CSD_TYPE_TTWU:
				pr_warn("IPI task-wakeup sent to offline CPU\n");
				break;

			default:
				pr_warn("IPI callback, unknown type %d, sent to offline CPU\n",
					CSD_TYPE(csd));
				break;
			}
		}
	}

	/*
	 * First; run all SYNC callbacks, people are waiting for us.
	 */
	/* 首先对同步回调进行处理 */
	prev = NULL;
	llist_for_each_entry_safe(csd, csd_next, entry, llist) {
		/* Do we wait until *after* callback? */
		if (CSD_TYPE(csd) == CSD_TYPE_SYNC) {
			smp_call_func_t func = csd->func;
			void *info = csd->info;

			if (prev) {
				/* 进入了处理，这里则直接将当前的节点从链表中删除 */
				prev->next = &csd_next->llist;
			} else {
				/* 这里直接更新entry，后续还会使用，也即删除了同步的节点 */
				entry = &csd_next->llist;
			}

			/*  */
			csd_lock_record(csd);
			/* 调用函数 */
			func(info);
			csd_unlock(csd);
			csd_lock_record(NULL);
		} else {
			/* 如果当前csd不为同步，则设置prev指向当前csd */
			prev = &csd->llist;
		}
	}

	if (!entry)
		return;

	/*
	 * Second; run all !SYNC callbacks.
	 */
	/* 再次遍历，处理其他类型的csd */
	prev = NULL;
	llist_for_each_entry_safe(csd, csd_next, entry, llist) {
		int type = CSD_TYPE(csd);

		if (type != CSD_TYPE_TTWU) {
			if (prev) {
				prev->next = &csd_next->llist;
			} else {
				entry = &csd_next->llist;
			}

			/* 对异步的事件进行处理 */
			if (type == CSD_TYPE_ASYNC) {
				smp_call_func_t func = csd->func;
				void *info = csd->info;

				csd_lock_record(csd);
				csd_unlock(csd);
				/* 调用函数 */
				func(info);
				csd_lock_record(NULL);
			} else if (type == CSD_TYPE_IRQ_WORK) {
				/*  */
				irq_work_single(csd);
			}

		} else {
			/* 也即CSD_TYPE_TTWU类型直接跳过 */
			prev = &csd->llist;
		}
	}

	/*
	 * Third; only CSD_TYPE_TTWU is left, issue those.
	 */
	if (entry)
		/* 处理CSD_TYPE_TTWU类型 */
		sched_ttwu_pending(entry);
}

/**
 * @brief idle时，或者迁移退出migration_cpu_stop的时候
 * 
 */
void flush_smp_call_function_from_idle(void)
{
	unsigned long flags;

	/* 如果为空，则直接返回了 */
	if (llist_empty(this_cpu_ptr(&call_single_queue)))
		return;

	local_irq_save(flags);
	/* 对当前cpu上的所有scd进行处理 */
	flush_smp_call_function_queue(true);
	if (local_softirq_pending())
		/* 进行软中断处理 */
		do_softirq();

	local_irq_restore(flags);
}

/*
 * smp_call_function_single - Run a function on a specific CPU
 * @func: The function to run. This must be fast and non-blocking.
 * @info: An arbitrary pointer to pass to the function.
 * @wait: If true, wait until function has completed on other CPUs.
 *
 * Returns 0 on success, else a negative status code.
 */
/* 
smp_call_function_single - 在特定CPU上运行一个函数
@func：要运行的函数。这必须是快速且非阻塞的。
@info：传递给函数的任意指针。
@wait：如果为真，则在其他CPU上完成函数时等待。
成功返回0，否则返回负状态码。
 */
int smp_call_function_single(int cpu, smp_call_func_t func, void *info,
			     int wait)
{
	call_single_data_t *csd;
	call_single_data_t csd_stack = {
		.flags = CSD_FLAG_LOCK | CSD_TYPE_SYNC,
	};
	int this_cpu;
	int err;

	/*
	 * prevent preemption and reschedule on another processor,
	 * as well as CPU removal
	 */
	/* 防止抢占式调度，并在另一个处理器上重新调度，以及移除CPU。 */
	this_cpu = get_cpu();

	/*
	 * Can deadlock when called with interrupts disabled.
	 * We allow cpu's that are not yet online though, as no one else can
	 * send smp call function interrupt to this cpu and as such deadlocks
	 * can't happen.
	 */
	/* 在禁用中断时调用可能会死锁。不过，我们允许尚未在线的CPU，
	因为没有其他任何人可以向这个CPU发送SMP调用函数中断，因此不会发生死锁。 */
	WARN_ON_ONCE(cpu_online(this_cpu) && irqs_disabled()
		     && !oops_in_progress);

	/*
	 * When @wait we can deadlock when we interrupt between llist_add() and
	 * arch_send_call_function_ipi*(); when !@wait we can deadlock due to
	 * csd_lock() on because the interrupt context uses the same csd
	 * storage.
	 */
	/* 当@wait时，如果我们在llist_add()和arch_send_call_function_ipi*()之间中断，
	我们可能会死锁；当！@wait时，由于中断上下文使用相同的csd存储，我们可能会因为
	csd_lock()而发生死锁。 */
	WARN_ON_ONCE(!in_task());

	csd = &csd_stack;
	if (!wait) {
		csd = this_cpu_ptr(&csd_data);
		csd_lock(csd);
	}

	csd->func = func;
	csd->info = info;
#ifdef CONFIG_CSD_LOCK_WAIT_DEBUG
	csd->src = smp_processor_id();
	csd->dst = cpu;
#endif

	/*  */
	err = generic_exec_single(cpu, csd);

	/* 同步方式，等待执行结束 */
	if (wait)
		csd_lock_wait(csd);

	put_cpu();

	return err;
}
EXPORT_SYMBOL(smp_call_function_single);

/**
 * smp_call_function_single_async(): Run an asynchronous function on a
 * 			         specific CPU.
 * @cpu: The CPU to run on.
 * @csd: Pre-allocated and setup data structure
 *
 * Like smp_call_function_single(), but the call is asynchonous and
 * can thus be done from contexts with disabled interrupts.
 *
 * The caller passes his own pre-allocated data structure
 * (ie: embedded in an object) and is responsible for synchronizing it
 * such that the IPIs performed on the @csd are strictly serialized.
 *
 * If the function is called with one csd which has not yet been
 * processed by previous call to smp_call_function_single_async(), the
 * function will return immediately with -EBUSY showing that the csd
 * object is still in progress.
 *
 * NOTE: Be careful, there is unfortunately no current debugging facility to
 * validate the correctness of this serialization.
 */
int smp_call_function_single_async(int cpu, struct __call_single_data *csd)
{
	int err = 0;

	preempt_disable();

	if (csd->flags & CSD_FLAG_LOCK) {
		err = -EBUSY;
		goto out;
	}

	csd->flags = CSD_FLAG_LOCK;
	smp_wmb();

	err = generic_exec_single(cpu, csd);

out:
	preempt_enable();

	return err;
}
EXPORT_SYMBOL_GPL(smp_call_function_single_async);

/*
 * smp_call_function_any - Run a function on any of the given cpus
 * @mask: The mask of cpus it can run on.
 * @func: The function to run. This must be fast and non-blocking.
 * @info: An arbitrary pointer to pass to the function.
 * @wait: If true, wait until function has completed.
 *
 * Returns 0 on success, else a negative status code (if no cpus were online).
 *
 * Selection preference:
 *	1) current cpu if in @mask
 *	2) any cpu of current node if in @mask
 *	3) any other online cpu in @mask
 */
int smp_call_function_any(const struct cpumask *mask,
			  smp_call_func_t func, void *info, int wait)
{
	unsigned int cpu;
	const struct cpumask *nodemask;
	int ret;

	/* Try for same CPU (cheapest) */
	cpu = get_cpu();
	if (cpumask_test_cpu(cpu, mask))
		goto call;

	/* Try for same node. */
	nodemask = cpumask_of_node(cpu_to_node(cpu));
	for (cpu = cpumask_first_and(nodemask, mask); cpu < nr_cpu_ids;
	     cpu = cpumask_next_and(cpu, nodemask, mask)) {
		if (cpu_online(cpu))
			goto call;
	}

	/* Any online will do: smp_call_function_single handles nr_cpu_ids. */
	cpu = cpumask_any_and(mask, cpu_online_mask);
call:
	ret = smp_call_function_single(cpu, func, info, wait);
	put_cpu();
	return ret;
}
EXPORT_SYMBOL_GPL(smp_call_function_any);


/**
 * @brief 
 * 
 * @param[] mask 需要发送的cpu
 * @param[] func 
 * @param[] info 
 * @param[] wait 是否等待func完成
 * @param[] cond_func 
 */
static void smp_call_function_many_cond(const struct cpumask *mask,
					smp_call_func_t func, void *info,
					bool wait, smp_cond_func_t cond_func)
{
	struct call_function_data *cfd;
	/* 获取当前cpu id */
	int cpu, next_cpu, this_cpu = smp_processor_id();

	/*
	 * Can deadlock when called with interrupts disabled.
	 * We allow cpu's that are not yet online though, as no one else can
	 * send smp call function interrupt to this cpu and as such deadlocks
	 * can't happen.
	 */
	/* 在禁用中断的情况下调用时可能会死锁。
	   不过，我们允许尚未在线的 CPU，因为没有其他人可以向此 cpu 发送 smp 调用函数中断，
	   因此不会发生死锁。
	 */
	WARN_ON_ONCE(cpu_online(this_cpu) && irqs_disabled()
		     && !oops_in_progress && !early_boot_irqs_disabled);

	/*
	 * When @wait we can deadlock when we interrupt between llist_add() and
	 * arch_send_call_function_ipi*(); when !@wait we can deadlock due to
	 * csd_lock() on because the interrupt context uses the same csd
	 * storage.
	 */
	/* 当@wait时，当我们在 llist_add（） 和 arch_send_call_function_ipi*（） 之间中断时，
	    我们可以死锁;当 ！@wait 我们可能会由于 csd_lock（） 开启而死锁，因为中断上下文使用相同的
	 CSD 存储。 */
	 /* 判断是否处于线程上下文 */
	WARN_ON_ONCE(!in_task());

	/* Try to fastpath.  So, what's a CPU they want? Ignoring this one. */
	/* 获取需要作用的第一个cpu */
	cpu = cpumask_first_and(mask, cpu_online_mask);
	/* 如果为当前CPU */
	if (cpu == this_cpu)
		/* 获取下一个CPU */
		cpu = cpumask_next_and(cpu, mask, cpu_online_mask);

	/* No online cpus?  We're done. */
	if (cpu >= nr_cpu_ids)
		return;

	/* Do we have another CPU which isn't us? */
	/* 判断处理当前cpu，是否需要作用到其他cpu */
	next_cpu = cpumask_next_and(cpu, mask, cpu_online_mask);
	/* 如果next cpu为当前cpu，则继续获取next_cpu */
	if (next_cpu == this_cpu)
		next_cpu = cpumask_next_and(next_cpu, mask, cpu_online_mask);

	/* Fastpath: do that cpu by itself. */
	if (next_cpu >= nr_cpu_ids) {
		if (!cond_func || cond_func(cpu, info))
			/* 也即这里发送的目标cpu处理当前cpu外，仅一个cpu，因此直接调用single走快速路径 */
			smp_call_function_single(cpu, func, info, wait);
		return;
	}

	/* 获取当前cpu的cfd数据 */
	cfd = this_cpu_ptr(&cfd_data);

	/* 计算要作用给的cpu的掩码 */
	cpumask_and(cfd->cpumask, mask, cpu_online_mask);
	/* 清除当前cpu掩码 */
	__cpumask_clear_cpu(this_cpu, cfd->cpumask);

	/* Some callers race with other cpus changing the passed mask */
	/* 一些调用者与其他 cpu 争先恐后地更改传递的掩码 */
	if (unlikely(!cpumask_weight(cfd->cpumask)))
		/* 如果置位的位数为0，则直接返回了 */
		return;

	/* 清除所有位的掩码 */
	cpumask_clear(cfd->cpumask_ipi);
	/*  */
	for_each_cpu(cpu, cfd->cpumask) {
		/* 获取指定cpu的call_single_data */
		call_single_data_t *csd = per_cpu_ptr(cfd->csd, cpu);

		/* 如果需要进行条件检查，则执行条件检查函数，检查失败则继续 */
		if (cond_func && !cond_func(cpu, info))
			continue;

		/* 对该cpu的 */
		csd_lock(csd);
		/* 如果需要等待，则为同步 */
		if (wait)
			csd->flags |= CSD_TYPE_SYNC;
		csd->func = func;
		csd->info = info;
#ifdef CONFIG_CSD_LOCK_WAIT_DEBUG
		csd->src = smp_processor_id();
		csd->dst = cpu;
#endif
		/* 将当前csd加入到每个cpu的single 队列中 */
		if (llist_add(&csd->llist, &per_cpu(call_single_queue, cpu)))
			/* 如果加入到对应的cpu成功，则设置该cpu对应的ipi位 */
			__cpumask_set_cpu(cpu, cfd->cpumask_ipi);
	}

	/* Send a message to all CPUs in the map */
	/* 给指定cpu发送ipi信号 */
	arch_send_call_function_ipi_mask(cfd->cpumask_ipi);

	if (wait) {
	/* 这里等待执行结束 */
		for_each_cpu(cpu, cfd->cpumask) {
			call_single_data_t *csd;

			/* 获取该cpu的csd结构体 */
			csd = per_cpu_ptr(cfd->csd, cpu);
			/* 等待解锁 */
			csd_lock_wait(csd);
		}
	}
}

/**
 * smp_call_function_many(): Run a function on a set of other CPUs.
 * @mask: The set of cpus to run on (only runs on online subset).
 * @func: The function to run. This must be fast and non-blocking.
 * @info: An arbitrary pointer to pass to the function.
 * @wait: If true, wait (atomically) until function has completed
 *        on other CPUs.
 *
 * If @wait is true, then returns once @func has returned.
 *
 * You must not call this function with disabled interrupts or from a
 * hardware interrupt handler or from a bottom half handler. Preemption
 * must be disabled when calling this function.
 */
/* 在调用该函数前必须关抢占 */
void smp_call_function_many(const struct cpumask *mask,
			    smp_call_func_t func, void *info, bool wait)
{
	smp_call_function_many_cond(mask, func, info, wait, NULL);
}
EXPORT_SYMBOL(smp_call_function_many);

/**
 * smp_call_function(): Run a function on all other CPUs.
 * @func: The function to run. This must be fast and non-blocking.
 * @info: An arbitrary pointer to pass to the function.
 * @wait: If true, wait (atomically) until function has completed
 *        on other CPUs.
 *
 * Returns 0.
 *
 * If @wait is true, then returns once @func has returned; otherwise
 * it returns just before the target cpu calls @func.
 *
 * You must not call this function with disabled interrupts or from a
 * hardware interrupt handler or from a bottom half handler.
 */

/* 
smp_call_function()：在所有其他CPU上运行一个函数。
@func：要运行的函数。这个函数必须是快速且非阻塞的。
@info：要传递给函数的任意指针。
@wait：true:等待该函数在其他cpu上执行完成
返回0。
如果@wait为true，则在@func返回后才返回；否则，它会在目标CPU调用@func之前返回。
你不能在禁用中断的情况下调用此函数，或从硬件中断处理程序或下半部分处理程序中调用此函数。
LQ：为啥不能在关中断、硬件中断上下文、或中断下半部处理程序中调用呢？
 */
void smp_call_function(smp_call_func_t func, void *info, int wait)
{
	/* 关抢占 */
	preempt_disable();
	smp_call_function_many(cpu_online_mask, func, info, wait);
	/* 开抢占 */
	preempt_enable();
}
EXPORT_SYMBOL(smp_call_function);

/* Setup configured maximum number of CPUs to activate */
unsigned int setup_max_cpus = NR_CPUS;
EXPORT_SYMBOL(setup_max_cpus);


/*
 * Setup routine for controlling SMP activation
 *
 * Command-line option of "nosmp" or "maxcpus=0" will disable SMP
 * activation entirely (the MPS table probe still happens, though).
 *
 * Command-line option of "maxcpus=<NUM>", where <NUM> is an integer
 * greater than 0, limits the maximum number of CPUs activated in
 * SMP mode to <NUM>.
 */

void __weak arch_disable_smp_support(void) { }

static int __init nosmp(char *str)
{
	setup_max_cpus = 0;
	arch_disable_smp_support();

	return 0;
}

early_param("nosmp", nosmp);

/* this is hard limit */
static int __init nrcpus(char *str)
{
	int nr_cpus;

	if (get_option(&str, &nr_cpus) && nr_cpus > 0 && nr_cpus < nr_cpu_ids)
		nr_cpu_ids = nr_cpus;

	return 0;
}

early_param("nr_cpus", nrcpus);

static int __init maxcpus(char *str)
{
	get_option(&str, &setup_max_cpus);
	if (setup_max_cpus == 0)
		arch_disable_smp_support();

	return 0;
}

early_param("maxcpus", maxcpus);

/* Setup number of possible processor ids */
unsigned int nr_cpu_ids __read_mostly = NR_CPUS;
EXPORT_SYMBOL(nr_cpu_ids);

/* An arch may set nr_cpu_ids earlier if needed, so this would be redundant */
void __init setup_nr_cpu_ids(void)
{
	nr_cpu_ids = find_last_bit(cpumask_bits(cpu_possible_mask),NR_CPUS) + 1;
}

/* Called by boot processor to activate the rest. */
void __init smp_init(void)
{
	int num_nodes, num_cpus;

	/* 为除boot cpu外的每个核创建idle线程 */
	idle_threads_init();
	/* 为每个cpu创建热补丁线程 */
	cpuhp_threads_init();

	/* 启动辅助cpu */
	pr_info("Bringing up secondary CPUs ...\n");

	/* 启动辅助cpu */
	bringup_nonboot_cpus(setup_max_cpus);

	num_nodes = num_online_nodes();
	num_cpus  = num_online_cpus();
	pr_info("Brought up %d node%s, %d CPU%s\n",
		num_nodes, (num_nodes > 1 ? "s" : ""),
		num_cpus,  (num_cpus  > 1 ? "s" : ""));

	/* Any cleanup work */
	smp_cpus_done(setup_max_cpus);
}

/*
 * Call a function on all processors.  May be used during early boot while
 * early_boot_irqs_disabled is set.  Use local_irq_save/restore() instead
 * of local_irq_disable/enable().
 */
void on_each_cpu(smp_call_func_t func, void *info, int wait)
{
	unsigned long flags;

	preempt_disable();
	smp_call_function(func, info, wait);
	local_irq_save(flags);
	func(info);
	local_irq_restore(flags);
	preempt_enable();
}
EXPORT_SYMBOL(on_each_cpu);

/**
 * on_each_cpu_mask(): Run a function on processors specified by
 * cpumask, which may include the local processor.
 * @mask: The set of cpus to run on (only runs on online subset).
 * @func: The function to run. This must be fast and non-blocking.
 * @info: An arbitrary pointer to pass to the function.
 * @wait: If true, wait (atomically) until function has completed
 *        on other CPUs.
 *
 * If @wait is true, then returns once @func has returned.
 *
 * You must not call this function with disabled interrupts or from a
 * hardware interrupt handler or from a bottom half handler.  The
 * exception is that it may be used during early boot while
 * early_boot_irqs_disabled is set.
 */

/* 
on_each_cpu_mask()：在由cpumask指定的处理器上运行一个函数，这可能包括本地处理器。
@mask：要运行的cpu集合（只运行在在线子集上）。
@func：要运行的函数。这必须是快速且非阻塞的。
@info：传递给函数的任意指针。
@wait：如果为真，则在其他CPU上完成函数时（原子地）等待。
如果@wait为真，则在@func返回后立即返回。

您不得在禁用中断或从硬件中断处理程序或从下半部分处理程序中调用此函数。例外情况是，
在早期启动期间，当early_boot_irqs_disabled被设置时，可以使用它。
 */
void on_each_cpu_mask(const struct cpumask *mask, smp_call_func_t func,
			void *info, bool wait)
{
	int cpu = get_cpu();

	smp_call_function_many(mask, func, info, wait);
	if (cpumask_test_cpu(cpu, mask)) {
		unsigned long flags;
		local_irq_save(flags);
		func(info);
		local_irq_restore(flags);
	}
	put_cpu();
}
EXPORT_SYMBOL(on_each_cpu_mask);

/*
 * on_each_cpu_cond(): Call a function on each processor for which
 * the supplied function cond_func returns true, optionally waiting
 * for all the required CPUs to finish. This may include the local
 * processor.
 * @cond_func:	A callback function that is passed a cpu id and
 *		the info parameter. The function is called
 *		with preemption disabled. The function should
 *		return a blooean value indicating whether to IPI
 *		the specified CPU.
 * @func:	The function to run on all applicable CPUs.
 *		This must be fast and non-blocking.
 * @info:	An arbitrary pointer to pass to both functions.
 * @wait:	If true, wait (atomically) until function has
 *		completed on other CPUs.
 *
 * Preemption is disabled to protect against CPUs going offline but not online.
 * CPUs going online during the call will not be seen or sent an IPI.
 *
 * You must not call this function with disabled interrupts or
 * from a hardware interrupt handler or from a bottom half handler.
 */
/* 
on_each_cpu_cond()：在供应的函数cond_func返回true的每个处理器上调用一个函数，
可以选择等待所有需要的CPU完成。这可能包括本地处理器。
@cond_func：一个回调函数，它被传递一个cpu id和info参数。该函数在禁用抢占的情
况下被调用。该函数应返回一个布尔值，指示是否对指定CPU执行IPI（中断处理）。
@func：在所有适用的CPU上运行的函数。这必须是快速且非阻塞的。
@info：传递给两个函数的任意指针。
@wait：如果为真，则在其他CPU上完成函数时（原子地）等待。

禁用抢占是为了保护CPU离线但不上线。
在调用期间上线的CPU将不会被看到或发送IPI。

您不得在禁用中断或从硬件中断处理程序或从下半部分处理程序中调用此函数。
 */
void on_each_cpu_cond_mask(smp_cond_func_t cond_func, smp_call_func_t func,
			   void *info, bool wait, const struct cpumask *mask)
{
	int cpu = get_cpu();

	smp_call_function_many_cond(mask, func, info, wait, cond_func);
	/* 如果当前cpu在mask中，且条件检查没有问题，则直接执行函数 */
	if (cpumask_test_cpu(cpu, mask) && cond_func(cpu, info)) {
		unsigned long flags;

		local_irq_save(flags);
		func(info);
		local_irq_restore(flags);
	}
	put_cpu();
}
EXPORT_SYMBOL(on_each_cpu_cond_mask);

void on_each_cpu_cond(smp_cond_func_t cond_func, smp_call_func_t func,
		      void *info, bool wait)
{
	on_each_cpu_cond_mask(cond_func, func, info, wait, cpu_online_mask);
}
EXPORT_SYMBOL(on_each_cpu_cond);

static void do_nothing(void *unused)
{
}

/**
 * kick_all_cpus_sync - Force all cpus out of idle
 *
 * Used to synchronize the update of pm_idle function pointer. It's
 * called after the pointer is updated and returns after the dummy
 * callback function has been executed on all cpus. The execution of
 * the function can only happen on the remote cpus after they have
 * left the idle function which had been called via pm_idle function
 * pointer. So it's guaranteed that nothing uses the previous pointer
 * anymore.
 */
/* 
* kick_all_cpus_sync - 强制所有 CPU 退出空闲状态
*
* 用于同步 pm_idle 函数指针的更新。在指针更新后调用，并在所有 CPU 上执行完虚拟回调函数后返回。
该函数的执行只能在远程 CPU 退出通过 pm_idle 函数指针调用的空闲函数后进行。因此，可以保证没有任何东西再使用之前的指针。
 */
void kick_all_cpus_sync(void)
{
	/* Make sure the change is visible before we kick the cpus */
	smp_mb();
	smp_call_function(do_nothing, NULL, 1);
}
EXPORT_SYMBOL_GPL(kick_all_cpus_sync);

/**
 * wake_up_all_idle_cpus - break all cpus out of idle
 * wake_up_all_idle_cpus try to break all cpus which is in idle state even
 * including idle polling cpus, for non-idle cpus, we will do nothing
 * for them.
 */
void wake_up_all_idle_cpus(void)
{
	int cpu;

	preempt_disable();
	for_each_online_cpu(cpu) {
		if (cpu == smp_processor_id())
			continue;

		wake_up_if_idle(cpu);
	}
	preempt_enable();
}
EXPORT_SYMBOL_GPL(wake_up_all_idle_cpus);

/**
 * smp_call_on_cpu - Call a function on a specific cpu
 *
 * Used to call a function on a specific cpu and wait for it to return.
 * Optionally make sure the call is done on a specified physical cpu via vcpu
 * pinning in order to support virtualized environments.
 */
struct smp_call_on_cpu_struct {
	struct work_struct	work;
	struct completion	done;
	int			(*func)(void *);
	void			*data;
	int			ret;
	int			cpu;
};

static void smp_call_on_cpu_callback(struct work_struct *work)
{
	struct smp_call_on_cpu_struct *sscs;

	sscs = container_of(work, struct smp_call_on_cpu_struct, work);
	if (sscs->cpu >= 0)
		hypervisor_pin_vcpu(sscs->cpu);
	sscs->ret = sscs->func(sscs->data);
	if (sscs->cpu >= 0)
		hypervisor_pin_vcpu(-1);

	complete(&sscs->done);
}

int smp_call_on_cpu(unsigned int cpu, int (*func)(void *), void *par, bool phys)
{
	struct smp_call_on_cpu_struct sscs = {
		.done = COMPLETION_INITIALIZER_ONSTACK(sscs.done),
		.func = func,
		.data = par,
		.cpu  = phys ? cpu : -1,
	};

	INIT_WORK_ONSTACK(&sscs.work, smp_call_on_cpu_callback);

	if (cpu >= nr_cpu_ids || !cpu_online(cpu))
		return -ENXIO;

	queue_work_on(cpu, system_wq, &sscs.work);
	wait_for_completion(&sscs.done);

	return sscs.ret;
}
EXPORT_SYMBOL_GPL(smp_call_on_cpu);
