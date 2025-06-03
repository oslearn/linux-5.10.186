// SPDX-License-Identifier: GPL-2.0
/*
 * Tty buffer allocation management
 */

#include <linux/types.h>
#include <linux/errno.h>
#include <linux/tty.h>
#include <linux/tty_driver.h>
#include <linux/tty_flip.h>
#include <linux/timer.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/sched.h>
#include <linux/wait.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/ratelimit.h>
#include "tty.h"

#define MIN_TTYB_SIZE	256
#define TTYB_ALIGN_MASK	255

/*
 * Byte threshold to limit memory consumption for flip buffers.
 * The actual memory limit is > 2x this amount.
 */
/*
 * 字节阈值，用于限制翻转缓冲区（flip buffers）的内存消耗。
 * 实际的内存限制是此数量的两倍以上。
 */
#define TTYB_DEFAULT_MEM_LIMIT	(640 * 1024UL)

/*
 * We default to dicing tty buffer allocations to this many characters
 * in order to avoid multiple page allocations. We know the size of
 * tty_buffer itself but it must also be taken into account that the
 * the buffer is 256 byte aligned. See tty_buffer_find for the allocation
 * logic this must match
 */

#define TTY_BUFFER_PAGE	(((PAGE_SIZE - sizeof(struct tty_buffer)) / 2) & ~0xFF)

/**
 *	tty_buffer_lock_exclusive	-	gain exclusive access to buffer
 *	tty_buffer_unlock_exclusive	-	release exclusive access
 *
 *	@port: tty port owning the flip buffer
 *
 *	Guarantees safe use of the line discipline's receive_buf() method by
 *	excluding the buffer work and any pending flush from using the flip
 *	buffer. Data can continue to be added concurrently to the flip buffer
 *	from the driver side.
 * 通过执行
 * 通过将缓冲区工作和任何挂起的刷新排除在使用翻转缓冲区之外，确保行规程的receive_buf（）方法的安全使用。数据可以继续从驱动器侧同时添加到翻转缓冲器。
 *
 *	On release, the buffer work is restarted if there is data in the
 *	flip buffer
 */

void tty_buffer_lock_exclusive(struct tty_port *port)
{
	struct tty_bufhead *buf = &port->buf;

	atomic_inc(&buf->priority);
	mutex_lock(&buf->lock);
}
EXPORT_SYMBOL_GPL(tty_buffer_lock_exclusive);

void tty_buffer_unlock_exclusive(struct tty_port *port)
{
	struct tty_bufhead *buf = &port->buf;
	int restart;

	restart = buf->head->commit != buf->head->read;

	atomic_dec(&buf->priority);
	mutex_unlock(&buf->lock);
	if (restart)
		queue_work(system_unbound_wq, &buf->work);
}
EXPORT_SYMBOL_GPL(tty_buffer_unlock_exclusive);

/**
 *	tty_buffer_space_avail	-	return unused buffer space
 *	@port: tty port owning the flip buffer
 *
 *	Returns the # of bytes which can be written by the driver without
 *	reaching the buffer limit.
 *
 *	Note: this does not guarantee that memory is available to write
 *	the returned # of bytes (use tty_prepare_flip_string_xxx() to
 *	pre-allocate if memory guarantee is required).
 */

int tty_buffer_space_avail(struct tty_port *port)
{
	int space = port->buf.mem_limit - atomic_read(&port->buf.mem_used);
	return max(space, 0);
}
EXPORT_SYMBOL_GPL(tty_buffer_space_avail);

/* 初始化该tty_buffer */
static void tty_buffer_reset(struct tty_buffer *p, size_t size)
{
	p->used = 0;
	p->size = size;
	p->next = NULL;
	p->commit = 0;
	p->read = 0;
	p->flags = 0;
}

/**
 *	tty_buffer_free_all		-	free buffers used by a tty
 *	@port: tty port to free from
 *
 *	Remove all the buffers pending on a tty whether queued with data
 *	or in the free ring. Must be called when the tty is no longer in use
 */

