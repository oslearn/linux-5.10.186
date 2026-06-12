/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_SIGNAL_TYPES_H
#define _LINUX_SIGNAL_TYPES_H

/*
 * Basic signal handling related data type definitions:
 */

#include <linux/list.h>
#include <uapi/linux/signal.h>

typedef struct kernel_siginfo {
	__SIGINFO;
} kernel_siginfo_t;

/*
 * Real Time signals may be queued.
 */

 /* 节点结构体，用于保存信号相关的信息，用于加入到pending队列中 */
struct sigqueue {
	struct list_head list;
	int flags;
	/* 信号相关信息 */
	kernel_siginfo_t info;
	struct user_struct *user;
};

/* flags values. */
#define SIGQUEUE_PREALLOC	1

/* 待处理信号信息，通过list关联到task->pending或者task->signal->shared_pending中
这里signal为待处理信号的位图列表 */
struct sigpending {
	/* 待处理信号的链表，成员为struct sigqueue结构体，见上、包括了信号的基本信息 */
	struct list_head list;
	/* 待处理信号的位图 */
	sigset_t signal;
};

/* 信号处理函数相关信息 */
struct sigaction {
#ifndef __ARCH_HAS_IRIX_SIGACTION
	/* 指向信号处理函数 */
	__sighandler_t	sa_handler;
	/* 信号处理特性，如SA_ONESHOT就是表示信号处理函数注册后只被执行一次，执行完后信号又恢复默认行为 */
	unsigned long	sa_flags;
#else
	unsigned int	sa_flags;
	__sighandler_t	sa_handler;
#endif
#ifdef __ARCH_HAS_SA_RESTORER
	__sigrestore_t sa_restorer;
#endif
	/* 信号屏蔽相关 */
	sigset_t	sa_mask;	/* mask last for extensibility */
};

/* 传递信号处理函数 */
struct k_sigaction {
	struct sigaction sa;
#ifdef __ARCH_HAS_KA_RESTORER
	__sigrestore_t ka_restorer;
#endif
};

#ifdef CONFIG_OLD_SIGACTION
struct old_sigaction {
	__sighandler_t sa_handler;
	old_sigset_t sa_mask;
	unsigned long sa_flags;
	__sigrestore_t sa_restorer;
};
#endif

struct ksignal {
	/* 信号处理函数？？？ */
	struct k_sigaction ka;
	/* 信号信息 */
	kernel_siginfo_t info;
	/* 信号值 */
	int sig;
};

#endif /* _LINUX_SIGNAL_TYPES_H */
