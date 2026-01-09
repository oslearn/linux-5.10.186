/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_VIRTIO_H
#define _LINUX_VIRTIO_H
/* Everything a virtio driver needs to work with any particular virtio
 * implementation. */
#include <linux/types.h>
#include <linux/scatterlist.h>
#include <linux/spinlock.h>
#include <linux/device.h>
#include <linux/mod_devicetable.h>
#include <linux/gfp.h>

/**
 * virtqueue - a queue to register buffers for sending or receiving.
 * @list: the chain of virtqueues for this device
 * @callback: the function to call when buffers are consumed (can be NULL).
 * @name: the name of this virtqueue (mainly for debugging)
 * @vdev: the virtio device this queue was created for.
 * @priv: a pointer for the virtqueue implementation to use.
 * @index: the zero-based ordinal number for this queue.
 * @num_free: number of elements we expect to be able to fit.
 *
 * A note on @num_free: with indirect buffers, each buffer needs one
 * element in the queue, otherwise a buffer will need one element per
 * sg element.
 * 
 * virtqueue - 用于注册发送或接收缓冲区的队列。
@list: 此设备的 virtqueue 链表
@callback: 当缓冲区被消费时要调用的函数 (可以为 NULL)。
@name: 此 virtqueue 的名称 (主要用于调试)
@vdev: 创建此队列所针对的 virtio 设备。
@priv: 供 virtqueue 实现使用的指针。
@index: 此队列的从零开始的序号。
@num_free: 我们期望能够容纳的元素数量。
关于 @num_free 的说明：对于间接缓冲区，每个缓冲区在队列中需要一个
元素；否则，每个 sg 元素都需要一个元素。
 */
struct virtqueue {
	struct list_head list;
	void (*callback)(struct virtqueue *vq);
	const char *name;
	/* 关联到对应的设备 */
	struct virtio_device *vdev;
	unsigned int index;
	unsigned int num_free;
	void *priv;
};

int virtqueue_add_outbuf(struct virtqueue *vq,
			 struct scatterlist sg[], unsigned int num,
			 void *data,
			 gfp_t gfp);

int virtqueue_add_inbuf(struct virtqueue *vq,
			struct scatterlist sg[], unsigned int num,
			void *data,
			gfp_t gfp);

int virtqueue_add_inbuf_ctx(struct virtqueue *vq,
			    struct scatterlist sg[], unsigned int num,
			    void *data,
			    void *ctx,
			    gfp_t gfp);

int virtqueue_add_sgs(struct virtqueue *vq,
		      struct scatterlist *sgs[],
		      unsigned int out_sgs,
		      unsigned int in_sgs,
		      void *data,
		      gfp_t gfp);

bool virtqueue_kick(struct virtqueue *vq);

bool virtqueue_kick_prepare(struct virtqueue *vq);

bool virtqueue_notify(struct virtqueue *vq);

void *virtqueue_get_buf(struct virtqueue *vq, unsigned int *len);

void *virtqueue_get_buf_ctx(struct virtqueue *vq, unsigned int *len,
			    void **ctx);

void virtqueue_disable_cb(struct virtqueue *vq);

bool virtqueue_enable_cb(struct virtqueue *vq);

unsigned virtqueue_enable_cb_prepare(struct virtqueue *vq);

bool virtqueue_poll(struct virtqueue *vq, unsigned);

bool virtqueue_enable_cb_delayed(struct virtqueue *vq);

void *virtqueue_detach_unused_buf(struct virtqueue *vq);

unsigned int virtqueue_get_vring_size(struct virtqueue *vq);

bool virtqueue_is_broken(struct virtqueue *vq);

const struct vring *virtqueue_get_vring(struct virtqueue *vq);
dma_addr_t virtqueue_get_desc_addr(struct virtqueue *vq);
dma_addr_t virtqueue_get_avail_addr(struct virtqueue *vq);
dma_addr_t virtqueue_get_used_addr(struct virtqueue *vq);

/**
 * virtio_device - representation of a device using virtio
 * @index: unique position on the virtio bus
 * @failed: saved value for VIRTIO_CONFIG_S_FAILED bit (for restore)
 * @config_enabled: configuration change reporting enabled
 * @config_change_pending: configuration change reported while disabled
 * @config_lock: protects configuration change reporting
 * @dev: underlying device.
 * @id: the device type identification (used to match it with a driver).
 * @config: the configuration ops for this device.
 * @vringh_config: configuration ops for host vrings.
 * @vqs: the list of virtqueues for this device.
 * @features: the features supported by both driver and device.
 * @priv: private pointer for the driver's use.

 *  * virtio_device - 使用 virtio 的设备的表示
 * @index: virtio 总线上的唯一位置
 * @failed: 为 VIRTIO_CONFIG_S_FAILED 位保存的值 (用于恢复)
 * @config_enabled: 配置更改报告已启用
 * @config_change_pending: 在禁用期间报告的配置更改
 * @config_lock: 保护配置更改报告
 * @dev: 底层设备。
 * @id: 设备类型标识 (用于与驱动程序匹配)。
 * @config: 此设备的配置操作。
 * @vringh_config: 主机 vring 的配置操作。
 * @vqs: 此设备的 virtqueue 列表。
 * @features: 驱动程序和设备都支持的特性。
 * @priv: 供驱动程序使用的私有指针。
 */
