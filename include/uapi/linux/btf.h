/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* Copyright (c) 2018 Facebook */
#ifndef _UAPI__LINUX_BTF_H__
#define _UAPI__LINUX_BTF_H__

#include <linux/types.h>

//魔数字，根据该内容还可以判断大小端信息
#define BTF_MAGIC	0xeB9F
#define BTF_VERSION	1

/* 从这里可以看出，BTF文件类似于ELF文件，由头部指定了具体保存type和str的起始地址
而具体的type则使用特定的结构体进行描述，见下struct btf_type */
struct btf_header {
	__u16	magic;
	__u8	version;
	__u8	flags;
	__u32	hdr_len;

	/* All offsets are in bytes relative to the end of this header */
	/* 也即相较于当前header结束位置的地址 */
	/* type：保存了对应文件的类型信息 */
	__u32	type_off;	/* offset of type section	*/
	__u32	type_len;	/* length of type section	*/
	/* 保存的是字符串信息，包括类型名、成员名等 */
	__u32	str_off;	/* offset of string section	*/
	__u32	str_len;	/* length of string section	*/
};

/* Max # of type identifier */
/* 这里也可以看出，type id不仅仅支持下面的几种 */
#define BTF_MAX_TYPE	0x000fffff
/* Max offset into the string section */
#define BTF_MAX_NAME_OFFSET	0x00ffffff
/* Max # of struct/union/enum members or func args */
/* 该值为65536 需要注意的是，这里是结构体、联合体、枚举成员和函数参数
的个数，非map中成员的个数 */
#define BTF_MAX_VLEN	0xffff

/* btf类型结构体，不同类型在该结构体后面还会跟上实际的数据信息
数据结构体的类型由type决定，个数由info中的vlen字段决定 */
struct btf_type {
	/* 也即在字符串段中的偏移量，表示类型名 */
	__u32 name_off;
	/* "info" bits arrangement
	 * bits  0-15: vlen (e.g. # of struct's members)
	 * bits 16-23: unused
	 * bits 24-27: kind (e.g. int, ptr, array...etc)
	 * bits 28-30: unused
	 * bit     31: kind_flag, currently used by
	 *             struct, union and fwd
	 */
	/* 包含btf类型kind、成员数量vlen等元数据 */
	__u32 info;
	/* "size" is used by INT, ENUM, STRUCT, UNION and DATASEC.
	 * "size" tells the size of the type it is describing.
	 *
	 * "type" is used by PTR, TYPEDEF, VOLATILE, CONST, RESTRICT,
	 * FUNC, FUNC_PROTO and VAR.
	 * type：被  PTR, TYPEDEF, VOLATILE, CONST, RESTRICT, FUNC 和 FUNC_PROTO 使用
	 * 是指另一个类型的 type_id
	 * "type" is a type_id referring to another type.
	 */
	/* size：INT、ENUM、STRUCT  和 UNION 使用，用于描述该类型占用的字节大小
	type：被PTR, TYPEDEF, VOLATILE, CONST, RESTRICT, FUNC 和 FUNC_PROTO 使用，指向其引用的type id
	 */
	union {
		__u32 size;
		__u32 type;
	};
};

/* 对info信息的解析 */
#define BTF_INFO_KIND(info)	(((info) >> 24) & 0x0f)
#define BTF_INFO_VLEN(info)	((info) & 0xffff)
#define BTF_INFO_KFLAG(info)	((info) >> 31)


/* btf数据类型
0预留给void
BTF 支持多种类型（Kinds），每种类型在 btf_type 后面可能跟有额外的特定数据
*/
#define BTF_KIND_UNKN		0	/* Unknown	*/
/* 描述整数。后跟一个 32 位信息，描述位宽（Bit width）和编码（有符号/无符号） */
#define BTF_KIND_INT		1	/* Integer	*/
/* 描述指针。它的 type 字段指向被指向类型的 ID。 */
#define BTF_KIND_PTR		2	/* Pointer	*/
/* 描述数组。其后紧跟 一个 struct btf_array 结构体 */
#define BTF_KIND_ARRAY		3	/* Array	*/
/* 
BTF_KIND_STRUCT / UNION: 描述结构体或联合体。
	其后紧跟一组 struct btf_member 结构。
	每个 btf_member 包含：成员名偏移、成员类型 ID、成员位偏移（Bit Offset）。
	这是实现 CO-RE 重定位的关键，因为它记录了字段名对应的偏移量
*/
#define BTF_KIND_STRUCT		4	/* Struct	*/
#define BTF_KIND_UNION		5	/* Union	*/
#define BTF_KIND_ENUM		6	/* Enumeration	*/
/* 前向引用 */
#define BTF_KIND_FWD		7	/* Forward	*/
/* 类型定义 */
#define BTF_KIND_TYPEDEF	8	/* Typedef	*/
#define BTF_KIND_VOLATILE	9	/* Volatile	*/
#define BTF_KIND_CONST		10	/* Const	*/
#define BTF_KIND_RESTRICT	11	/* Restrict	*/
/* 描述一个具体的函数及其关联的原型。这使得 bpftool 能显示内核函数的签名 */
#define BTF_KIND_FUNC		12	/* Function	*/
/* 描述函数原型（参数列表和返回值类型） */
#define BTF_KIND_FUNC_PROTO	13	/* Function Proto	*/
/* 描述全局变量 */
#define BTF_KIND_VAR		14	/* Variable	*/
/* 数据部分：描述数据段（如 .bss, .data），记录段内包含哪些变量 */
#define BTF_KIND_DATASEC	15	/* Section	*/
#define BTF_KIND_MAX		BTF_KIND_DATASEC
#define NR_BTF_KINDS		(BTF_KIND_MAX + 1)

