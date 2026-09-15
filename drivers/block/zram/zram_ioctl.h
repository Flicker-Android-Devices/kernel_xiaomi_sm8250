/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef _ZRAM_IOCTL_H_
#define _ZRAM_IOCTL_H_

#if IS_ENABLED(CONFIG_COMPAT)
#include <linux/compat.h>
#endif

#if IS_ENABLED(CONFIG_ZRAM_ANDROID_IOCTL)
int zram_ioctl(struct block_device *bdev, fmode_t mode,
	       unsigned int cmd, unsigned long arg);
#else
static inline int zram_ioctl(struct block_device *bdev, fmode_t mode,
			     unsigned int cmd, unsigned long arg)
{
	return -ENOIOCTLCMD;
}
#endif

#if IS_ENABLED(CONFIG_COMPAT)
static inline int zram_compat_ioctl(struct block_device *bdev, fmode_t mode,
				    unsigned int cmd, unsigned long arg)
{
	return zram_ioctl(bdev, mode, cmd, (unsigned long)compat_ptr(arg));
}
#else
#define zram_compat_ioctl NULL
#endif

#endif /* _ZRAM_IOCTL_H_ */
