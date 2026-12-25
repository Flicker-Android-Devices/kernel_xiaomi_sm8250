// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 \xx
 *
 * This file is a downstream extension and NOT affiliated, endorsed by,
 * or maintained by the official KernelSU developers.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 */

#ifndef __KSU_H_GETPRIORITY_FILTER
#define __KSU_H_GETPRIORITY_FILTER

#define __AARCH64_getpriority 141
#define __ARMEABI_getpriority 96

static __always_inline bool ksu_getpriority_should_hide(int which, int who)
{
	if (likely(which != PRIO_USER))
		return false;

	if (unlikely(!ksu_is_seccomp_enabled()))
		return false;

	uid_t cuid = ksu_get_uid_t(current_cred()->uid);
	if (unlikely(cuid < 10000))
		return false;

	if (who <= 0 || (uid_t)who == cuid)
		return false;

	u32 app_id = (u32)who % 100000U;
	if (app_id < 10000 || app_id >= 20000)
		return false;

	if (ksu_is_allow_uid_for_current(cuid))
		return false;

	return true;
}

#ifdef CONFIG_ARM64
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0)
extern long __arm64_sys_getpriority(const struct pt_regs *regs);
static syscall_fn_t aarch64_getpriority __read_mostly = nullptr;
asmlinkage long hook_aarch64_getpriority(const struct pt_regs *regs)
{
	int which = (int)regs->regs[0];
	int who = (int)regs->regs[1];

	if (unlikely(ksu_getpriority_should_hide(which, who)))
		return -ESRCH;

	return __arm64_sys_getpriority(regs);
}

#ifdef CONFIG_COMPAT
static syscall_fn_t armeabi_getpriority __read_mostly = nullptr;
asmlinkage long hook_armeabi_getpriority(const struct pt_regs *regs)
{
	int which = (int)regs->regs[0];
	int who = (int)regs->regs[1];

	if (unlikely(ksu_getpriority_should_hide(which, who)))
		return -ESRCH;

	return __arm64_sys_getpriority(regs);
}
#endif /* CONFIG_COMPAT */
#else /* < 4.19 */
static void *aarch64_getpriority __read_mostly = nullptr;
asmlinkage long hook_aarch64_getpriority(int which, int who)
{
	if (unlikely(ksu_getpriority_should_hide(which, who)))
		return -ESRCH;

	return sys_getpriority(which, who);
}

#ifdef CONFIG_COMPAT
static void *armeabi_getpriority __read_mostly = nullptr;
asmlinkage long hook_armeabi_getpriority(int which, int who)
{
	if (unlikely(ksu_getpriority_should_hide(which, who)))
		return -ESRCH;

	return sys_getpriority(which, who);
}
#endif /* CONFIG_COMPAT */
#endif /* < 4.19 */

#elif defined(CONFIG_ARM)
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 19, 0)
static syscall_fn_t armeabi_getpriority __read_mostly = nullptr;
asmlinkage long hook_armeabi_getpriority(const struct pt_regs *regs)
{
	int which = (int)PT_REGS_PARM1(regs);
	int who = (int)PT_REGS_PARM2(regs);

	if (unlikely(ksu_getpriority_should_hide(which, who)))
		return -ESRCH;

	return sys_getpriority(regs);
}
#else /* < 4.19 */
static void *armeabi_getpriority __read_mostly = nullptr;
asmlinkage long hook_armeabi_getpriority(int which, int who)
{
	if (unlikely(ksu_getpriority_should_hide(which, who)))
		return -ESRCH;

	return sys_getpriority(which, who);
}
#endif /* < 4.19 */
#endif /* CONFIG_ARM64 / CONFIG_ARM */

static inline void ksu_getpriority_init(void)
{
#ifdef CONFIG_ARM64
	replace_syscall((void *)&aarch64_getpriority, __AARCH64_getpriority, (void *)hook_aarch64_getpriority, native_sct);
#ifdef CONFIG_COMPAT
	replace_syscall((void *)&armeabi_getpriority, __ARMEABI_getpriority, (void *)hook_armeabi_getpriority, compat_sct);
#endif
#elif defined(CONFIG_ARM)
	replace_syscall((void *)&armeabi_getpriority, __ARMEABI_getpriority, (void *)hook_armeabi_getpriority, native_sct);
#endif
}

#endif // __KSU_H_GETPRIORITY_FILTER