void tty_buffer_free_all(struct tty_port *port)
{
	struct tty_bufhead *buf = &port->buf;
	struct tty_buffer *p, *next;
	struct llist_node *llist;
	unsigned int freed = 0;
	int still_used;

	while ((p = buf->head) != NULL) {
		buf->head = p->next;
		freed += p->size;
		if (p->size > 0)
			kfree(p);
	}
	llist = llist_del_all(&buf->free);
	llist_for_each_entry_safe(p, next, llist, free)
		kfree(p);

	tty_buffer_reset(&buf->sentinel, 0);
	buf->head = &buf->sentinel;
	buf->tail = &buf->sentinel;

	still_used = atomic_xchg(&buf->mem_used, 0);
	WARN(still_used != freed, "we still have not freed %d bytes!",
			still_used - freed);
}

/**
 *	tty_buffer_alloc	-	allocate a tty buffer
 *	@port: tty port
 *	@size: desired size (characters)
 *
 *	Allocate a new tty buffer to hold the desired number of characters.
 *	We round our buffers off in 256 character chunks to get better
 *	allocation behaviour.
 *	Return NULL if out of memory or the allocation would exceed the
 *	per device queue
 * 新分配一块tty_buffer，最小为256字节，否则按需要分配指定空间大小（size*2）
 * 返回tty_buffer结构体指针
 */

static struct tty_buffer *tty_buffer_alloc(struct tty_port *port, size_t size)
{
	struct llist_node *free;
	struct tty_buffer *p;

	/* Round the buffer size out */
	size = __ALIGN_MASK(size, TTYB_ALIGN_MASK);

	/* 如果需要分配的空间小于buf的最小size，则从free中直接取一个空闲的 */
	if (size <= MIN_TTYB_SIZE) {
		/* 取出第一个free的node */
		free = llist_del_first(&port->buf.free);
		if (free) {
			/* 如果节点不为空，则通过该node反向获得tty_buffer结构体 */
			p = llist_entry(free, struct tty_buffer, free);
			/* 跳转到已经找到合适的空间 */
			goto found;
		}
	}

	/* Should possibly check if this fails for the largest buffer we
	   have queued and recycle that ? */
	/* 如果当前使用的空间已经大于内存限制，则返回NULL */
	if (atomic_read(&port->buf.mem_used) > port->buf.mem_limit)
		return NULL;
	/* 否则重新分配tty_buffer空间，并分配两倍大小的size空间,因此这里也可以看出，这里的空间给的是两份，其中一半用于记录flag */
	p = kmalloc(sizeof(struct tty_buffer) + 2 * size,
		    GFP_ATOMIC | __GFP_NOWARN);
	if (p == NULL)
		return NULL;

found:
	tty_buffer_reset(p, size);
	/* 这里需要注意的是，通过kmalloc方式分配了两个size大小的空间，但是这里只记录了一半大小，因此很可能上面的256字节其实也是512字节 */
	atomic_add(size, &port->buf.mem_used);
	return p;
}

/**
 *	tty_buffer_free		-	free a tty buffer
 *	@port: tty port owning the buffer
 *	@b: the buffer to free
 *
 *	Free a tty buffer, or add it to the free list according to our
 *	internal strategy
 */
/**
 *  tty_buffer_free     -   释放一个 tty 缓冲区
 *  @port:  拥有该缓冲区的 tty 端口
 *  @b: 要释放的缓冲区
 *
 *  释放一个 tty 缓冲区，或者根据我们的内部策略将其添加到空闲列表。
 */
