#ifndef _UAPI_LINUX_VIRTIO_CONFIG_H
#define _UAPI_LINUX_VIRTIO_CONFIG_H
/* This header, excluding the #ifdef __KERNEL__ part, is BSD licensed so
 * anyone can use the definitions to implement compatible drivers/servers.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of IBM nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL IBM OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE. */

/* Virtio devices use a standardized configuration space to define their
 * features and pass configuration information, but each implementation can
 * store and access that space differently. */
/* Virtio 设备使用标准化的配置空间来定义其
 * 功能和传递配置信息，但每个实现都可以
 * 以不同的方式存储和访问该空间。*/
#include <linux/types.h>

/* virtio的特性标识位
- 在device->feature中对设备具有的特性进行配置
- 在driver->feature_table中标识了该驱动设备具有的特性 */

/* Status byte for guest to report progress, and synchronize features. */
/* 下面的字段为 guest报告进度和同步特性的状态bit */

/* We have seen device and processed generic fields (VIRTIO_CONFIG_F_VIRTIO) */
/* 已看到设备处理了通用字段 VIRTIO_CONFIG_F_VIRTIO */
#define VIRTIO_CONFIG_S_ACKNOWLEDGE	1
/* We have found a driver for the device. */
/* 已找到设备的驱动程序 */
#define VIRTIO_CONFIG_S_DRIVER		2
/* 驱动程序已使用其配置部分，并感到满意 */
/* Driver has used its parts of the config, and is happy */
#define VIRTIO_CONFIG_S_DRIVER_OK	4
/* Driver has finished configuring features */
/* 驱动程序已完成配置特性 */
#define VIRTIO_CONFIG_S_FEATURES_OK	8
/* Device entered invalid state, driver must reset it */
/* 设备进入无效状态，驱动程序必须重置它 */
#define VIRTIO_CONFIG_S_NEEDS_RESET	0x40
/* We've given up on this device. */
/* 我们已经放弃了这个设备 */
#define VIRTIO_CONFIG_S_FAILED		0x80

/*
 * Virtio feature bits VIRTIO_TRANSPORT_F_START through
 * VIRTIO_TRANSPORT_F_END are reserved for the transport
 * being used (e.g. virtio_ring, virtio_pci etc.), the
 * rest are per-device feature bits.
 */
/*
 * Virtio 特性位 VIRTIO_TRANSPORT_F_START(28) 到 VIRTIO_TRANSPORT_F_END(30) 保留给
 * 传输层使用 (例如 virtio_ring, virtio_pci 等)，
 * 其余(也即38-63)是每个设备的特性位。
 */
#define VIRTIO_TRANSPORT_F_START	28
#define VIRTIO_TRANSPORT_F_END		38

#ifndef VIRTIO_CONFIG_NO_LEGACY
/* Do we get callbacks when the ring is completely used, even if we've
 * suppressed them? */
/* 即使我们抑制了通知，当环完全使用完时，我们是否会收到回调？
也即当ringbuffer使用后，是否进行通知 */
#define VIRTIO_F_NOTIFY_ON_EMPTY	24

/* Can the device handle any descriptor layout? */
/* 设备能否处理任何描述符布局？ */
#define VIRTIO_F_ANY_LAYOUT		27
#endif /* VIRTIO_CONFIG_NO_LEGACY */

/* v1.0 compliant. */
/* 1.0 规范 */
#define VIRTIO_F_VERSION_1		32

/*
 * If clear - device has the platform DMA (e.g. IOMMU) bypass quirk feature.
 * If set - use platform DMA tools to access the memory.
 *
 * Note the reverse polarity (compared to most other features),
 * this is for compatibility with legacy systems.
 */
/*
 * 如果清除 - 设备具有平台 DMA (例如 IOMMU) 旁路怪癖特性。
 * 如果设置 - 使用平台 DMA 工具访问内存。
 *
 * 请注意反向极性 (与大多数其他特性相比)，
 * 这是为了与传统系统兼容。
 */
#define VIRTIO_F_ACCESS_PLATFORM	33
#ifndef __KERNEL__
/* Legacy name for VIRTIO_F_ACCESS_PLATFORM (for compatibility with old userspace) */
#define VIRTIO_F_IOMMU_PLATFORM		VIRTIO_F_ACCESS_PLATFORM
#endif /* __KERNEL__ */

/* This feature indicates support for the packed virtqueue layout. */
/* 此特性表示支持打包的 virtqueue 布局 */
#define VIRTIO_F_RING_PACKED		34

/*
 * This feature indicates that memory accesses by the driver and the
 * device are ordered in a way described by the platform.
 */
/* 此特性表示驱动程序和设备对内存的访问以平台描述的方式进行排序。 */
#define VIRTIO_F_ORDER_PLATFORM		36

/*
 * Does the device support Single Root I/O Virtualization?
 */
/* 设备是否支持单根 I/O 虚拟化？ */
#define VIRTIO_F_SR_IOV			37
#endif /* _UAPI_LINUX_VIRTIO_CONFIG_H */
