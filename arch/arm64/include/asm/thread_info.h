/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Based on arch/arm/include/asm/thread_info.h
 *
 * Copyright (C) 2002 Russell King.
 * Copyright (C) 2012 ARM Ltd.
 */
#ifndef __ASM_THREAD_INFO_H
#define __ASM_THREAD_INFO_H

#include <linux/compiler.h>

#ifndef __ASSEMBLY__

struct task_struct;

#include <asm/memory.h>
#include <asm/stack_pointer.h>
#include <asm/types.h>

typedef unsigned long mm_segment_t;

/*
 * low level task data that entry.S needs immediate access to.
 */
struct thread_info {
	/* task flag
	信号pending就保存在其中 */
	unsigned long		flags;		/* low level flags */
	mm_segment_t		addr_limit;	/* address limit */
#ifdef CONFIG_ARM64_SW_TTBR0_PAN
	u64			ttbr0;		/* saved TTBR0_EL1 */
#endif
	union {
		u64		preempt_count;	/* 0 => preemptible, <0 => bug */
		struct {
		/* 支持大小端 */
#ifdef CONFIG_CPU_BIG_ENDIAN
			u32	need_resched;
			u32	count;
#else
			u32	count;
			u32	need_resched;
#endif
		} preempt;
	};
#ifdef CONFIG_SHADOW_CALL_STACK
	void			*scs_base;
	void			*scs_sp;
#endif
};

#define thread_saved_pc(tsk)	\
	((unsigned long)(tsk->thread.cpu_context.pc))
#define thread_saved_sp(tsk)	\
	((unsigned long)(tsk->thread.cpu_context.sp))
#define thread_saved_fp(tsk)	\
	((unsigned long)(tsk->thread.cpu_context.fp))

void arch_setup_new_exec(void);
#define arch_setup_new_exec     arch_setup_new_exec

void arch_release_task_struct(struct task_struct *tsk);

#endif

/* 
核心设计思想总结
- 延迟处理（Deferred Execution）：TIF 标志将“必须立即处理”的逻辑推迟到安全点
	（如 exit_to_user_mode_prepare()），避免在中断/原子上下文中执行复杂操作。
- 位图高效检测：多个标志打包进一个 unsigned long，通过 test_thread_flag() 或 
	tif_need_resched() 等内联函数实现零开销分支预测优化。
- 架构抽象与扩展：通用标志（0~2, 8~12, 18~21）跨架构复用；高位（≥3）留给特定 ISA 
	特性（ARM64 的 SVE/MTE/TBI 等），保持主线代码整洁。
- 安全与性能平衡：如 TIF_FOREIGN_FPSTATE 和 TIF_SVE 实现惰性上下文切换；
	TIF_NOTIFY_SIGNAL 替代重载的完整信号路径；TIF_SSBD 实现细粒度漏洞缓解。
*/

/* LQ：这些标识对应到的是内核中的什么成员呢？ */
/* TIF:thread info flag，也即struct thread_info { 中的flag标识
内核在关键路径（如返回用户态前、调度器切换时、系统调用入口/出口）会检查这些标志，以决定是否执行特定的延迟处理逻辑。

核心调度与信号管理：0、1、2、7、20 
	三者区别：SIGPENDING 走完整信号递送；NOTIFY_SIGNAL 仅跑内核回调；NOTIFY_RESUME 是架构无关的“返回前兜底钩子”。
系统调用追踪、审计与安全：8~12 
	统一通过 TIF_SYSCALL_WORK 检测，避免每个系统调用处理程序重复检查多个标志。
架构特定功能：3、6、22、23、24、25、26
调试、冻结与异常终止：4、5、18、19、21。
*/