/* 释放一个tty_buffer空间 */
static void tty_buffer_free(struct tty_port *port, struct tty_buffer *b)
{
	struct tty_bufhead *buf = &port->buf;

	/* Dumb strategy for now - should keep some stats */
	/* 减少已使用空间的大小 */
	WARN_ON(atomic_sub_return(b->size, &buf->mem_used) < 0);

	/* 如果大于256字节，则为malloc分配的，释放 */
	if (b->size > MIN_TTYB_SIZE)
		kfree(b);
	else if (b->size > 0)
	/* 将该tty_buffer添加到free链表中 */
		llist_add(&b->free, &buf->free);
}

/**
 *	tty_buffer_flush		-	flush full tty buffers
 *	@tty: tty to flush
 *	@ld:  optional ldisc ptr (must be referenced)
 *
 *	flush all the buffers containing receive data. If ld != NULL,
 *	flush the ldisc input buffer.
 *
 *	Locking: takes buffer lock to ensure single-threaded flip buffer
 *		 'consumer'
 */

void tty_buffer_flush(struct tty_struct *tty, struct tty_ldisc *ld)
{
	struct tty_port *port = tty->port;
	struct tty_bufhead *buf = &port->buf;
	struct tty_buffer *next;

	atomic_inc(&buf->priority);

	mutex_lock(&buf->lock);
	/* paired w/ release in __tty_buffer_request_room; ensures there are
	 * no pending memory accesses to the freed buffer
	 */
	while ((next = smp_load_acquire(&buf->head->next)) != NULL) {
		tty_buffer_free(port, buf->head);
		buf->head = next;
	}
	buf->head->read = buf->head->commit;

	if (ld && ld->ops->flush_buffer)
		ld->ops->flush_buffer(tty);

	atomic_dec(&buf->priority);
	mutex_unlock(&buf->lock);
}

/**
 *	tty_buffer_request_room		-	grow tty buffer if needed
 *	@port: tty port
 *	@size: size desired
 *	@flags: buffer flags if new buffer allocated (default = 0)
 *
 *	Make at least size bytes of linear space available for the tty
 *	buffer. If we fail return the size we managed to find.
 *
 *	Will change over to a new buffer if the current buffer is encoded as
 *	TTY_NORMAL (so has no flags buffer) and the new buffer requires
 *	a flags buffer.
 * 这里有两种情况会进入，1、需要的buffer的标识发生改变、2、空间用完了
 * 因此这里会分配空间，正常情况下会从private中取一个新的tty_buffer，否则使用malloc分配一个新的。返回可使用的空间大小
 */
/**
 * tty_buffer_request_room     -  根据需要增长 tty 缓冲区
 * @port: tty 端口
 * @size: 期望的大小
 * @flags: 如果分配了新缓冲区，则为缓冲区标志 (默认 = 0)
 *
 * 为 tty 缓冲区提供至少 size 字节的线性空间。
 * 如果我们失败，返回我们设法找到的大小。
 *
 * 如果当前缓冲区编码为 TTY_NORMAL（因此没有标志缓冲区）
 * 且新缓冲区需要标志缓冲区，则将切换到新缓冲区。
 */