/* For some specific BTF_KIND, "struct btf_type" is immediately
 * followed by extra data.
 */
/* 对于一些特定类型的type，在btf_type后面会附加额外的数据信息 */

/* BTF_KIND_INT is followed by a u32 and the following
 * is the 32 bits arrangement:
 */
/* 在ini类型后面会跟上一个u32长度的数据，包括了encoding、offset、bits */
#define BTF_INT_ENCODING(VAL)	(((VAL) & 0x0f000000) >> 24)
#define BTF_INT_OFFSET(VAL)	(((VAL) & 0x00ff0000) >> 16)
#define BTF_INT_BITS(VAL)	((VAL)  & 0x000000ff)
/* LQ:那么 offset和bit字段是干嘛的？ */

/* Attributes stored in the BTF_INT_ENCODING */
/* encoding字段用于标识 有符号、字符、布尔类型 */
#define BTF_INT_SIGNED	(1 << 0)
#define BTF_INT_CHAR	(1 << 1)
#define BTF_INT_BOOL	(1 << 2)

/* BTF_KIND_ENUM is followed by multiple "struct btf_enum".
 * The exact number of btf_enum is stored in the vlen (of the
 * info in "struct btf_type").
 */
/* 枚举类型后会跟该结构体，而具体的数量依赖struct btf_type->info中的vlen值 */
struct btf_enum {
	__u32	name_off;
	__s32	val;
};

/* BTF_KIND_ARRAY is followed by one "struct btf_array" */
/* 描述数组。在数组类型的struct btf_type后会跟着 一个 struct btf_array 结构体 */
struct btf_array {
	__u32	type;
	__u32	index_type;
	__u32	nelems;
};

/* BTF_KIND_STRUCT and BTF_KIND_UNION are followed
 * by multiple "struct btf_member".  The exact number
 * of btf_member is stored in the vlen (of the info in
 * "struct btf_type").
 */
/* 结构体和联合体后面会跟着多个该结构体成员，成员个数在 struct btf_type->info 中的 vlen 字段 */
struct btf_member {
	__u32	name_off;
	__u32	type;
	/* If the type info kind_flag is set, the btf_member offset
	 * contains both member bitfield size and bit offset. The
	 * bitfield size is set for bitfield members. If the type
	 * info kind_flag is not set, the offset contains only bit
	 * offset.
	 */
	__u32	offset;
};

/* If the struct/union type info kind_flag is set, the
 * following two macros are used to access bitfield_size
 * and bit_offset from btf_member.offset.
 */
#define BTF_MEMBER_BITFIELD_SIZE(val)	((val) >> 24)
#define BTF_MEMBER_BIT_OFFSET(val)	((val) & 0xffffff)

/* BTF_KIND_FUNC_PROTO is followed by multiple "struct btf_param".
 * The exact number of btf_param is stored in the vlen (of the
 * info in "struct btf_type").
 */
/* 函数原型类型的struct btf_type后会跟着多个struct btf_param成员，
成员个数在 struct btf_type->info 中的 vlen 字段 */
struct btf_param {
	__u32	name_off;
	__u32	type;
};

/* 变量链接属性 */
enum {
	BTF_VAR_STATIC = 0,
	BTF_VAR_GLOBAL_ALLOCATED = 1,
	BTF_VAR_GLOBAL_EXTERN = 2,
};

/* 函数链接属性 */
enum btf_func_linkage {
	BTF_FUNC_STATIC = 0,
	BTF_FUNC_GLOBAL = 1,
	BTF_FUNC_EXTERN = 2,
};

/* BTF_KIND_VAR is followed by a single "struct btf_var" to describe
 * additional information related to the variable such as its linkage.
 */
/* 变量类型后面附加的信息，包括变量的链接属性 static/global/extern */
struct btf_var {
	__u32	linkage;
};

/* BTF_KIND_DATASEC is followed by multiple "struct btf_var_secinfo"
 * to describe all BTF_KIND_VAR types it contains along with it's
 * in-section offset as well as size.
 */
/* 数据段类型后的附加信息，如表述bss、data、rodata */
struct btf_var_secinfo {
	/* 变量类型 */
	__u32	type;
	/* 变量在数据段中的偏移 */
	__u32	offset;
	/* 变量大小 */
	__u32	size;
};

#endif /* _UAPI__LINUX_BTF_H__ */
