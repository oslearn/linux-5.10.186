/* SPDX-License-Identifier: GPL-2.0 */
/*
 * linux/cgroup-defs.h - basic definitions for cgroup
 *
 * This file provides basic type and interface.  Include this file directly
 * only if necessary to avoid cyclic dependencies.
 */
#ifndef _LINUX_CGROUP_DEFS_H
#define _LINUX_CGROUP_DEFS_H

#include <linux/limits.h>
#include <linux/list.h>
#include <linux/idr.h>
#include <linux/wait.h>
#include <linux/mutex.h>
#include <linux/rcupdate.h>
#include <linux/refcount.h>
#include <linux/percpu-refcount.h>
#include <linux/percpu-rwsem.h>
#include <linux/u64_stats_sync.h>
#include <linux/workqueue.h>
#include <linux/bpf-cgroup.h>
#include <linux/psi_types.h>

#ifdef CONFIG_CGROUPS

struct cgroup;
struct cgroup_root;
struct cgroup_subsys;
struct cgroup_taskset;
struct kernfs_node;
struct kernfs_ops;
struct kernfs_open_file;
struct seq_file;
struct poll_table_struct;

#define MAX_CGROUP_TYPE_NAMELEN 32
#define MAX_CGROUP_ROOT_NAMELEN 64
#define MAX_CFTYPE_NAME		64

/* define the enumeration of all cgroup subsystems */
#define SUBSYS(_x) _x ## _cgrp_id,
enum cgroup_subsys_id {
#include <linux/cgroup_subsys.h>
	CGROUP_SUBSYS_COUNT,
};
#undef SUBSYS

/* bits in struct cgroup_subsys_state flags field */
enum {
	CSS_NO_REF	= (1 << 0), /* no reference counting for this css */
	CSS_ONLINE	= (1 << 1), /* between ->css_online() and ->css_offline() */
	CSS_RELEASED	= (1 << 2), /* refcnt reached zero, released */
	CSS_VISIBLE	= (1 << 3), /* css is visible to userland */
	CSS_DYING	= (1 << 4), /* css is dying */
};

/* bits in struct cgroup flags field */
enum {
	/* Control Group requires release notifications to userspace */
	CGRP_NOTIFY_ON_RELEASE,
	/*
	 * Clone the parent's configuration when creating a new child
	 * cpuset cgroup.  For historical reasons, this option can be
	 * specified at mount time and thus is implemented here.
	 */
	CGRP_CPUSET_CLONE_CHILDREN,

	/* Control group has to be frozen. */
	CGRP_FREEZE,

	/* Cgroup is frozen. */
	CGRP_FROZEN,
};

/* cgroup_root->flags */
enum {
	CGRP_ROOT_NOPREFIX	= (1 << 1), /* mounted subsystems have no named prefix */
	CGRP_ROOT_XATTR		= (1 << 2), /* supports extended attributes */

	/*
	 * Consider namespaces as delegation boundaries.  If this flag is
	 * set, controller specific interface files in a namespace root
	 * aren't writeable from inside the namespace.
	 */
	CGRP_ROOT_NS_DELEGATE	= (1 << 3),

	/*
	 * Enable cpuset controller in v1 cgroup to use v2 behavior.
	 */
	CGRP_ROOT_CPUSET_V2_MODE = (1 << 4),

	/*
	 * Enable legacy local memory.events.
	 */
	CGRP_ROOT_MEMORY_LOCAL_EVENTS = (1 << 5),

	/*
	 * Enable recursive subtree protection
	 */
	CGRP_ROOT_MEMORY_RECURSIVE_PROT = (1 << 6),
};

/* cftype->flags */
enum {
	CFTYPE_ONLY_ON_ROOT	= (1 << 0),	/* only create on root cgrp */
	CFTYPE_NOT_ON_ROOT	= (1 << 1),	/* don't create on root cgrp */
	CFTYPE_NS_DELEGATABLE	= (1 << 2),	/* writeable beyond delegation boundaries */

	CFTYPE_NO_PREFIX	= (1 << 3),	/* (DON'T USE FOR NEW FILES) no subsys prefix */
	CFTYPE_WORLD_WRITABLE	= (1 << 4),	/* (DON'T USE FOR NEW FILES) S_IWUGO */
	CFTYPE_DEBUG		= (1 << 5),	/* create when cgroup_debug */

	/* internal flags, do not use outside cgroup core proper */
	__CFTYPE_ONLY_ON_DFL	= (1 << 16),	/* only on default hierarchy */
	__CFTYPE_NOT_ON_DFL	= (1 << 17),	/* not on default hierarchy */
};

/*
 * cgroup_file is the handle for a file instance created in a cgroup which
 * is used, for example, to generate file changed notifications.  This can
 * be obtained by setting cftype->file_offset.
 */
struct cgroup_file {
	/* do not access any fields from outside cgroup core */
	struct kernfs_node *kn;
	unsigned long notified_at;
	struct timer_list notify_timer;
};

/*
 * Per-subsystem/per-cgroup state maintained by the system.  This is the
 * fundamental structural building block that controllers deal with.
 *
 * Fields marked with "PI:" are public and immutable and may be accessed
 * directly without synchronization.
 */
/*
 * 由系统维护的、针对每个子系统（subsystem）和每个 cgroup 的状态信息。
 * 这是控制器（controllers）所操作的基本结构构建块。
 *
 * 标记为 "PI:" 的字段是公共且不可变的，可以直接访问，无需进行同步保护。
 */

 /* 该结构体用于 包括cgroup自生的状态以及子系统的状态 */
 /* cgroup中子系统结构体是唯一的，但是子系统状态时各cgroup独有的 */
struct cgroup_subsys_state {
	/* PI: the cgroup that this css is attached to */
	struct cgroup *cgroup;

	/* PI: the cgroup subsystem that this css is attached to */
	struct cgroup_subsys *ss;

	/* reference count - access via css_[try]get() and css_put() */
	struct percpu_ref refcnt;

	/* siblings list anchored at the parent's ->children */
	struct list_head sibling;
	struct list_head children;

	/* flush target list anchored at cgrp->rstat_css_list */
	struct list_head rstat_css_node;

	/*
	 * PI: Subsys-unique ID.  0 is unused and root is always 1.  The
	 * matching css can be looked up using css_from_id().
	 */
	int id;

	unsigned int flags;

	/*
	 * Monotonically increasing unique serial number which defines a
	 * uniform order among all csses.  It's guaranteed that all
	 * ->children lists are in the ascending order of ->serial_nr and
	 * used to allow interrupting and resuming iterations.
	 */
	u64 serial_nr;

	/*
	 * Incremented by online self and children.  Used to guarantee that
	 * parents are not offlined before their children.
	 */
	atomic_t online_cnt;

	/* percpu_ref killing and RCU release */
	struct work_struct destroy_work;
	struct rcu_work destroy_rwork;

	/*
	 * PI: the parent css.	Placed here for cache proximity to following
	 * fields of the containing structure.
	 */
	struct cgroup_subsys_state *parent;
};

/*
 * A css_set is a structure holding pointers to a set of
 * cgroup_subsys_state objects. This saves space in the task struct
 * object and speeds up fork()/exit(), since a single inc/dec and a
 * list_add()/del() can bump the reference count on the entire cgroup
 * set for a task.
 */
/*
 * css_set 是一个持有指向一组 cgroup_subsys_state 对象指针的结构体。
 * 这种设计节省了 task_struct 对象的空间，并加快了 fork()/exit() 的速度，
 * 因为只需进行一次引用计数的增减（inc/dec）以及一次链表添加/删除操作（list_add()/del()），
 * 即可更新任务所属整个 cgroup 集合的引用计数。
 */
/*
主要作用是解耦“任务（Task）”与“cgroup 层级/子系统状态”之间的直接绑定，
通过引入中间层来实现高效的资源查找、共享和迁移 
 */