/* 
含义及触发时机：有常规 POSIX 信号待递送。由 send_sig()/force_sig() 设置。
处理路径：返回用户态前调用 get_signal() → 构造信号帧 → 跳转至用户 handler
*/
#define TIF_SIGPENDING		0	/* signal pending */
/* 
含义及触发时机：需要重新调度。由定时器中断、唤醒队列、cond_resched() 等设置。
处理路径：退出到用户态或空闲循环中触发 schedule()
*/
#define TIF_NEED_RESCHED	1	/* rescheduling necessary */
/* 
含义及触发时机：返回用户态前需执行通用回调。作为“钩子”汇总多种轻量通知。
处理路径：统一调用 notify_resume()，分发至 perf/uprobe/trace 等子系统
*/
#define TIF_NOTIFY_RESUME	2	/* callback before returning to user */
/* 
含义及触发时机：当前 FPU/NEON 寄存器保存的是其他线程的状态。惰性浮点上下文切换优化。
处理路径：首次访问 FP 寄存器时触发保存/恢复，避免每次调度都刷寄存器
*/
#define TIF_FOREIGN_FPSTATE	3	/* CPU's FP state is not current's */
/* 
含义及触发时机：命中 userspace probe（uprobe）断点或单步。动态追踪用户代码。
处理路径：返回用户态前执行 uprobe 处理逻辑（替换指令、收集数据、恢复执行）
*/
#define TIF_UPROBE		4	/* uprobe breakpoint or singlestep */
/* 
含义及触发时机：返回用户态前校验段寄存器（历史遗留，主要面向 x86 FS/GS）。ARM64 通常未激活。	
处理路径：确保段基址指向 USER_DS，防内核越权访问
*/
#define TIF_FSCHECK		5	/* Check FS is USER_DS on return */
/* 
含义及触发时机：MTE（内存标签扩展）异步标签检查失败。ARMv8.5+ 特性。
处理路径：延迟报告至安全点（返回用户态或显式检查），避免同步异常破坏流水线
*/
#define TIF_MTE_ASYNC_FAULT	6	/* MTE Asynchronous Tag Check Fault */
/* 
含义及触发时机：存在轻量级异步信号通知（非完整 POSIX 信号）。常由 io_uring、task_work 设置。
处理路径：快速执行 task_work_run()，无需压栈构造信号帧，性能开销极低
*/
#define TIF_NOTIFY_SIGNAL	7	/* signal notifications exist */
/* 
含义及触发时机：ptrace 系统调用跟踪激活。调试器附加进程时设置。
处理路径：系统调用入口/出口调用 ptrace_syscall_trace()
*/
#define TIF_SYSCALL_TRACE	8	/* syscall trace active */
/* 
含义及触发时机：审计子系统要求记录该系统调用。由 audit_syscall_entry() 设置。
处理路径：写入 audit ring buffer，可能阻塞或过滤
*/
#define TIF_SYSCALL_AUDIT	9	/* syscall auditing */
/* 
含义及触发时机：ftrace 系统调用 tracepoint 启用。动态追踪基础设施使用。
处理路径：触发 sys_enter/sys_exit tracepoint
*/
#define TIF_SYSCALL_TRACEPOINT	10	/* syscall tracepoint for ftrace */
/* 
含义及触发时机：seccomp 沙箱过滤激活。容器/浏览器常用。
处理路径：系统调用入口执行 BPF 过滤器，可拦截、改写参数或 kill
*/
#define TIF_SECCOMP		11	/* syscall secure computing */
/* 
含义及触发时机：系统调用模拟模式。调试器或模拟器拦截 syscall 不实际执行。
处理路径：跳过真实 syscall，直接返回伪造值或陷入调试器
*/
#define TIF_SYSCALL_EMU		12	/* syscall emulation active */
/* 
含义及触发时机：已被 OOM Killer 选中为牺牲进程，正在终止。
处理路径：页面分配、锁等待等路径检测到该标志后快速失败（-ENOMEM/-EINTR），防死锁
*/
#define TIF_MEMDIE		18	/* is terminating due to OOM killer */
/* 
含义及触发时机：进程需进入冻结状态（挂起/休眠/容器 cgroup freezer）。
处理路径：调度器或显式检查点调用 refrigerator() 进入不可中断睡眠
*/
#define TIF_FREEZE		19
/* 
含义及触发时机：需恢复被临时修改的信号掩码。信号处理期间若使用 SA_RESETHAND 或显式改 mask，处理后置位。
处理路径：信号返回路径中恢复原始 blocked 掩码
*/
#define TIF_RESTORE_SIGMASK	20
/* 异常处理流程中会判断 单步调试 */
/* 
含义及触发时机：硬件/软件单步调试激活。ptrace 或 KGDB 使用。
处理路径：每条指令执行后触发调试异常，交由调试器处理
*/
#define TIF_SINGLESTEP		21
/* 
含义及触发时机：当前为 32 位兼容进程（AArch32）。影响 ABI、寄存器宽度、syscall 表选择。
处理路径：路由至 compat_sys_* 表，调整栈对齐与指针大小
*/
#define TIF_32BIT		22	/* 32bit process */
/* 
含义及触发时机：SVE（可伸缩向量扩展）寄存器正在使用。ARMv8.2+ 特性。
处理路径：控制 SVE 状态惰性保存/恢复，与 NEON 互斥管理
*/
#define TIF_SVE			23	/* Scalable Vector Extension in use */
/* 
含义及触发时机：execve() 后继承 SVE 向量长度策略。配合 prctl(PR_SVE_SET_VL_ONEXEC) 使用。
处理路径：exec 路径中决定是否重置或保留 VL
*/
#define TIF_SVE_VL_INHERIT	24	/* Inherit sve_vl_onexec across exec */
/* 
含义及触发时机：请求开启 SSB（Speculative Store Bypass）缓解。防御 Spectre v4。
处理路径：切换任务时写 SPEC_CTRL_EL0 寄存器，按任务隔离漏洞缓解策略
*/
#define TIF_SSBD		25	/* Wants SSB mitigation */
/* 
含义及触发时机：允许带标签的用户地址（Top Byte Ignore / MTE / PAC）。
处理路径：地址转换时忽略高字节标签，支持用户态内存安全特性
*/
#define TIF_TAGGED_ADDR		26	/* Allow tagged user addresses */