static int __tty_buffer_request_room(struct tty_port *port, size_t size,
				     int flags)
{
	struct tty_bufhead *buf = &port->buf;
	struct tty_buffer *b, *n;
	int left, change;

	/* 获取当前正在使用的tty_buffer */
	b = buf->tail;
	/* 根据缓存的情况，分别计算两种队列的剩余空间 */
	if (b->flags & TTYB_NORMAL)
		left = 2 * b->size - b->used;
	else
		left = b->size - b->used;

	/* 当 当前buffer为normal 且 当前flag不为normal时，说明是状态发生了改变，而非空间不够 */
	change = (b->flags & TTYB_NORMAL) && (~flags & TTYB_NORMAL);
	/* buffer的状态发生了改变，或者剩余空间小于需要的 */
	/* 也即这里如果状态没有发生变化，且空间足够，则直接返回 */
	if (change || left < size) {
		/* This is the slow path - looking for new buffers to use */
		/* 分配tty_buffer空间，从空闲的链表中获取，或者alloc分配size*2大小的空间 */
		n = tty_buffer_alloc(port, size);
		if (n != NULL) {
		/* 分配空间成功 */
			n->flags = flags;
			buf->tail = n;
			/* paired w/ acquire in flush_to_ldisc(); ensures
			 * flush_to_ldisc() sees buffer data.
			 */
			/* 与 flush_to_ldisc() 中的 acquire 配对；确保
			* flush_to_ldisc() 能看到缓冲区数据。
			*/
			smp_store_release(&b->commit, b->used);
			/* paired w/ acquire in flush_to_ldisc(); ensures the
			 * latest commit value can be read before the head is
			 * advanced to the next buffer
			 */
			/* 与 flush_to_ldisc() 中的 acquire 配对；确保
			* 在 head 指针前进到下一个缓冲区之前，可以读取最新的提交值。
			*/
			smp_store_release(&b->next, n);
		} else if (change)
		/* 分配空间失败，且状态发生了改变，则返回可用空间为0 */
			size = 0;
		else
		/* 由于空间不足，但是分配空间失败，则返回剩余空间大小 */
			size = left;
	}
	/* 如果剩余空间够，就直接返回需要的空间大小 */
	return size;
}

int tty_buffer_request_room(struct tty_port *port, size_t size)
{
	return __tty_buffer_request_room(port, size, 0);
}
EXPORT_SYMBOL_GPL(tty_buffer_request_room);

/**
 *	tty_insert_flip_string_fixed_flag - Add characters to the tty buffer
 *	@port: tty port
 *	@chars: characters
 *	@flag: flag value for each character
 *	@size: size
 *
 *	Queue a series of bytes to the tty buffering. All the characters
 *	passed are marked with the supplied flag. Returns the number added.
 */

int tty_insert_flip_string_fixed_flag(struct tty_port *port,
		const unsigned char *chars, char flag, size_t size)
{
	int copied = 0;
	do {
		int goal = min_t(size_t, size - copied, TTY_BUFFER_PAGE);
		int flags = (flag == TTY_NORMAL) ? TTYB_NORMAL : 0;
		int space = __tty_buffer_request_room(port, goal, flags);
		struct tty_buffer *tb = port->buf.tail;
		if (unlikely(space == 0))
			break;
		memcpy(char_buf_ptr(tb, tb->used), chars, space);
		if (~tb->flags & TTYB_NORMAL)
			memset(flag_buf_ptr(tb, tb->used), flag, space);
		tb->used += space;
		copied += space;
		chars += space;
		/* There is a small chance that we need to split the data over
		   several buffers. If this is the case we must loop */
	} while (unlikely(size > copied));
	return copied;
}
EXPORT_SYMBOL(tty_insert_flip_string_fixed_flag);

/**
 *	tty_insert_flip_string_flags	-	Add characters to the tty buffer
 *	@port: tty port
 *	@chars: characters
 *	@flags: flag bytes
 *	@size: size
 *
 *	Queue a series of bytes to the tty buffering. For each character
 *	the flags array indicates the status of the character. Returns the
 *	number added.
 */

int tty_insert_flip_string_flags(struct tty_port *port,
		const unsigned char *chars, const char *flags, size_t size)
{
	int copied = 0;
	do {
		int goal = min_t(size_t, size - copied, TTY_BUFFER_PAGE);
		int space = tty_buffer_request_room(port, goal);
		struct tty_buffer *tb = port->buf.tail;
		if (unlikely(space == 0))
			break;
		memcpy(char_buf_ptr(tb, tb->used), chars, space);
		memcpy(flag_buf_ptr(tb, tb->used), flags, space);
		tb->used += space;
		copied += space;
		chars += space;
		flags += space;
		/* There is a small chance that we need to split the data over
		   several buffers. If this is the case we must loop */
	} while (unlikely(size > copied));
	return copied;
}
EXPORT_SYMBOL(tty_insert_flip_string_flags);