struct css_set {
	/*
	 * Set of subsystem states, one for each subsystem. This array is
	 * immutable after creation apart from the init_css_set during
	 * subsystem registration (at boot time).
	 */
	/* 该数组在创建后是不可变的， 除了在子系统注册期间（启动时）对 init_css_set 的修改。 */
	/* 访问任务资源限制是，直接task->css_set->subsys[ssid] */
	struct cgroup_subsys_state *subsys[CGROUP_SUBSYS_COUNT];

	/* reference count */
	/* 记录有多少个任务（task_struct）正在使用这个 css_set
	当计数归零时，该 css_set 被销毁。 */
	refcount_t refcount;

	/*
	 * For a domain cgroup, the following points to self.  If threaded,
	 * to the matching cset of the nearest domain ancestor.  The
	 * dom_cset provides access to the domain cgroup and its csses to
	 * which domain level resource consumptions should be charged.
	 */
	/* 
	对于普通（Domain）cgroup：指向自身 (self)。
	对于线程化（Threaded）cgroup：指向其最近的祖先 Domain cgroup 对应的 css_set。
	原理：线程化 cgroup 本身不独立持有资源配额（如内存上限），它们的资源消耗会计入其 Domain 祖先。
	因此，当线程化任务需要查询资源限制时，内核通过 dom_cset 跳转到祖先的 css_set 来获取正确的 subsys 指针。
	 */
	struct css_set *dom_cset;

	/* the default cgroup associated with this css_set */
	/* 指向该 css_set 所关联的**默认层级（default hierarchy）**中的主 cgroup 对象 */
	/* 虽然 subsys[] 数组包含了各个子系统的状态，但 dfl_cgrp 提供了回到文件系统层级结构的入口。
	它主要用于确定任务在 cgroup 树中的位置，以及处理非子系统特定的属性（如冻结状态、通知事件等） */
	struct cgroup *dfl_cgrp;

	/* internal task count, protected by css_set_lock */
	/* 当前使用该 css_set 的任务数量。用于快速判断 css_set 是否为空。 */
	int nr_tasks;

	/*
	 * Lists running through all tasks using this cgroup group.
	 * mg_tasks lists tasks which belong to this cset but are in the
	 * process of being migrated out or in.  Protected by
	 * css_set_rwsem, but, during migration, once tasks are moved to
	 * mg_tasks, it can be read safely while holding cgroup_mutex.
	 */
	/* 双向链表头，链接所有当前属于该 css_set 的 task_struct。
内核可以通过遍历此链表，快速找到所有受同一组 cgroup 限制影响的进程。 */
	struct list_head tasks;
	/* 在任务迁移过程中，任务会从 tasks 链表暂时移动到 mg_tasks 链表。
目的：区分“稳定状态”的任务和“正在迁移中”的任务，防止在迁移过程中出现竞态条件或统计错误。 */
	struct list_head mg_tasks;
	/* 链接那些正在退出（exit）但尚未完全清理的任务 */
	struct list_head dying_tasks;

	/* all css_task_iters currently walking this cset */
	/* 用于跟踪当前正在遍历该 css_set 任务链表的迭代器。
	防止在遍历过程中链表被修改导致崩溃（类似 RCU 遍历的保护机制） */
	struct list_head task_iters;

	/*
	 * On the default hierarhcy, ->subsys[ssid] may point to a css
	 * attached to an ancestor instead of the cgroup this css_set is
	 * associated with.  The following node is anchored at
	 * ->subsys[ssid]->cgroup->e_csets[ssid] and provides a way to
	 * iterate through all css's attached to a given cgroup.
	 */

	/*
	* 在默认层级结构中，->subsys[ssid] 可能指向附加到祖先 cgroup 的 css，
	* 而非当前 css_set 所关联的 cgroup。
	* 以下节点锚定于 ->subsys[ssid]->cgroup->e_csets[ssid]，
	* 并提供了一种遍历附加到给定 cgroup 的所有 css 的方法。
	*/

	/* 这是一个反向指针。每个 cgroup 结构体中有一个 e_csets[ssid] 链表，
	包含所有有效使用该 cgroup 某子系统状态的 css_set。

作用：允许内核从 cgroup 出发，快速找到所有受其限制的 css_set（进而找到所有任务）。
这对于实现“递归统计”或“向所有子任务发送信号”非常重要。

注意：在 v2 中，由于继承关系，一个 css_set 的 subsys[i] 可能指向祖先 cgroup 的 css。
e_cset_node 确保它能正确挂在实际生效的那个 cgroup 的链表上。 */
	struct list_head e_cset_node[CGROUP_SUBSYS_COUNT];

	/* all threaded csets whose ->dom_cset points to this cset */
	/* 用于维护链表，将所有指向同一个 dom_cset 的线程化 css_set 链接起来。
	这有助于在 Domain cgroup 销毁或统计时，快速找到所有相关的线程化后代 */
	struct list_head threaded_csets;
	struct list_head threaded_csets_node;

	/*
	 * List running through all cgroup groups in the same hash
	 * slot. Protected by css_set_lock
	 */
	/* 
	css_set 被存储在一个全局哈希表 cgroup_table 中。
	作用：当创建一个新任务或迁移任务时，内核需要根据目标 cgroup 组合计算哈希值，
	并在表中查找是否已存在相同的 css_set。如果存在，直接复用（增加引用计数）；
	如果不存在，才创建新的。这是性能优化的关键。
	 */
	struct hlist_node hlist;

	/*
	 * List of cgrp_cset_links pointing at cgroups referenced from this
	 * css_set.  Protected by css_set_lock.
	 */
	/* 
	链接到 cgrp_cset_link 结构体。因为一个 css_set 可能涉及多个 cgroup（不同子系统可能位于
	不同的逻辑层级， 尽管 v2 是统一层级，但内部实现仍保留了这种链接以处理复杂情况），
	这个链表记录了该 css_set 与哪些 cgroup 对象有关联。
	 */
	struct list_head cgrp_links;


/* 
这些字段专门用于原子性任务迁移过程。
场景：当将一组任务从 Cgroup A 移动到 Cgroup B 时。
mg_src_cgrp / mg_dst_cgrp：记录迁移的源和目标 cgroup。
mg_dst_cset：预先计算好的、任务迁移后将归属的新 css_set。
mg_node 等：将这些 css_set 链接到全局的迁移队列中，确保在迁移事务提交前，
	所有相关的资源预检查（如内存是否足够）都已通过。如果任何一步失败，整个迁移可以回滚。
*/
	/*
	 * List of csets participating in the on-going migration either as
	 * source or destination.  Protected by cgroup_mutex.
	 */
	struct list_head mg_src_preload_node;
	struct list_head mg_dst_preload_node;
	struct list_head mg_node;

	/*
	 * If this cset is acting as the source of migration the following
	 * two fields are set.  mg_src_cgrp and mg_dst_cgrp are
	 * respectively the source and destination cgroups of the on-going
	 * migration.  mg_dst_cset is the destination cset the target tasks
	 * on this cset should be migrated to.  Protected by cgroup_mutex.
	 */
	struct cgroup *mg_src_cgrp;
	struct cgroup *mg_dst_cgrp;
	struct css_set *mg_dst_cset;

	/* dead and being drained, ignore for migration */
	/* 标记该 css_set 是否已失效。在迁移过程中，源 css_set 可能被标记为 dead，
	表示不再接受新任务，但仍需等待现有任务迁移完毕。 */
	bool dead;

	/* For RCU-protected deletion */
	/* 用于 RCU（Read-Copy-Update）机制。由于 task->cgroups 的读取是无锁的（通过 RCU 保护），
	当 css_set 被释放时，必须延迟释放，确保所有正在读取它的 CPU 核心都已经退出了临界区 */
	struct rcu_head rcu_head;
};

struct cgroup_base_stat {
	struct task_cputime cputime;
};

