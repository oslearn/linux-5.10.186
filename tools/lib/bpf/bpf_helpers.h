/* SPDX-License-Identifier: (LGPL-2.1 OR BSD-2-Clause) */
#ifndef __BPF_HELPERS__
#define __BPF_HELPERS__

/*
 * Note that bpf programs need to include either
 * vmlinux.h (auto-generated from BTF) or linux/types.h
 * in advance since bpf_helper_defs.h uses such types
 * as __u64.
 */
#include "bpf_helper_defs.h"

/* 定义指定val长度的int类型数组 */
#define __uint(name, val) int (*name)[val]
/* 定义val类型的指针 */
#define __type(name, val) typeof(val) *name
/* 定义val类型的数组 */
#define __array(name, val) typeof(val) *name[]

/* Helper macro to print out debug messages */
#define bpf_printk(fmt, ...)				\
({							\
	char ____fmt[] = fmt;				\
	bpf_trace_printk(____fmt, sizeof(____fmt),	\
			 ##__VA_ARGS__);		\
})

/*
 * Helper macro to place programs, maps, license in
 * different sections in elf_bpf file. Section names
 * are interpreted by elf_bpf loader
 */
/* 
"Helper macro to place programs, maps, license in different sections in elf_bpf file."
辅助宏 (Helper macro): 指的是 SEC() 这个宏。
放置程序、映射、许可证 (place programs, maps, license): BPF 程序（BPF_PROG_TYPE_KPROBE,
 BPF_PROG_TYPE_XDP 等）、BPF 映射（BPF_MAP_TYPE_HASH, BPF_MAP_TYPE_ARRAY 等）以及许可
 证信息（通过 char LICENSE[] SEC("license") = "GPL"; 定义）都是 BPF ELF 文件中的不同组成部分。
elf_bpf 文件中的不同节区 (different sections in elf_bpf file): 编译后的 BPF 程序是一
个 ELF（Executable and Linkable Format）文件。ELF 文件由不同的节区（sections）组成，
每个节区存储不同类型的数据或代码。例如，BPF 程序代码通常放在 .text 或 .bpf_prog 节区，
映射定义放在 .maps 节区等。这个宏的作用就是将不同的 BPF 组件放置到 ELF 文件的相应节区中。

"Section names are interpreted by libbpf depending on the context (BPF programs, BPF maps, extern variables, etc)."
节区名称由 libbpf 根据上下文进行解释 (Section names are interpreted by 
libbpf depending on the context): libbpf 是一个用于加载和管理 BPF 程序的库。
当你使用 SEC("xdp") 定义一个 BPF 程序时，libbpf 会识别这个节区名称 xdp，并知道
这是一个 XDP 类型的 BPF 程序，从而知道如何加载和附加它。类似地，SEC("maps") 表示一
个 BPF 映射定义，SEC("license") 表示许可证信息。libbpf 依靠这些特定的节区名称来解析
和理解 ELF 文件中包含的 BPF 组件。
*/
/* 也即最终是由libbpf根据内容进行解释是程序段还是map之类的 */
#define SEC(NAME) __attribute__((section(NAME), used))

#ifndef __always_inline
#define __always_inline __attribute__((always_inline))
#endif
#ifndef __noinline
#define __noinline __attribute__((noinline))
#endif
#ifndef __weak
#define __weak __attribute__((weak))
#endif

/*
 * Helper macro to manipulate data structures
 */
#ifndef offsetof
#define offsetof(TYPE, MEMBER)	((unsigned long)&((TYPE *)0)->MEMBER)
#endif
#ifndef container_of
#define container_of(ptr, type, member)				\
	({							\
		void *__mptr = (void *)(ptr);			\
		((type *)(__mptr - offsetof(type, member)));	\
	})
#endif

/*
 * Helper macro to throw a compilation error if __bpf_unreachable() gets
 * built into the resulting code. This works given BPF back end does not
 * implement __builtin_trap(). This is useful to assert that certain paths
 * of the program code are never used and hence eliminated by the compiler.
 *
 * For example, consider a switch statement that covers known cases used by
 * the program. __bpf_unreachable() can then reside in the default case. If
 * the program gets extended such that a case is not covered in the switch
 * statement, then it will throw a build error due to the default case not
 * being compiled out.
 */
/*
 * 这是一个辅助宏，用于在 __bpf_unreachable() 被编译进最终代码时抛出编译错误。
 * 之所以能实现，是因为 BPF 后端没有实现 __builtin_trap()。
 * 这对于断言程序代码的某些路径永不被使用并因此被编译器消除很有用。
 *
 * 例如，考虑一个覆盖程序所使用的已知情况的 switch 语句。
 * __bpf_unreachable() 可以放在 default 情况中。
 * 如果程序被扩展，使得某个情况未在 switch 语句中覆盖，
 * 那么由于 default 情况未能被编译器消除，它将抛出构建错误。
 */
/* 显式的标识该分支不可达，如果走到该分支，则说明存在问题，报错 */
#ifndef __bpf_unreachable
# define __bpf_unreachable()	__builtin_trap()
#endif

/*
 * Helper function to perform a tail call with a constant/immediate map slot.
 */
#if __clang_major__ >= 8 && defined(__bpf__)
static __always_inline void
bpf_tail_call_static(void *ctx, const void *map, const __u32 slot)
{
	if (!__builtin_constant_p(slot))
		__bpf_unreachable();

	/*
	 * Provide a hard guarantee that LLVM won't optimize setting r2 (map
	 * pointer) and r3 (constant map index) from _different paths_ ending
	 * up at the _same_ call insn as otherwise we won't be able to use the
	 * jmpq/nopl retpoline-free patching by the x86-64 JIT in the kernel
	 * given they mismatch. See also d2e4c1e6c294 ("bpf: Constant map key
	 * tracking for prog array pokes") for details on verifier tracking.
	 *
	 * Note on clobber list: we need to stay in-line with BPF calling
	 * convention, so even if we don't end up using r0, r4, r5, we need
	 * to mark them as clobber so that LLVM doesn't end up using them
	 * before / after the call.
	 */
	asm volatile("r1 = %[ctx]\n\t"
		     "r2 = %[map]\n\t"
		     "r3 = %[slot]\n\t"
		     "call 12"
		     :: [ctx]"r"(ctx), [map]"r"(map), [slot]"i"(slot)
		     : "r0", "r1", "r2", "r3", "r4", "r5");
}
#endif

/*
 * Helper structure used by eBPF C program
 * to describe BPF map attributes to libbpf loader
 */
/* eBPF C 程序使用的辅助结构，用于向 libbpf 加载器描述 BPF map属性 */
struct bpf_map_def {
	unsigned int type;
	unsigned int key_size;
	unsigned int value_size;
	unsigned int max_entries;
	unsigned int map_flags;
};

enum libbpf_pin_type {
	LIBBPF_PIN_NONE,
	/* PIN_BY_NAME: pin maps by name (in /sys/fs/bpf by default) */
	LIBBPF_PIN_BY_NAME,
};

/* 三态 */
enum libbpf_tristate {
	TRI_NO = 0,
	TRI_YES = 1,
	TRI_MODULE = 2,
};

#define __kconfig __attribute__((section(".kconfig")))
#define __ksym __attribute__((section(".ksyms")))

#endif
