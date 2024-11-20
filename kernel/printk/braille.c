/*
 * @Author: lzh liao.zenghui@zte.com.cn
 * @Date: 2024-02-04 10:15:02
 * @LastEditors: lzh liao.zenghui@zte.com.cn
 * @LastEditTime: 2024-02-21 15:03:04
 * @FilePath: /linux-5.10.186/kernel/printk/braille.c
 * @Description: 这是默认设置,请设置`customMade`, 打开koroFileHeader查看配置 进行设置: https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE
 */
// SPDX-License-Identifier: GPL-2.0
#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/kernel.h>
#include <linux/console.h>
#include <linux/errno.h>
#include <linux/string.h>

#include "console_cmdline.h"
#include "braille.h"

/**
 * @brief 这里感觉是判断命令参数是否具有前缀brl,和brl=，如果存在，则将brl=之后的字符视为选项
 * 
 * @param[] str 设置console后的命令参数
 * @param[] brl_options 用于返回字段中前缀之后的字符起始地址，也即brl选项
 * @return int 正常情况下返回0
 */
int _braille_console_setup(char **str, char **brl_options)
{
	size_t len;

	len = str_has_prefix(*str, "brl,");
	if (len) {
		*brl_options = "";
		*str += len;
		return 0;
	}

	len = str_has_prefix(*str, "brl=");
	if (len) {
		*brl_options = *str + len;
		*str = strchr(*brl_options, ',');
		if (!*str) {
		/* 如果该参数后直接跟的,则标识没有定义port name，报错 */
			pr_err("need port name after brl=\n");
			return -EINVAL;
		}
		/* 如果检测到该字段，则将该字段起始位置设置为0，后续不会再处理了 */
		*((*str)++) = 0;
	}

	return 0;
}

int
_braille_register_console(struct console *console, struct console_cmdline *c)
{
	int rtn = 0;

	if (c->brl_options) {
		console->flags |= CON_BRL;
		rtn = braille_register_console(console, c->index, c->options,
					       c->brl_options);
	}

	return rtn;
}

int
_braille_unregister_console(struct console *console)
{
	if (console->flags & CON_BRL)
		return braille_unregister_console(console);

	return 0;
}
