/*
 * @Author: lzh liao.zenghui@zte.com.cn
 * @Date: 2024-02-04 10:14:55
 * @LastEditors: lzh liao.zenghui@zte.com.cn
 * @LastEditTime: 2024-02-21 15:01:10
 * @FilePath: /linux-5.10.186/include/linux/tty_flip.h
 * @Description: 这是默认设置,请设置`customMade`, 打开koroFileHeader查看配置 进行设置: https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE
 */
/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_TTY_FLIP_H
#define _LINUX_TTY_FLIP_H

extern int tty_buffer_set_limit(struct tty_port *port, int limit);
extern int tty_buffer_space_avail(struct tty_port *port);
extern int tty_buffer_request_room(struct tty_port *port, size_t size);
extern int tty_insert_flip_string_flags(struct tty_port *port,
		const unsigned char *chars, const char *flags, size_t size);
extern int tty_insert_flip_string_fixed_flag(struct tty_port *port,
		const unsigned char *chars, char flag, size_t size);
extern int tty_prepare_flip_string(struct tty_port *port,
		unsigned char **chars, size_t size);
extern void tty_flip_buffer_push(struct tty_port *port);
int __tty_insert_flip_char(struct tty_port *port, unsigned char ch, char flag);


/**
 * @brief 对字符进行保存，如果需要保存符号信息，而之前的buf没有符号区域，则需要新分配空间
 * 如果之前存在符号区域，而当前字符为normal，则不影响，符号为TTY_NORMAL即可
 * 另外，这里数据与符号是挨着的，先符号，再数据
 * 
 * @param[] port 
 * @param[] ch 串口接收到的字符
 * @param[] flag 当前控制器的状态
 * @return int 
 */
static inline int tty_insert_flip_char(struct tty_port *port,
					unsigned char ch, char flag)
{
	struct tty_buffer *tb = port->buf.tail;
	int change;

	/* 如果当前tty_buf为NORAML且当前flag不为NORMAL，则change为1，表示状态发生改变，
	不严格满足上述两个条件均算未改变，则为0 */
	/* change=0：1、当前buf不为normal 或 2、当前ch的flag为normal */
	change = (tb->flags & TTYB_NORMAL) && (flag != TTY_NORMAL);
	/* 如果状态未发生改变且使用的空间小于空间容量，则存放到缓存中 */
	if (!change && tb->used < tb->size) {
	/* 走这个分支只有两种情况:1、当前buf不为normal 或 2、当前ch的flag为normal */
		if (~tb->flags & TTYB_NORMAL)
		/* 如果之前缓存不为NORMAL，则需要保存当前的flag信息 */
			*flag_buf_ptr(tb, tb->used) = flag;
		/* 将字符写入到tty_buf */
		*char_buf_ptr(tb, tb->used++) = ch;
		return 1;
	}
	/* 如果状态发生了改变或者没有空间可以使用了，调用下面的函数分配空间，并保存 */
	return __tty_insert_flip_char(port, ch, flag);
}

static inline int tty_insert_flip_string(struct tty_port *port,
		const unsigned char *chars, size_t size)
{
	return tty_insert_flip_string_fixed_flag(port, chars, TTY_NORMAL, size);
}

extern void tty_buffer_lock_exclusive(struct tty_port *port);
extern void tty_buffer_unlock_exclusive(struct tty_port *port);

int tty_insert_flip_string_and_push_buffer(struct tty_port *port,
		const unsigned char *chars, size_t cnt);

#endif /* _LINUX_TTY_FLIP_H */