/*
 * rstat - cgroup scalable recursive statistics.  Accounting is done
 * per-cpu in cgroup_rstat_cpu which is then lazily propagated up the
 * hierarchy on reads.
 *
 * When a stat gets updated, the cgroup_rstat_cpu and its ancestors are
 * linked into the updated tree.  On the following read, propagation only
 * considers and consumes the updated tree.  This makes reading O(the
 * number of descendants which have been active since last read) instead of
 * O(the total number of descendants).
 *
 * This is important because there can be a lot of (draining) cgroups which
 * aren't active and stat may be read frequently.  The combination can
 * become very expensive.  By propagating selectively, increasing reading
 * frequency decreases the cost of each read.
 *
 * This struct hosts both the fields which implement the above -
 * updated_children and updated_next - and the fields which track basic
 * resource statistics on top of it - bsync, bstat and last_bstat.
 */
/*
 * rstat - cgroup 可扩展的递归统计机制。统计工作以每 CPU（per-cpu）的方式
 * 在 cgroup_rstat_cpu 结构中进行，然后在读取时懒式地（lazily）向上传播
 * 至层级结构中的祖先节点。
 *
 * 当某项统计数据被更新时，该 cgroup_rstat_cpu 及其祖先节点会被链接到
 * “已更新树”（updated tree）中。在下一次读取操作时，传播过程仅考虑并
 * 消耗这棵“已更新树”。这使得读取操作的时间复杂度从 O(后代总数) 降低为
 * O(自上次读取以来处于活跃状态的后代数量)。
 *
 * 这一点至关重要，因为系统中可能存在大量处于排空（draining）状态且并不
 * 活跃的 cgroup，而统计信息可能会被频繁读取。如果采用全量遍历，这种组合
 * 会导致极高的性能开销。通过选择性传播，读取频率越高，单次读取的成本反而越低。
 *
 * 此结构体既包含了实现上述机制的字段（updated_children 和 updated_next），
 * 也包含了在此基础上跟踪基本资源统计信息的字段（bsync, bstat 和 last_bstat）。
 */
/* 结构体用于**每 CPU（per-CPU）**存储单个 cgroup 的资源统计信息。
它的设计目标是高效地收集、聚合和传播统计数据，特别是在高并发场景下减少锁竞争。 */
struct cgroup_rstat_cpu {
	/*
	 * ->bsync protects ->bstat.  These are the only fields which get
	 * updated in the hot path.
	 */
	/* 步保护字段 bstat
	在 SMP（对称多处理）系统中，当一个 CPU 正在更新统计值（如字节数、任务数等 64 位整数）时，
		另一个 CPU 可能正在读取这些值。
	由于 64 位变量在 32 位架构上可能需要两次内存访问才能读完，或者即使是在 64 位架构上也需要保证原子性语义，
		直接读取可能导致读到“撕裂”的值（即高 32 位和低 32 位来自不同的更新时刻）。
	u64_stats_sync 提供了一种轻量级的同步机制（通常基于序列计数器 seqcount 或类似的无锁算法），
		允许读者检测到写入者是否正在进行更新，从而重试读取以获得一致的数据快照。
	关键点：这是“热路径”（hot path，即频繁执行的路径）中唯一需要同步保护的字段，因为它保护的是实际变化的统计数据。
	 */
	struct u64_stats_sync bsync;
	/* 
	当前 CPU 上该 cgroup 的累计基础统计值
	这是一个累积计数器，记录了自该 cgroup 创建以来，在当前 CPU 上发生的所有资源使用量（如 I/O 字节数、CPU 时间等）。
	它是“热路径”中被频繁更新的字段。每当有任务在该 CPU 上运行并产生资源消耗时，这个值就会增加。
	由 bsync 保护，确保读写一致性。
	*/
/* 这里仅包括是时间信息 */
	struct cgroup_base_stat bstat;

	/*
	 * Snapshots at the last reading.  These are used to calculate the
	 * deltas to propagate to the global counters.
	 */
	/* 上一次读取/刷新统计信息时的快照值。
用于计算增量（delta）。
当用户空间（如通过 cgroup.stat 文件）或内核其他部分请求读取 cgroup 统计信息时，
系统不会简单地返回 bstat 的当前值，而是需要知道“自从上次报告以来增加了多少”。
	计算公式为：delta = bstat - last_bstat。
计算出 delta 后，系统会将这个增量向上传播到父 cgroup，并更新 last_bstat = bstat，为下一次计算做准备。
这个字段不在热路径中频繁更新，只在统计刷新（flush）时更新。
	 */
	struct cgroup_base_stat last_bstat;

	/*
	 * Child cgroups with stat updates on this cpu since the last read
	 * are linked on the parent's ->updated_children through
	 * ->updated_next.
	 *
	 * In addition to being more compact, singly-linked list pointing
	 * to the cgroup makes it unnecessary for each per-cpu struct to
	 * point back to the associated cgroup.
	 *
	 * Protected by per-cpu cgroup_rstat_cpu_lock.
	 */
	/*
	 * 自上次读取以来，在此 CPU 上有统计更新的子 cgroup，
	 * 会通过 ->updated_next 字段链接到其父 cgroup 的 ->updated_children 链表中。
	 *
	 * 这种指向 cgroup 的单向链表设计不仅更加紧凑，
	 * 还使得每个 per-cpu 结构体无需再包含指向其关联 cgroup 的反向指针。
	 *
	 * 受每 CPU 的 cgroup_rstat_cpu_lock 锁保护。
	 */

/* 
作用：指向一个链表头，该链表包含所有在此 CPU 上有统计更新且尚未被刷新的子 cgroup。
详解：
这是一个优化机制，用于避免遍历整个 cgroup 树来查找哪些子节点需要更新。
当某个子 cgroup 的 bstat 发生变化时，它会被链接到这个列表中（通过其自身的 updated_next 指针）。
这个列表属于父 cgroup 的 per-CPU 数据。也就是说，父 cgroup 的 updated_children 指向的是它的直接子 cgroups 中那些在本 CPU 上有活动的节点。
终止条件：注释中提到 “terminated by self cgroup”，这意味着链表的最后一个节点会指向自己（或者用特殊标记表示结束），这是一种常见的内核链表技巧，用于简化遍历逻辑。
保护锁：由每 CPU 的 cgroup_rstat_cpu_lock 保护。
 */

	struct cgroup *updated_children;	/* terminated by self cgroup */
	struct cgroup *updated_next;		/* NULL iff not on the list */
};

struct cgroup_freezer_state {
	/* Should the cgroup and its descendants be frozen. */
	bool freeze;

	/* Should the cgroup actually be frozen? */
	int e_freeze;

	/* Fields below are protected by css_set_lock */

	/* Number of frozen descendant cgroups */
	int nr_frozen_descendants;

	/*
	 * Number of tasks, which are counted as frozen:
	 * frozen, SIGSTOPped, and PTRACEd.
	 */
	int nr_frozen_tasks;
};

struct cgroup {
	/* self css with NULL ->ss, points back to this cgroup */
	/* 这是该 cgroup 自身的 cgroup_subsys_state (css)。在 Cgroup v2 the "unified hierarchy"
	模型中，每个 cgroup 都有一个对应的 css。注释提到它的 ->ss 成员为 NULL，并且它指回这个
	 cgroup本身。它是该 cgroup在子系统眼中的“本体”。 */
	 /* 也即用于cgroup自生的状态管理，css结构体 */
	struct cgroup_subsys_state self;

	unsigned long flags;		/* "unsigned long" so bitops work */