/**
 *	__tty_insert_flip_char   -	Add one character to the tty buffer
 *	@port: tty port
 *	@ch: character
 *	@flag: flag byte
 *
 *	Queue a single byte to the tty buffering, with an optional flag.
 *	This is the slow path of tty_insert_flip_char.
 */
/**
 * __tty_insert_flip_char   -  将一个字符添加到 tty 缓冲区
 * @port: tty 端口
 * @ch: 字符
 * @flag: 标志字节
 *
 * 将单个字节排队到 tty 缓冲中，带有一个可选的标志。
 * 这是 tty_insert_flip_char 的慢速路径。
 */
int __tty_insert_flip_char(struct tty_port *port, unsigned char ch, char flag)
{
	struct tty_buffer *tb;
	/* 如果flag为normal则为ttyB_normal==1，否则为0 */
	/* ttyB_normal 也即不含符号 */
	int flags = (flag == TTY_NORMAL) ? TTYB_NORMAL : 0;

	/* 分配空间 */
	if (!__tty_buffer_request_room(port, 1, flags))
		/* 分配空间失败，则直接返回 */
		return 0;

	/* 保存字符 */
	tb = port->buf.tail;
	/* 不为normal，则保存符号 */
	if (~tb->flags & TTYB_NORMAL)
		*flag_buf_ptr(tb, tb->used) = flag;
	*char_buf_ptr(tb, tb->used++) = ch;

	return 1;
}
EXPORT_SYMBOL(__tty_insert_flip_char);

/**
 *	tty_prepare_flip_string		-	make room for characters
 *	@port: tty port
 *	@chars: return pointer for character write area
 *	@size: desired size
 *
 *	Prepare a block of space in the buffer for data. Returns the length
 *	available and buffer pointer to the space which is now allocated and
 *	accounted for as ready for normal characters. This is used for drivers
 *	that need their own block copy routines into the buffer. There is no
 *	guarantee the buffer is a DMA target!
 */

int tty_prepare_flip_string(struct tty_port *port, unsigned char **chars,
		size_t size)
{
	int space = __tty_buffer_request_room(port, size, TTYB_NORMAL);
	if (likely(space)) {
		struct tty_buffer *tb = port->buf.tail;
		*chars = char_buf_ptr(tb, tb->used);
		if (~tb->flags & TTYB_NORMAL)
			memset(flag_buf_ptr(tb, tb->used), TTY_NORMAL, space);
		tb->used += space;
	}
	return space;
}
EXPORT_SYMBOL_GPL(tty_prepare_flip_string);

/**
 *	tty_ldisc_receive_buf		-	forward data to line discipline
 * 将数据转发到行规程
 *	@ld:	line discipline to process input
 *	@p:	char buffer
 *	@f:	TTY_* flags buffer
 *	@count:	number of bytes to process
 *
 *	Callers other than flush_to_ldisc() need to exclude the kworker
 *	from concurrent use of the line discipline, see paste_selection().
 * flush_to_ldisc（）以外的调用程序需要将kworker排除在行规程的并发使用之外，请参见paste_selection（）。
 *
 *	Returns the number of bytes processed
 */
int tty_ldisc_receive_buf(struct tty_ldisc *ld, const unsigned char *p,
			  char *f, int count)
{
	if (ld->ops->receive_buf2)
		count = ld->ops->receive_buf2(ld->tty, p, f, count);
	else {
		count = min_t(int, count, ld->tty->receive_room);
		if (count && ld->ops->receive_buf)
			ld->ops->receive_buf(ld->tty, p, f, count);
	}
	return count;
}
EXPORT_SYMBOL_GPL(tty_ldisc_receive_buf);

/**
 * @brief 将传入的head空间的中的count字节的数据通过port->client_ops->receive_buf进行处理
 * 
 * @param[] port 端口
 * @param[] head tty_buffer指针
 * @param[] count 待发送的字节数
 * @return int 
 */