struct virtio_device {
	int index;
	bool failed;
	bool config_enabled;
	bool config_change_pending;
	spinlock_t config_lock;
	spinlock_t vqs_list_lock; /* Protects VQs list access */
	struct device dev;
	/* 标识了该设备的用途 */
	struct virtio_device_id id;
	/* 该virtio的 配置、获取/设置设备属性 等操作 */
	const struct virtio_config_ops *config;
	/* rb的配置函数结构体 */
	const struct vringh_config_ops *vringh_config;
	struct list_head vqs;
	u64 features;
	void *priv;
};

/* 根据传入的通用设备驱动结构体，获得对应的virtio设备结构体 */
static inline struct virtio_device *dev_to_virtio(struct device *_dev)
{
	return container_of(_dev, struct virtio_device, dev);
}

void virtio_add_status(struct virtio_device *dev, unsigned int status);
int register_virtio_device(struct virtio_device *dev);
void unregister_virtio_device(struct virtio_device *dev);
bool is_virtio_device(struct device *dev);

void virtio_break_device(struct virtio_device *dev);

void virtio_config_changed(struct virtio_device *dev);
void virtio_config_disable(struct virtio_device *dev);
void virtio_config_enable(struct virtio_device *dev);
#ifdef CONFIG_PM_SLEEP
int virtio_device_freeze(struct virtio_device *dev);
int virtio_device_restore(struct virtio_device *dev);
#endif

size_t virtio_max_dma_size(struct virtio_device *vdev);

#define virtio_device_for_each_vq(vdev, vq) \
	list_for_each_entry(vq, &vdev->vqs, list)

/**
 * virtio_driver - operations for a virtio I/O driver
 * @driver: underlying device driver (populate name and owner).
 * @id_table: the ids serviced by this driver.
 * @feature_table: an array of feature numbers supported by this driver.
 * @feature_table_size: number of entries in the feature table array.
 * @feature_table_legacy: same as feature_table but when working in legacy mode.
 * @feature_table_size_legacy: number of entries in feature table legacy array.
 * @probe: the function to call when a device is found.  Returns 0 or -errno.
 * @scan: optional function to call after successful probe; intended
 *    for virtio-scsi to invoke a scan.
 * @remove: the function to call when a device is removed.
 * @config_changed: optional function to call when the device configuration
 *    changes; may be called in interrupt context.
 * @freeze: optional function to call during suspend/hibernation.
 * @restore: optional function to call on resume.

 *  * virtio_driver - virtio I/O 驱动程序的操作
 * @driver: 底层设备驱动程序 (填充名称和拥有者)。
 * @id_table: 此驱动程序支持的设备 ID 表。
 * @feature_table: 此驱动程序支持的特性编号数组。
 * @feature_table_size: 特性表数组中的条目数。
 * @feature_table_legacy: 与 feature_table 相同，但在传统模式下工作时使用。
 * @feature_table_size_legacy: 传统模式特性表数组中的条目数。
 * @probe: 当发现设备时调用的函数。返回 0 或 -errno。
 * @scan: 可选函数，在成功探测后调用；旨在
 *    用于 virtio-scsi 触发扫描。
 * @remove: 当设备移除时调用的函数。
 * @config_changed: 可选函数，当设备配置
 *    改变时调用；可能在中断上下文中调用。
 * @freeze: 可选函数，在挂起/休眠期间调用。
 * @restore: 可选函数，在恢复时调用。
 */
struct virtio_driver {
	/* 通用设备驱动结构体 */
	struct device_driver driver;
	/* 该驱动支持的设备ID表 通过这个列表，驱动可以快速识别和匹配支持的设备 */
	const struct virtio_device_id *id_table;
	/* 特性表：该驱动支持的virtio传输属性列表 */
	const unsigned int *feature_table;
	/* 特性表大小 */
	unsigned int feature_table_size;
	/* 传统模式下的特性表 */
	const unsigned int *feature_table_legacy;
	/* 传统模式下的特性表大小 */
	unsigned int feature_table_size_legacy;
	int (*validate)(struct virtio_device *dev);
	/* 驱动层面的重要函数，设备与驱动在总线层匹配成功后，会先调用bus层的probe函数
	然后调用该driver层的probe函数，完成驱动的初始化 */
	int (*probe)(struct virtio_device *dev);
	void (*scan)(struct virtio_device *dev);
	void (*remove)(struct virtio_device *dev);
	void (*config_changed)(struct virtio_device *dev);
#ifdef CONFIG_PM
	int (*freeze)(struct virtio_device *dev);
	int (*restore)(struct virtio_device *dev);
#endif
};

/* 根据传入的通用设备驱动结构体，获得对应的virtio驱动结构体 */
static inline struct virtio_driver *drv_to_virtio(struct device_driver *drv)
{
	return container_of(drv, struct virtio_driver, driver);
}

int register_virtio_driver(struct virtio_driver *drv);
void unregister_virtio_driver(struct virtio_driver *drv);

/* module_virtio_driver() - Helper macro for drivers that don't do
 * anything special in module init/exit.  This eliminates a lot of
 * boilerplate.  Each module may only use this macro once, and
 * calling it replaces module_init() and module_exit()
 */
#define module_virtio_driver(__virtio_driver) \
	module_driver(__virtio_driver, register_virtio_driver, \
			unregister_virtio_driver)
#endif /* _LINUX_VIRTIO_H */