	/*
	 * The depth this cgroup is at.  The root is at depth zero and each
	 * step down the hierarchy increments the level.  This along with
	 * ancestor_ids[] can determine whether a given cgroup is a
	 * descendant of another without traversing the hierarchy.
	 */
/*
 * 该 cgroup 在层级结构中的深度。根节点的深度为零，每向下进入一层子节点，深度值加一。
 * 结合 ancestor_ids[] 数组，无需遍历层级树即可判断某个 cgroup 是否为另一个 cgroup 的后代。
 */
	/* 当前 cgroup在层级树中的深度。 root cgroup 为 0每向下一层加 1。
	这有助于快速判断祖先/后代关系无需遍历链表 */
	/* 在创建cgroup时，结构体末尾的变成数组的分配就是根据parent的level值+1分配的空间 */
	int level;

	/* Maximum allowed descent tree depth */
	/* 允许的最大子树深度。用于防止过深的嵌套导致性能问题或栈溢出 */
	int max_depth;

	/*
	 * Keep track of total numbers of visible and dying descent cgroups.
	 * Dying cgroups are cgroups which were deleted by a user,
	 * but are still existing because someone else is holding a reference.
	 * max_descendants is a maximum allowed number of descent cgroups.
	 *
	 * nr_descendants and nr_dying_descendants are protected
	 * by cgroup_mutex and css_set_lock. It's fine to read them holding
	 * any of cgroup_mutex and css_set_lock; for writing both locks
	 * should be held.
	 */
/*
 * 跟踪可见的后代 cgroup 总数以及正在消亡（dying）的后代 cgroup 总数。
 * “正在消亡”的 cgroup 是指已被用户删除，但因仍有其他持有者引用而尚未完全销毁、依然存在的 cgroup。
 * max_descendants 表示允许的最大后代 cgroup 数量。
 *
 * nr_descendants 和 nr_dying_descendants 受 cgroup_mutex 和 css_set_lock 保护。
 * 读取这两个变量时，只需持有 cgroup_mutex 或 css_set_lock 中的任意一个即可；
 * 但写入这两个变量时，必须同时持有这两个锁。
 */
	/* 当前存活的可见后代 cgroup 数量 */
	int nr_descendants;
	/* “濒死”的后代 cgroup 数量。这些 cgroup 已被用户删除（rmdir），
	但由于仍有引用（如持有文件描述符或任务尚未完全迁移），它们仍存在于内存中 */
	int nr_dying_descendants;
	/* 允许的最大后代数量限制 */
	int max_descendants;

	/*
	 * Each non-empty css_set associated with this cgroup contributes
	 * one to nr_populated_csets.  The counter is zero iff this cgroup
	 * doesn't have any tasks.
	 *
	 * All children which have non-zero nr_populated_csets and/or
	 * nr_populated_children of their own contribute one to either
	 * nr_populated_domain_children or nr_populated_threaded_children
	 * depending on their type.  Each counter is zero iff all cgroups
	 * of the type in the subtree proper don't have any tasks.
	 */
/*
 * 每个与该 cgroup 关联的非空 css_set 都会使 nr_populated_csets 计数器加一。
 * 当且仅当该 cgroup 没有任何任务时，此计数器为零。
 *
 * 所有自身具有非零 nr_populated_csets 和/或 nr_populated_children 的子节点，
 * 会根据其类型（domain 或 threaded），分别使 nr_populated_domain_children 
 * 或 nr_populated_threaded_children 计数器加一。
 * 当且仅当该子树中相应类型的所有 cgroup 都没有任何任务时，对应的计数器才为零。
 */
	/* 关联到此 cgroup 且非空的 css_set 数量。如果为 0，表示此 cgroup 中没有任何任务（tasks） */
	int nr_populated_csets;
	/* 统计子树中“有任务”的子 cgroup 数量。分为 domain 类型和 threaded 类型。如果为 0，表示整个子树下都没有任务。 */
	int nr_populated_domain_children;
	int nr_populated_threaded_children;

	/* 活着的 threaded 子 cgroup 的数量 */
	int nr_threaded_children;	/* # of live threaded child cgroups */

	/* 指向 kernfs 节点的指针。Kernfs 是 sysfs/cgroupfs 的基础文件系统层。这是用户在 /sys/fs/cgroup/... 
	中看到目录的底层表示 */
	struct kernfs_node *kn;		/* cgroup kernfs entry */
	/* 对应 cgroup.procs 文件的句柄。用于查看或移动该 cgroup 中的线程组领导者的 PID */
	struct cgroup_file procs_file;	/* handle for "cgroup.procs" */
	/* 对应 cgroup.events 文件的句柄。用于通知用户空间事件（如 cgroup 变为空、冻结状态变化等） */
	struct cgroup_file events_file;	/* handle for "cgroup.events" */

	/*
	 * The bitmask of subsystems enabled on the child cgroups.
	 * ->subtree_control is the one configured through
	 * "cgroup.subtree_control" while ->child_ss_mask is the effective
	 * one which may have more subsystems enabled.  Controller knobs
	 * are made available iff it's enabled in ->subtree_control.
	 */
	/* 用户通过写入 cgroup.subtree_control 文件显式启用的子系统 bitmask。
	只有在这里启用的控制器，其控制文件才会在子 cgroup 中可见。 */
	u16 subtree_control;
	/* 实际生效的子系统 bitmask。可能比 subtree_control 更多，因为某些子系统可能被祖先强制启用或继承。 */
	u16 subtree_ss_mask;
	/* 用于在修改配置过程中保存旧状态，以便在出错时回滚或进行过渡处理。 */
	u16 old_subtree_control;
	u16 old_subtree_ss_mask;

	/* Private pointers for each registered subsystem */
	/* 这是一个指针数组，每个元素指向一个特定子系统（如 cpu, memory, io, pids 等）
	在此 cgroup 上的状态结构（cgroup_subsys_state）
	__rcu: 表示这些指针受 RCU (Read-Copy-Update) 保护，允许无锁读取，适合高频访问场景。 */
	struct cgroup_subsys_state __rcu *subsys[CGROUP_SUBSYS_COUNT];

	/* 指向所属的 cgroup 根节点。一个系统可以有多个 cgroup 层次结构（尽管 v2 推荐统一层级） */
	struct cgroup_root *root;

	/*
	 * List of cgrp_cset_links pointing at css_sets with tasks in this
	 * cgroup.  Protected by css_set_lock.
	 */
	/* 链表头，指向那些在此 cgroup 中包含任务的 css_set 的 cgrp_cset_link 链表。css_set 是一组 css 的集合，代表一组具有相同 cgroup 归属的任务 */
	struct list_head cset_links;

	/*
	 * On the default hierarchy, a css_set for a cgroup with some
	 * susbsys disabled will point to css's which are associated with
	 * the closest ancestor which has the subsys enabled.  The
	 * following lists all css_sets which point to this cgroup's css
	 * for the given subsystem.
	 */
/*
 * 在默认层级结构（default hierarchy）中，如果某个 cgroup 禁用了某些子系统，
 * 那么与该 cgroup 关联的 css_set 将指向最近的、启用了该子系统的祖先 cgroup 所对应的 css。
 * 下面的列表包含了所有针对给定子系统、其指针指向本 cgroup 的 css 的 css_set。
 */
	/* Effective css_sets。在默认层级结构中，如果某个子系统在当前 cgroup 被禁用，
	任务会继承最近祖先中启用该子系统的 css。这个列表记录了哪些 css_set 有效地指向
	了当前 cgroup 的某个子系统 css */
	struct list_head e_csets[CGROUP_SUBSYS_COUNT];

	/* Domain 与 Threaded 支持 */
	/*
	 * If !threaded, self.  If threaded, it points to the nearest
	 * domain ancestor.  Inside a threaded subtree, cgroups are exempt
	 * from process granularity and no-internal-task constraint.
	 * Domain level resource consumptions which aren't tied to a
	 * specific task are charged to the dom_cgrp.
	 */ 
	/*
	* 如果当前 cgroup 不是 threaded（线程化）类型，则指向自身；如果是 threaded 类型，则指向最近的 domain（域）祖先。
	* 在线程化子树内部，cgroup 不受进程粒度限制以及“内部无任务”约束的限制。
	* 那些不与特定任务绑定的域级资源消耗，将计入 dom_cgrp。
	*/