static int
receive_buf(struct tty_port *port, struct tty_buffer *head, int count)
{
	/* 获取要读写的起始地址 */
	unsigned char *p = char_buf_ptr(head, head->read);
	char	      *f = NULL;
	int n;

	if (~head->flags & TTYB_NORMAL)
	/* 非normal数据，f为flag的保存位置 */
		f = flag_buf_ptr(head, head->read);

	/* 这里将p指针传递下去，也即buffer头的起始地址 */
	n = port->client_ops->receive_buf(port, p, f, count);
	if (n > 0)
		/* 将p其实地址的n个字节清空 */
		memset(p, 0, n);
	return n;
}

/**
 *	flush_to_ldisc
 *	@work: tty structure passed from work queue.
 *
 *	This routine is called out of the software interrupt to flush data
 *	from the buffer chain to the line discipline.
 *
 *	The receive_buf method is single threaded for each tty instance.
 *
 *	Locking: takes buffer lock to ensure single-threaded flip buffer
 *		 'consumer'
 */
/**
 *	flush_to_ldisc
 *	@work: 从工作队列传递的 tty 结构体。
 *
 *	此例程在软件中断中被调用，用于将数据从缓冲区链刷新到线路规程 (line discipline)。
 *
 *	对于每个 tty 实例，receive_buf 方法都是单线程的。
 *
 *	加锁：获取缓冲区锁以确保单线程的翻转缓冲区“消费者”。
 */
static void flush_to_ldisc(struct work_struct *work)
{
	/* 通过该work成员信息，获取到对应的tty_prot信息 */
	struct tty_port *port = container_of(work, struct tty_port, buf.work);
	/* 获取到该port的buffer */
	struct tty_bufhead *buf = &port->buf;

	mutex_lock(&buf->lock);

	while (1) {
		struct tty_buffer *head = buf->head;
		struct tty_buffer *next;
		int count;

		/* Ldisc or user is trying to gain exclusive access */
		/* 线路规程或用户尝试获得独占访问权 */
		if (atomic_read(&buf->priority))
			break;

		/* paired w/ release in __tty_buffer_request_room();
		 * ensures commit value read is not stale if the head
		 * is advancing to the next buffer
		 */
		/* 与 __tty_buffer_request_room() 中的 release 配对；
		* 确保读取的提交值 (commit value) 不是过时的，如果头部 (head)
		* 正在前进到下一个缓冲区。
		*/
		next = smp_load_acquire(&head->next);
		/* paired w/ release in __tty_buffer_request_room() or in
		 * tty_buffer_flush(); ensures we see the committed buffer data
		 */
		/* 与 __tty_buffer_request_room() 或
		* tty_buffer_flush() 中的 release 配对；确保我们看到已提交的缓冲区数据
		*/
		/* 待发送的字符个数 */
		count = smp_load_acquire(&head->commit) - head->read;
		if (!count) {
		/* 待发送字符个数为0 */
			if (next == NULL)
				break;
			buf->head = next;
			/* 释放该tty_buffer空间 */
			tty_buffer_free(port, head);
			continue;
		}

		/* 将传入的head空间的中的count字节的数据通过port->client_ops->receive_buf进行处理
		返回处理的字节个数 */
		count = receive_buf(port, head, count);
		if (!count)
			break;

		/* 更新buff的起始地址 */
		head->read += count;

		if (need_resched())
			cond_resched();
	}

	mutex_unlock(&buf->lock);

}

/* 将当前tty_buffer提交的字节数保存到commit内容中 */
static inline void tty_flip_buffer_commit(struct tty_buffer *tail)
{
	/*
	 * Paired w/ acquire in flush_to_ldisc(); ensures flush_to_ldisc() sees
	 * buffer data.
	 */
	smp_store_release(&tail->commit, tail->used);
}