#define _TIF_SIGPENDING		(1 << TIF_SIGPENDING)
#define _TIF_NEED_RESCHED	(1 << TIF_NEED_RESCHED)
#define _TIF_NOTIFY_RESUME	(1 << TIF_NOTIFY_RESUME)
#define _TIF_FOREIGN_FPSTATE	(1 << TIF_FOREIGN_FPSTATE)
#define _TIF_SYSCALL_TRACE	(1 << TIF_SYSCALL_TRACE)
#define _TIF_SYSCALL_AUDIT	(1 << TIF_SYSCALL_AUDIT)
#define _TIF_SYSCALL_TRACEPOINT	(1 << TIF_SYSCALL_TRACEPOINT)
#define _TIF_SECCOMP		(1 << TIF_SECCOMP)
#define _TIF_SYSCALL_EMU	(1 << TIF_SYSCALL_EMU)
#define _TIF_UPROBE		(1 << TIF_UPROBE)
#define _TIF_FSCHECK		(1 << TIF_FSCHECK)
#define _TIF_SINGLESTEP		(1 << TIF_SINGLESTEP)
#define _TIF_32BIT		(1 << TIF_32BIT)
#define _TIF_SVE		(1 << TIF_SVE)
#define _TIF_MTE_ASYNC_FAULT	(1 << TIF_MTE_ASYNC_FAULT)
#define _TIF_NOTIFY_SIGNAL	(1 << TIF_NOTIFY_SIGNAL)

#define _TIF_WORK_MASK		(_TIF_NEED_RESCHED | _TIF_SIGPENDING | \
				 _TIF_NOTIFY_RESUME | _TIF_FOREIGN_FPSTATE | \
				 _TIF_UPROBE | _TIF_FSCHECK | _TIF_MTE_ASYNC_FAULT | \
				 _TIF_NOTIFY_SIGNAL)

#define _TIF_SYSCALL_WORK	(_TIF_SYSCALL_TRACE | _TIF_SYSCALL_AUDIT | \
				 _TIF_SYSCALL_TRACEPOINT | _TIF_SECCOMP | \
				 _TIF_SYSCALL_EMU)

/* 影子调用栈 */
#ifdef CONFIG_SHADOW_CALL_STACK
#define INIT_SCS							\
	.scs_base	= init_shadow_call_stack,			\
	.scs_sp		= init_shadow_call_stack,
#else
#define INIT_SCS
#endif

#define INIT_THREAD_INFO(tsk)						\
{									\
	.flags		= _TIF_FOREIGN_FPSTATE,				\
	.preempt_count	= INIT_PREEMPT_COUNT,				\
	.addr_limit	= KERNEL_DS,					\
	INIT_SCS							\
}

#endif /* __ASM_THREAD_INFO_H */