	/* 
	如果当前 cgroup 是 domain 类型，它指向自己。
	如果当前 cgroup 是 threaded 类型，它指向最近的 domain ancestor（域祖先）。
	作用: 在 threaded 子树中，资源消耗（如内存压力、CPU 带宽）如果不绑定到具体任务，
	则计费到这个 dom_cgrp。这解决了内部节点不能独立承担资源压力的问题。
	 */
	struct cgroup *dom_cgrp;
	struct cgroup *old_dom_cgrp;		/* used while enabling threaded */

	/* 资源统计 */

	/* per-cpu recursive resource statistics */
	/* 每 CPU 的递归资源统计。Cgroup v2 引入了更高效的递归统计机制（rstat），避免每次读取都遍历整个子树。 */
	struct cgroup_rstat_cpu __percpu *rstat_cpu;
	/* 在启用 threaded 模式的过程中临时使用，用于状态转换 */
	struct list_head rstat_css_list;

	/* cgroup basic resource statistics */
	/* 基础资源统计快照。用于计算差分，向用户空间报告自上次读取以来的资源使用情况 */
	struct cgroup_base_stat last_bstat;
	struct cgroup_base_stat bstat;
	/* 专门用于记录 CPU 时间，以便准确输出 cputime 数据 */
	struct prev_cputime prev_cputime;	/* for printing out cputime */

	/* 其他功能模块 */
	/*
	 * list of pidlists, up to two for each namespace (one for procs, one
	 * for tasks); created on demand.
	 */
	/* pidlist（进程 ID 列表）链表，每个命名空间最多包含两个列表（一个用于 procs，一个用于 tasks）；按需创建。 */

	/* 缓存 PID 列表。当用户读取 cgroup.procs 或 tasks 文件时，内核会生成 PID 列表。
	为了性能，这些列表会被缓存。互斥锁保护缓存的创建和销毁 */
	struct list_head pidlists;
	struct mutex pidlist_mutex;

	/* used to wait for offlining of csses */
	/* 等待队列。当 cgroup 被删除时，其他内核组件可能需要等待其完全离线（offline）完成 */
	wait_queue_head_t offline_waitq;

	/* used to schedule release agent */
	/* 工作队列结构。当一个 cgroup 变为空时，可以触发一个用户空间脚本（release agent）。这个 work_struct 用于调度该操作。 */
	struct work_struct release_agent_work;

	/* used to track pressure stalls */
	/* 用于跟踪资源压力停滞（如 CPU、内存、IO 压力）。这是现代 Linux 调度和监控的重要部分。 */
	struct psi_group psi;

	/* used to store eBPF programs */
	/* 存储附加到此 cgroup 的 eBPF 程序。允许通过 eBPF 对 cgroup 进行网络过滤、设备访问控制等高级操作 */
	struct cgroup_bpf bpf;

	/* If there is block congestion on this cgroup. */
	/* 原子计数器，标记此 cgroup 是否存在块设备拥塞。用于 IO 调度优化。 */
	atomic_t congestion_count;

	/* Used to store internal freezer state */
	/* 冻结状态。用于实现 cgroup 级别的进程冻结（类似 SIGSTOP，但针对整个组） */
	struct cgroup_freezer_state freezer;

	/* ids of the ancestors at each level including self */
	/* 柔性数组成员 (Flexible Array Member)。存储从 root 到当前 cgroup 的所有祖先的 ID。
	目的: 结合 level 字段，可以在 O(1) 时间内判断两个 cgroup 是否有祖先/后代关系，
	只需比较 ID 数组中的对应位置，无需遍历链表。这是性能优化的关键设计。 */
	/* cgrouop创建时遍历生成 */
	u64 ancestor_ids[];
};

/*
 * A cgroup_root represents the root of a cgroup hierarchy, and may be
 * associated with a kernfs_root to form an active hierarchy.  This is
 * internal to cgroup core.  Don't access directly from controllers.
 */
/*
 * cgroup_root 代表 cgroup 层级结构的根节点，并且可以与一个 kernfs_root
 * 关联以构成一个活跃的层级结构。这是 cgroup 核心层的内部数据结构。
 * 控制器（controllers/subsystems）不要直接访问它。
 */

struct cgroup_root {
	/* 用于向用户空间暴露接口 */
/* 
含义：指向底层文件系统基础设施 kernfs 的根节点。
作用：Cgroup 的文件系统接口（如 /sys/fs/cgroup/...）是基于 kernfs实现的。kf_root 负责管理该层级树在用户空间可见的文件和目录结构。
关系：当你在这个 cgroup 层级中创建子 cgroup时，实际上是在 kf_root 下创建对应的 kernfs_node。
*/
	struct kernfs_root *kf_root;

	/* The bitmask of subsystems attached to this hierarchy */
/* 
含义：关联到此层级结构的子系统（Controller/Subsystem bitmask）。
作用：
Cgroup v1：一个 hierarchy 可以绑定一个或多个子系统（如 cpu, memory, blkio）。这个掩码标识了哪些子系统受此根节点管理。
	例如，如果绑定了 cpu 和 cpuacct，相应的位会被置 1。
Cgroup v2：通常所有控制器都绑定在唯一的默认 hierarchy 上，或者通过域控制器（domain controllers）机制管理。
重要性：内核通过检查这个掩知道当任务进入此层级下的某个 cgroup 时，需要更新哪些子系统的状态 (css)。
*/
	unsigned int subsys_mask;

	/* Unique id for this hierarchy. */
/* 
含义：此层级结构的唯一整数 ID。
**作用用于快速识别和索引。内核内部使用这个 ID 来区分不同的 hierarchy。它在生成 cgroup 事件、调试信息或内部查找表时非常有用。
*/
	int hierarchy_id;

	/* The root cgroup.  Root is destroyed on its release. */
/* 
含义：根 cgroup 对象本身。
关键点：
	这是一个嵌入式的结构体，而不是指针。这意味着 cgroup_root 和它的根 cgroup 在内存上是连续分配的。
	这个 cgrp 代表了层级树的顶端（即挂载点目录，如 /sys/fs/cgroup）。
	注释提到 "Root is destroyed on its release"，意味着当整个 hierarchy 被卸载且引用计数归零时，这个根 cgroup 及其所属的 cgroup_root 才会被释放。
*/
	struct cgroup cgrp;

	/* for cgrp->ancestor_ids[0] */
/* 
含义：用于存储根 cgroup 的祖先 ID。
背景：在 cgroup 内部，每个 cgroup 都有一个 ancestor_ids 数组，用于快速判断两个 cgroup 是否有祖先-后代关系。
作用：对于根 cgroup 来说，它没有父节点，但为了保持数据结构的一致性（即 cgrp->ancestor_ids[0] 有效），
	内核使用这个字段作为存储 backing store。通常，根 cgroup 的祖先 ID 就是它自己的 ID。
*/
	u64 cgrp_ancestor_id_storage;

	/* Number of cgroups in the hierarchy, used only for /proc/cgroups */
/* 
含义：当前层级结构中存在的 cgroup 总数（包括根节点）。
作用：
主要用于 /proc/cgroups 文件的统计信息展示。
它是一个原子变量，因为 cgroup 的创建和销毁可能并发发生。
注意：这不用于资源限制或权限检查，仅用于统计。
*/
	atomic_t nr_cgrps;

	/* A list running through the active hierarchies */
/* 
含义：链表头，用于将所有活跃的 cgroup_root 连接起来。
作用：内核维护一个全局链表 cgroup_roots，遍历这个链表可以找到系统中所有已挂载的 cgroup hierarchy。这在需要全局操作（如迭代所有层级、打印调试信息）时非常有用。
*/
	struct list_head root_list;