/**
 *	tty_flip_buffer_push	-	terminal
 *	@port: tty port to push
 *
 *	Queue a push of the terminal flip buffers to the line discipline.
 *	Can be called from IRQ/atomic context.
 * 排队将终端翻转缓冲区推送到线路规程。可以从IRQ/原子上下文调用。
 *
 *	In the event of the queue being busy for flipping the work will be
 *	held off and retried later.
 * 如果队列正忙于翻转工作，则将推迟并稍后重试。
 */

void tty_flip_buffer_push(struct tty_port *port)
{
	struct tty_bufhead *buf = &port->buf;

	/* 将当前tty_buffer提交的字节数保存到commit内容中 */
	tty_flip_buffer_commit(buf->tail);
	/* 加入工作队列 */
	queue_work(system_unbound_wq, &buf->work);
}
EXPORT_SYMBOL(tty_flip_buffer_push);

/**
 * tty_insert_flip_string_and_push_buffer - add characters to the tty buffer and
 *	push
 * @port: tty port
 * @chars: characters
 * @size: size
 *
 * The function combines tty_insert_flip_string() and tty_flip_buffer_push()
 * with the exception of properly holding the @port->lock.
 *
 * To be used only internally (by pty currently).
 *
 * Returns: the number added.
 */
int tty_insert_flip_string_and_push_buffer(struct tty_port *port,
		const unsigned char *chars, size_t size)
{
	struct tty_bufhead *buf = &port->buf;
	unsigned long flags;

	spin_lock_irqsave(&port->lock, flags);
	size = tty_insert_flip_string(port, chars, size);
	if (size)
		tty_flip_buffer_commit(buf->tail);
	spin_unlock_irqrestore(&port->lock, flags);

	queue_work(system_unbound_wq, &buf->work);

	return size;
}

/**
 *	tty_buffer_init		-	prepare a tty buffer structure
 *	@port: tty port to initialise
 *
 *	Set up the initial state of the buffer management for a tty device.
 *	Must be called before the other tty buffer functions are used.
 */

/**
 *	tty_buffer_init		-	准备一个 tty 缓冲区结构
 *	@port: 要初始化的 tty 端口
 *
 *	设置 tty 设备的缓冲区管理的初始状态。
 *	必须在使用其他 tty 缓冲区函数之前调用。
 */
void tty_buffer_init(struct tty_port *port)
{
	struct tty_bufhead *buf = &port->buf;

	mutex_init(&buf->lock);
	/* 对tty_buffer进行初始化 */
	tty_buffer_reset(&buf->sentinel, 0);
	buf->head = &buf->sentinel;
	buf->tail = &buf->sentinel;
	init_llist_head(&buf->free);
	atomic_set(&buf->mem_used, 0);
	atomic_set(&buf->priority, 0);
	/* 工作任务创建 */
	INIT_WORK(&buf->work, flush_to_ldisc);
	buf->mem_limit = TTYB_DEFAULT_MEM_LIMIT;
}

/**
 *	tty_buffer_set_limit	-	change the tty buffer memory limit
 *	@port: tty port to change
 *
 *	Change the tty buffer memory limit.
 *	Must be called before the other tty buffer functions are used.
 */

int tty_buffer_set_limit(struct tty_port *port, int limit)
{
	if (limit < MIN_TTYB_SIZE)
		return -EINVAL;
	port->buf.mem_limit = limit;
	return 0;
}
EXPORT_SYMBOL_GPL(tty_buffer_set_limit);

/* slave ptys can claim nested buffer lock when handling BRK and INTR */
void tty_buffer_set_lock_subclass(struct tty_port *port)
{
	lockdep_set_subclass(&port->buf.lock, TTY_LOCK_SLAVE);
}

bool tty_buffer_restart_work(struct tty_port *port)
{
	return queue_work(system_unbound_wq, &port->buf.work);
}

bool tty_buffer_cancel_work(struct tty_port *port)
{
	return cancel_work_sync(&port->buf.work);
}

void tty_buffer_flush_work(struct tty_port *port)
{
	flush_work(&port->buf.work);
}
