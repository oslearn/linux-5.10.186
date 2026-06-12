/* SPDX-License-Identifier: (LGPL-2.1 OR BSD-2-Clause) */

/*
 * Common user-facing libbpf helpers.
 *
 * Copyright (c) 2019 Facebook
 */

#ifndef __LIBBPF_LIBBPF_COMMON_H
#define __LIBBPF_LIBBPF_COMMON_H

#include <string.h>

#ifndef LIBBPF_API
/* 申明了内核提供给用户态bpf程序使用的API */
#define LIBBPF_API __attribute__((visibility("default")))
#endif

#define LIBBPF_DEPRECATED(msg) __attribute__((deprecated(msg)))

/* Helper macro to declare and initialize libbpf options struct
 *
 * This dance with uninitialized declaration, followed by memset to zero,
 * followed by assignment using compound literal syntax is done to preserve
 * ability to use a nice struct field initialization syntax and **hopefully**
 * have all the padding bytes initialized to zero. It's not guaranteed though,
 * when copying literal, that compiler won't copy garbage in literal's padding
 * bytes, but that's the best way I've found and it seems to work in practice.
 *
 * Macro declares opts struct of given type and name, zero-initializes,
 * including any extra padding, it with memset() and then assigns initial
 * values provided by users in struct initializer-syntax as varargs.
 */
/* 辅助宏，用于声明和初始化 libbpf 选项结构体
 *
 * 这种先声明未初始化变量，然后用 memset 清零，接着使用复合字面量语法进行赋值的操作，
 * 是为了保留使用简洁的结构体字段初始化语法的能力，并**希望**所有填充字节都能被初始化为零。
 * 然而，当复制字面量时，编译器不保证不会将垃圾数据复制到字面量的填充字节中，
 * 但这是我发现的最好方法，并且在实践中似乎有效。
 *
 * 该宏声明一个给定类型和名称的 opts 结构体，
 * 使用 memset() 将其零初始化（包括任何额外的填充），
 * 然后将用户以结构体初始化语法（通过可变参数）提供的初始值赋给它。
 */
#define DECLARE_LIBBPF_OPTS(TYPE, NAME, ...)				    \
	struct TYPE NAME = ({ 						    \
		memset(&NAME, 0, sizeof(struct TYPE));			    \
		(struct TYPE) {						    \
			.sz = sizeof(struct TYPE),			    \
			__VA_ARGS__					    \
		};							    \
	})

#endif /* __LIBBPF_LIBBPF_COMMON_H */