	/* Hierarchy-specific flags */
/* 
含义：层级特定的标志位。
常见标志：
CGRP_ROOT_SANE_BEHAVIOR：v2 特有的标志，表示行为符合 v2 规范。
CGRP_ROOT_NOPREFIX：v1 中用于控制是否需要在文件名前加子系统前缀。
CGRP_ROOT_XATTR：是否支持扩展属性。
这些标志控制了该层级树的行为模式和兼容性特性。
*/
	unsigned int flags;

	/* The path to use for release notifications. */
	/*  Cgroup v1 的主要特性（在 v2 中已弃用，改用 notify_on_release 结合 eventfd 或 systemd 等用户态管理器）
当该层级下的某个 cgroup 变为空（无任务、无子 cgroup）且设置了 notify_on_release 标志时，内核会执行此路径指定的脚本。
通常用于自动清理空的 cgroup 目录。
PATH_MAX 确保了路径长度足够容纳大多数文件系统路径。 */
	char release_agent_path[PATH_MAX];

	/* The name for this hierarchy - may be empty */
/* 
含义：层级结构的名称。
作用：
在 Cgroup v1 中，挂载时可以指定 -o name=xxx，这个名称会显示在 /proc/mounts 和 /sys/fs/cgroup/xxx 中。
如果未指定名称，则为空字符串。
在 Cgroup v2 中，通常没有名称概念，因为只有一个统一的层级，挂载点固定。
*/
	char name[MAX_CGROUP_ROOT_NAMELEN];
};

/*
 * struct cftype: handler definitions for cgroup control files
 *
 * When reading/writing to a file:
 *	- the cgroup to use is file->f_path.dentry->d_parent->d_fsdata
 *	- the 'cftype' of the file is file->f_path.dentry->d_fsdata
 */
struct cftype {
	/*
	 * By convention, the name should begin with the name of the
	 * subsystem, followed by a period.  Zero length string indicates
	 * end of cftype array.
	 */
	char name[MAX_CFTYPE_NAME];
	unsigned long private;

	/*
	 * The maximum length of string, excluding trailing nul, that can
	 * be passed to write.  If < PAGE_SIZE-1, PAGE_SIZE-1 is assumed.
	 */
	size_t max_write_len;

	/* CFTYPE_* flags */
	unsigned int flags;

	/*
	 * If non-zero, should contain the offset from the start of css to
	 * a struct cgroup_file field.  cgroup will record the handle of
	 * the created file into it.  The recorded handle can be used as
	 * long as the containing css remains accessible.
	 */
	unsigned int file_offset;

	/*
	 * Fields used for internal bookkeeping.  Initialized automatically
	 * during registration.
	 */
	struct cgroup_subsys *ss;	/* NULL for cgroup core files */
	struct list_head node;		/* anchored at ss->cfts */
	struct kernfs_ops *kf_ops;

	int (*open)(struct kernfs_open_file *of);
	void (*release)(struct kernfs_open_file *of);

	/*
	 * read_u64() is a shortcut for the common case of returning a
	 * single integer. Use it in place of read()
	 */
	u64 (*read_u64)(struct cgroup_subsys_state *css, struct cftype *cft);
	/*
	 * read_s64() is a signed version of read_u64()
	 */
	s64 (*read_s64)(struct cgroup_subsys_state *css, struct cftype *cft);

	/* generic seq_file read interface */
	int (*seq_show)(struct seq_file *sf, void *v);

	/* optional ops, implement all or none */
	void *(*seq_start)(struct seq_file *sf, loff_t *ppos);
	void *(*seq_next)(struct seq_file *sf, void *v, loff_t *ppos);
	void (*seq_stop)(struct seq_file *sf, void *v);

	/*
	 * write_u64() is a shortcut for the common case of accepting
	 * a single integer (as parsed by simple_strtoull) from
	 * userspace. Use in place of write(); return 0 or error.
	 */
	int (*write_u64)(struct cgroup_subsys_state *css, struct cftype *cft,
			 u64 val);
	/*
	 * write_s64() is a signed version of write_u64()
	 */
	int (*write_s64)(struct cgroup_subsys_state *css, struct cftype *cft,
			 s64 val);

	/*
	 * write() is the generic write callback which maps directly to
	 * kernfs write operation and overrides all other operations.
	 * Maximum write size is determined by ->max_write_len.  Use
	 * of_css/cft() to access the associated css and cft.
	 */
	ssize_t (*write)(struct kernfs_open_file *of,
			 char *buf, size_t nbytes, loff_t off);

	__poll_t (*poll)(struct kernfs_open_file *of,
			 struct poll_table_struct *pt);

#ifdef CONFIG_DEBUG_LOCK_ALLOC
	struct lock_class_key	lockdep_key;
#endif
};

/*
 * Control Group subsystem type.
 * See Documentation/admin-guide/cgroup-v1/cgroups.rst for details
 */
struct cgroup_subsys {
	struct cgroup_subsys_state *(*css_alloc)(struct cgroup_subsys_state *parent_css);
	int (*css_online)(struct cgroup_subsys_state *css);
	void (*css_offline)(struct cgroup_subsys_state *css);
	void (*css_released)(struct cgroup_subsys_state *css);
	void (*css_free)(struct cgroup_subsys_state *css);
	void (*css_reset)(struct cgroup_subsys_state *css);
	void (*css_rstat_flush)(struct cgroup_subsys_state *css, int cpu);
	int (*css_extra_stat_show)(struct seq_file *seq,
				   struct cgroup_subsys_state *css);

	int (*can_attach)(struct cgroup_taskset *tset);
	void (*cancel_attach)(struct cgroup_taskset *tset);
	void (*attach)(struct cgroup_taskset *tset);
	void (*post_attach)(void);
	int (*can_fork)(struct task_struct *task,
			struct css_set *cset);
	void (*cancel_fork)(struct task_struct *task, struct css_set *cset);
	void (*fork)(struct task_struct *task);
	void (*exit)(struct task_struct *task);
	void (*release)(struct task_struct *task);
	void (*bind)(struct cgroup_subsys_state *root_css);

	/* 标识是否需要在early阶段初始化 */
	bool early_init:1;

	/*
	 * If %true, the controller, on the default hierarchy, doesn't show
	 * up in "cgroup.controllers" or "cgroup.subtree_control", is
	 * implicitly enabled on all cgroups on the default hierarchy, and
	 * bypasses the "no internal process" constraint.  This is for
	 * utility type controllers which is transparent to userland.
	 *
	 * An implicit controller can be stolen from the default hierarchy
	 * anytime and thus must be okay with offline csses from previous
	 * hierarchies coexisting with csses for the current one.
	 */
	/*
	 * 如果为 %true，则该控制器在默认层级结构（default hierarchy）中：
	 * 1. 不会出现在 "cgroup.controllers" 或 "cgroup.subtree_control" 文件中；
	 * 2. 在默认层级的所有 cgroup 上隐式启用；
	 * 3. 绕过“无内部进程”（no internal process）约束。
	 * 这适用于那些对用户空间透明的实用型控制器。
	 *
	 * 隐式控制器可以随时从默认层级中被“剥离”（stolen，指被重新绑定到其他层级或禁用），
	 * 因此必须能够容忍来自先前层级的离线 css（cgroup subsystem state）
	 * 与当前层级的 css 共存。
	 */
/* 
### 关键术语与背景解析：

1.  **Implicit Controller (隐式控制器)**：
    *   这类控制器通常不是用来直接限制资源（如 CPU、内存），而是用于提供辅助功能或统计信息。
    *   **典型例子**：`rdma` (远程直接内存访问) 或早期的 `perf_event`。它们不需要用户手动去 `echo +rdma > subtree_control`，只要挂载了 cgroup v2，它们就自动可用。
    *   **透明性**：用户空间通常不需要感知它们的存在，或者它们的行为是全局一致的，不需要针对每个子树单独配置。

2.  **Bypasses "no internal process" constraint (绕过“无内部进程”约束)**：
    *   普通控制器（如 memory）要求：如果一个 cgroup 启用了该控制器，它就不能包含任何进程（必须是叶子节点或纯中间节点）。
    *   隐式控制器允许父节点和子节点同时拥有进程，并且都受该控制器管理，因为它们不涉及复杂的资源竞争隔离逻辑，或者其实现方式允许这种混合存在。

3.  **Stolen from the default hierarchy (从默认层级中被剥离)**：
    *   这指的是内核中的一种高级操作，即通过 `rebind_subsystems` 将控制器从一个层级解绑并可能移动到另一个层级（虽然在纯 cgroup v2 环境中较少见，但在兼容模式或特定内核配置下可能发生）。
    *   或者更常见的是指控制器的动态启用/禁用过程。

4.  **Offline csses coexisting with current ones (离线 CSS 与当前 CSS 共存)**：
    *   **CSS (Cgroup Subsystem State)** 是控制器在具体 cgroup 上的实例。
    *   当控制器被“剥离”或重新绑定时，旧的 CSS 实例会被标记为 **offline**（离线），但可能因为引用计数（例如仍有进程在使用或数据正在刷新）而没有立即释放内存。
    *   新的 CSS 实例会被创建并标记为 **online**。
    *   内核代码必须足够健壮，能够处理这种“旧尸体”和“新生命”同时存在于内存中的情况，避免访问已失效的数据或发生竞态条件。
 	 */

