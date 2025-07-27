/*
 * @Author: lzh liao.zenghui@zte.com.cn
 * @Date: 2024-02-04 10:13:48
 * @LastEditors: lzh liao.zenghui@zte.com.cn
 * @LastEditTime: 2024-02-04 10:37:07
 * @FilePath: /linux-5.10.186/drivers/base/init.c
 * @Description: 这是默认设置,请设置`customMade`, 打开koroFileHeader查看配置 进行设置: https://github.com/OBKoro1/koro1FileHeader/wiki/%E9%85%8D%E7%BD%AE
 */
// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2002-3 Patrick Mochel
 * Copyright (c) 2002-3 Open Source Development Labs
 */

#include <linux/device.h>
#include <linux/init.h>
#include <linux/memory.h>
#include <linux/of.h>

#include "base.h"

/**
 * driver_init - initialize driver model.
 *
 * Call the driver model init functions to initialize their
 * subsystems. Called early from init/main.c.
 */
/**
 * driver_init - 初始化驱动模型。
 *
 * 调用驱动模型初始化函数来初始化它们的子系统。
 * 在 init/main.c 中早期被调用。
 */
void __init driver_init(void)
{
	/* These are the core pieces */
	/* 挂载devtmpfs文件系统 */
	devtmpfs_init();
	/* 设备初始化 */
	/* 这里应该是相关设备目录的初始化，并没有进行实质的设备初始化 */
	devices_init();
	/* 总线初始化，这里会初始化总线目录 */
	buses_init();
	classes_init();
	firmware_init();
	hypervisor_init();

	/* These are also core pieces, but must come after the
	 * core core pieces.
	 */
	of_core_init();
	/* 平台总线注册 */
	platform_bus_init();
	cpu_dev_init();
	memory_dev_init();
	container_dev_init();
}