	bool implicit_on_dfl:1;

	/*
	 * If %true, the controller, supports threaded mode on the default
	 * hierarchy.  In a threaded subtree, both process granularity and
	 * no-internal-process constraint are ignored and a threaded
	 * controllers should be able to handle that.
	 *
	 * Note that as an implicit controller is automatically enabled on
	 * all cgroups on the default hierarchy, it should also be
	 * threaded.  implicit && !threaded is not supported.
	 */
	/*
	 * 如果为 %true，则该控制器在默认层级结构（default hierarchy）中支持线程模式（threaded mode）。
	 * 在线程子树（threaded subtree）中，“进程粒度”限制和“无内部进程”约束均被忽略，
	 * 因此线程化控制器必须能够处理这种情况。
	 *
	 * 注意，由于隐式控制器（implicit controller）在默认层级的所有 cgroup 上自动启用，
	 * 因此它也必须是线程化的。不支持“是隐式控制器但非线程化”的情况（即 implicit && !threaded 是不允许的）。
	 */
/* 
### 关键概念解析：

1.  **Threaded Mode (线程模式)**：
    *   cgroup v2 引入了一种特殊的子树类型，称为“线程子树”。
    *   在这种模式下，资源控制可以细化到**线程级别**，而不是传统的进程（任务组）级别。
    *   这允许同一个进程的不同线程属于不同的 cgroup，从而更精细地控制多线程应用程序的资源使用。

2.  **Ignored Constraints (被忽略的约束)**：
    *   **Process Granularity (进程粒度)**：通常 cgroup 操作是以进程（task group）为单位的。在线程模式下，这个限制被放宽，允许单独移动线程。
    *   **No-Internal-Process Constraint (无内部进程约束)**：如前所述，普通 cgroup 不允许既有子节点又有进程。
	* 		但在线程子树中，为了支持线程分布，允许父节点包含进程（通常是主线程），同时子节点包含其他线程。
			控制器必须能正确处理这种“内部有进程”的状态，而不会报错或行为异常。

3.  **Implicit && !Threaded is not supported**：
    *   **隐式控制器**（如 `perf_event` 或 `rdma`）对所有 cgroup 自动生效。
    *   如果用户创建了一个线程子树，其中的 cgroup 必然会自动继承这些隐式控制器。
    *   如果隐式控制器不支持线程模式（即无法处理“内部有进程”或“线程级隔离”），那么当用户尝试创建线程子树时，
	* 		系统就会陷入矛盾状态：隐式控制器强制存在，但它又不支持当前的线程化环境。
    *   因此，内核规定：**只要是隐式控制器，就必须支持线程模式**。
*/
	bool threaded:1;

	/*
	 * If %false, this subsystem is properly hierarchical -
	 * configuration, resource accounting and restriction on a parent
	 * cgroup cover those of its children.  If %true, hierarchy support
	 * is broken in some ways - some subsystems ignore hierarchy
	 * completely while others are only implemented half-way.
	 *
	 * It's now disallowed to create nested cgroups if the subsystem is
	 * broken and cgroup core will emit a warning message on such
	 * cases.  Eventually, all subsystems will be made properly
	 * hierarchical and this will go away.
	 */
	/*
	 * 如果为 %false，则该子系统具有正确的层级结构——
	 * 父 cgroup 的配置、资源统计和限制会覆盖（ encompass ）其子 cgroup。
	 * 如果为 %true，则层级支持在某些方面存在缺陷——
	 * 有些子系统完全忽略层级关系，而有些则只实现了一半。
	 *
	 * 目前，如果子系统存在层级缺陷，禁止创建嵌套的 cgroup，
	 * 且 cgroup 核心代码会在出现此类情况时发出警告消息。
	 * 最终，所有子系统都将实现正确的层级结构，届时该字段将被移除。
	 */
/*
### 关键术语与背景解析：

1.  **Properly Hierarchical (正确的层级结构)**：
    *   这是 cgroup 设计的理想状态。意味着资源控制是**递归生效**的。
    *   例如：如果父节点限制了 1GB 内存，那么所有子节点使用的内存总和不能超过 1GB。父节点的配置对子节点具有约束力。

2.  **Hierarchy Support is Broken (层级支持存在缺陷)**：
    *   这主要指的是 **cgroup v1** 中的某些遗留行为或早期实现。
    *   **完全忽略层级**：例如 cgroup v1 中的 `memory` 控制器（在默认配置下），子节点的限制是独立的，父节点的限制不会自动聚合或约束子节点。你可以给子节点设置比父节点更大的限制，这在逻辑上是混乱的。
    *   **只实现了一半**：可能统计信息是层级聚合的，但限制不是；或者反之。

3.  **Disallowed to Create Nested Cgroups (禁止创建嵌套 cgroup)**：
    *   为了防止用户陷入这种逻辑混乱的状态，内核采取了一种“熔断”机制：如果一个控制器被标记为 `broken_hierarchy`，内核就不允许你在该控制器启用的情况下创建深层级的子 cgroup。
    *   这会强制用户要么不使用嵌套结构，要么切换到支持完整层级的控制器（如 cgroup v2 中的所有控制器）。

4.  **Eventually... this will go away (最终...该字段将被移除)**：
    *   这表明 `broken_hierarchy` 是一个**临时性的兼容标志**。
    *   随着 cgroup v1 的逐渐弃用和 cgroup v2 的普及（v2 中所有控制器都是严格层级的），这个字段将变得多余，因为不再有任何子系统是“broken”的。
	 */
	bool broken_hierarchy:1;
	bool warned_broken_hierarchy:1;

	/* the following two fields are initialized automtically during boot */
	int id;
	const char *name;

	/* optional, initialized automatically during boot if not set */
	const char *legacy_name;

	/* link to parent, protected by cgroup_lock() */
	struct cgroup_root *root;

	/* idr for css->id */
	struct idr css_idr;

	/*
	 * List of cftypes.  Each entry is the first entry of an array
	 * terminated by zero length name.
	 */
	struct list_head cfts;

	/*
	 * Base cftypes which are automatically registered.  The two can
	 * point to the same array.
	 */
	struct cftype *dfl_cftypes;	/* for the default hierarchy */
	struct cftype *legacy_cftypes;	/* for the legacy hierarchies */

	/*
	 * A subsystem may depend on other subsystems.  When such subsystem
	 * is enabled on a cgroup, the depended-upon subsystems are enabled
	 * together if available.  Subsystems enabled due to dependency are
	 * not visible to userland until explicitly enabled.  The following
	 * specifies the mask of subsystems that this one depends on.
	 */
	/*
	 * 一个子系统可能依赖于其他子系统。
	 * 当此类子系统在某个 cgroup 上被启用时，如果可用，其所依赖的子系统也会一并启用。
	 * 因依赖关系而被启用的子系统对用户空间不可见，直到它们被显式启用为止。
	 * 下面的字段指定了该子系统所依赖的子系统的掩码（mask）。
	 */
/* 
### 关键概念解析：

1.  **Subsystem Dependency (子系统依赖)**：
    *   某些控制器的功能实现需要底层其他控制器的支持。
    *   **经典例子**：`cpuset` 控制器通常依赖于 `cpu` 和 `memory` 控制器。因为 `cpuset` 的核心
	* 		功能是限制任务只能在特定的 CPU 集合和内存节点（NUMA nodes）上运行。如果底层的 CPU 调度
			或内存管理没有通过 cgroup 进行隔离，`cpuset` 的限制就无法有效实施或统计。

2.  **Enabled Together if Available (如果可用则一并启用)**：
    *   当你执行 `echo "+cpuset" > cgroup.subtree_control` 时，内核不仅会尝试启用 `cpuset`，还会检查并自动启
			用 `cpu` 和 `memory`（如果它们在当前层级是可用的且尚未被禁用）。
    *   这是一种“隐式启用”机制，确保依赖链完整。

3.  **Not Visible to Userland (对用户空间不可见)**：
    *   虽然 `cpu` 和 `memory` 被自动启用了以支持 `cpuset`，但在 `cgroup.controllers` 文件中，你可能只会看到
			 `cpuset`（或者取决于具体实现版本，依赖项可能显示为已启用但标记为“由依赖导致”）。
    *   更重要的是，用户不能单独禁用这些依赖项（例如，你不能在启用 `cpuset` 的同时执行
			 `echo "-cpu" > cgroup.subtree_control`），除非你先禁用 `cpuset`。
    *   只有当用户**显式**地写入 `+cpu` 时，`cpu` 控制器才被视为“用户主动启用”，此时它才会完全独立地出现在用户空
			间的视图和控制逻辑中。

4.  **Mask of Subsystems (子系统掩码)**：
    *   在内核代码中，这通常是一个位掩码（bitmask），每一位代表一个子系统 ID。例如，如果 `cpuset` 依赖 `cpu` 
			(ID 0) 和 `memory` (ID 1)，那么它的依赖掩码可能是 `0b11` (即 3)。
	 */
	unsigned int depends_on;
};

extern struct percpu_rw_semaphore cgroup_threadgroup_rwsem;

/**
 * cgroup_threadgroup_change_begin - threadgroup exclusion for cgroups
 * @tsk: target task
 *
 * Allows cgroup operations to synchronize against threadgroup changes
 * using a percpu_rw_semaphore.
 */
static inline void cgroup_threadgroup_change_begin(struct task_struct *tsk)
{
	percpu_down_read(&cgroup_threadgroup_rwsem);
}

/**
 * cgroup_threadgroup_change_end - threadgroup exclusion for cgroups
 * @tsk: target task
 *
 * Counterpart of cgroup_threadcgroup_change_begin().
 */
static inline void cgroup_threadgroup_change_end(struct task_struct *tsk)
{
	percpu_up_read(&cgroup_threadgroup_rwsem);
}

#else	/* CONFIG_CGROUPS */

#define CGROUP_SUBSYS_COUNT 0

static inline void cgroup_threadgroup_change_begin(struct task_struct *tsk)
{
	might_sleep();
}

static inline void cgroup_threadgroup_change_end(struct task_struct *tsk) {}

#endif	/* CONFIG_CGROUPS */

#ifdef CONFIG_SOCK_CGROUP_DATA

/*
 * sock_cgroup_data is embedded at sock->sk_cgrp_data and contains
 * per-socket cgroup information except for memcg association.
 *
 * On legacy hierarchies, net_prio and net_cls controllers directly set
 * attributes on each sock which can then be tested by the network layer.
 * On the default hierarchy, each sock is associated with the cgroup it was
 * created in and the networking layer can match the cgroup directly.
 *
 * To avoid carrying all three cgroup related fields separately in sock,
 * sock_cgroup_data overloads (prioidx, classid) and the cgroup pointer.
 * On boot, sock_cgroup_data records the cgroup that the sock was created
 * in so that cgroup2 matches can be made; however, once either net_prio or
 * net_cls starts being used, the area is overriden to carry prioidx and/or
 * classid.  The two modes are distinguished by whether the lowest bit is
 * set.  Clear bit indicates cgroup pointer while set bit prioidx and
 * classid.
 *
 * While userland may start using net_prio or net_cls at any time, once
 * either is used, cgroup2 matching no longer works.  There is no reason to
 * mix the two and this is in line with how legacy and v2 compatibility is
 * handled.  On mode switch, cgroup references which are already being
 * pointed to by socks may be leaked.  While this can be remedied by adding
 * synchronization around sock_cgroup_data, given that the number of leaked
 * cgroups is bound and highly unlikely to be high, this seems to be the
 * better trade-off.
 */
struct sock_cgroup_data {
	union {
#ifdef __LITTLE_ENDIAN
		struct {
			u8	is_data : 1;
			u8	no_refcnt : 1;
			u8	unused : 6;
			u8	padding;
			u16	prioidx;
			u32	classid;
		} __packed;
#else
		struct {
			u32	classid;
			u16	prioidx;
			u8	padding;
			u8	unused : 6;
			u8	no_refcnt : 1;
			u8	is_data : 1;
		} __packed;
#endif
		u64		val;
	};
};

/*
 * There's a theoretical window where the following accessors race with
 * updaters and return part of the previous pointer as the prioidx or
 * classid.  Such races are short-lived and the result isn't critical.
 */
static inline u16 sock_cgroup_prioidx(const struct sock_cgroup_data *skcd)
{
	/* fallback to 1 which is always the ID of the root cgroup */
	return (skcd->is_data & 1) ? skcd->prioidx : 1;
}

static inline u32 sock_cgroup_classid(const struct sock_cgroup_data *skcd)
{
	/* fallback to 0 which is the unconfigured default classid */
	return (skcd->is_data & 1) ? skcd->classid : 0;
}

/*
 * If invoked concurrently, the updaters may clobber each other.  The
 * caller is responsible for synchronization.
 */
static inline void sock_cgroup_set_prioidx(struct sock_cgroup_data *skcd,
					   u16 prioidx)
{
	struct sock_cgroup_data skcd_buf = {{ .val = READ_ONCE(skcd->val) }};

	if (sock_cgroup_prioidx(&skcd_buf) == prioidx)
		return;

	if (!(skcd_buf.is_data & 1)) {
		skcd_buf.val = 0;
		skcd_buf.is_data = 1;
	}

	skcd_buf.prioidx = prioidx;
	WRITE_ONCE(skcd->val, skcd_buf.val);	/* see sock_cgroup_ptr() */
}

static inline void sock_cgroup_set_classid(struct sock_cgroup_data *skcd,
					   u32 classid)
{
	struct sock_cgroup_data skcd_buf = {{ .val = READ_ONCE(skcd->val) }};

	if (sock_cgroup_classid(&skcd_buf) == classid)
		return;

	if (!(skcd_buf.is_data & 1)) {
		skcd_buf.val = 0;
		skcd_buf.is_data = 1;
	}

	skcd_buf.classid = classid;
	WRITE_ONCE(skcd->val, skcd_buf.val);	/* see sock_cgroup_ptr() */
}

#else	/* CONFIG_SOCK_CGROUP_DATA */

struct sock_cgroup_data {
};

#endif	/* CONFIG_SOCK_CGROUP_DATA */

#endif	/* _LINUX_CGROUP_DEFS_H */
