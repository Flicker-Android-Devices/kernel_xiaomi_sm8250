// SPDX-License-Identifier: GPL-2.0-only

static bool ksu_is_untrusted_app_uid(void)
{
	uid_t uid = current_uid().val;
	uid_t appid = uid % PER_USER_RANGE;

	if ((appid < FIRST_APPLICATION_UID || appid > LAST_APPLICATION_UID) &&
	    appid < 90000)
		return false;

	return !ksu_is_allow_uid(uid) && !is_manager();
}

static bool ksu_contains_icase(const char *haystack, int haylen,
			       const char *needle)
{
	int nlen = strlen(needle);
	int i;

	if (haylen < nlen)
		return false;

	for (i = 0; i <= haylen - nlen; i++) {
		if (strncasecmp(haystack + i, needle, nlen) == 0)
			return true;
	}

	return false;
}

static const char * const ksu_hidden_overlay_dirs[] = {
	"/product/overlay",
	"/vendor/overlay",
	"/system/overlay",
	"/system_ext/overlay",
	"/system/product/overlay",
	"/system/vendor/overlay",
	"/system/system_ext/overlay",
	"/system/framework",
	"/product/framework",
	"/system_ext/framework",
	"/system/product/framework",
	"/system/system_ext/framework",
};

static const char * const ksu_hidden_vintf_dirs[] = {
	"/vendor/etc/vintf/manifest",
	"/system/vendor/etc/vintf/manifest",
	"/odm/etc/vintf/manifest",
	"/vendor/odm/etc/vintf/manifest",
	"/system/etc/vintf/manifest",
	"/system_ext/etc/vintf/manifest",
	"/system/system_ext/etc/vintf/manifest",
	"/product/etc/vintf/manifest",
	"/system/product/etc/vintf/manifest",
	"/vendor/etc/vintf",
	"/system/vendor/etc/vintf",
	"/odm/etc/vintf",
	"/vendor/odm/etc/vintf",
	"/system/etc/vintf",
	"/system_ext/etc/vintf",
	"/system/system_ext/etc/vintf",
	"/product/etc/vintf",
	"/system/product/etc/vintf",
};

static bool ksu_match_path(const char *path, const char * const *table,
			   size_t count)
{
	size_t i;

	for (i = 0; i < count; i++) {
		if (!strcmp(path, table[i]))
			return true;
	}

	return false;
}

bool ksu_should_hide_dirent(const char *name, int namlen)
{
	if (!name || namlen <= 0)
		return false;

	return ksu_contains_icase(name, namlen, "lineage") ||
	       ksu_contains_icase(name, namlen, "protonaosp");
}

bool ksu_should_hide_dir(struct file *file)
{
	struct dentry *dentry;
	const char *dname;
	char buf[128];
	char *path;
	bool is_overlay_fw;
	bool is_vintf;

	if (!file)
		return false;

	dentry = file->f_path.dentry;
	if (!dentry)
		return false;

	dname = dentry->d_name.name;
	if (!dname)
		return false;

	is_overlay_fw = !strcmp(dname, "overlay") ||
			!strcmp(dname, "framework");
	is_vintf = !strcmp(dname, "manifest") || !strcmp(dname, "vintf");
	if (!is_overlay_fw && !is_vintf)
		return false;

	if (!ksu_is_untrusted_app_uid())
		return false;

	path = d_path(&file->f_path, buf, sizeof(buf));
	if (IS_ERR(path))
		return false;

	if (is_overlay_fw && ksu_match_path(path, ksu_hidden_overlay_dirs,
					    ARRAY_SIZE(ksu_hidden_overlay_dirs)))
		return true;

	if (is_vintf && ksu_match_path(path, ksu_hidden_vintf_dirs,
				       ARRAY_SIZE(ksu_hidden_vintf_dirs)))
		return true;

	return false;
}

bool ksu_should_hide_vintf_path(const struct path *path)
{
	struct dentry *dentry;
	struct dentry *parent;
	struct path parent_path;
	const char *dname;
	const char *pname;
	char buf[128];
	char *resolved;
	bool match;

	if (unlikely(!path || !path->dentry))
		return false;

	dentry = path->dentry;
	dname = dentry->d_name.name;
	if (likely(!dname || !ksu_should_hide_dirent(dname, strnlen(dname, NAME_MAX))))
		return false;

	parent = dget_parent(dentry);
	pname = parent->d_name.name;
	if (!pname || (strcmp(pname, "manifest") != 0 &&
		       strcmp(pname, "vintf") != 0)) {
		dput(parent);
		return false;
	}

	if (!ksu_is_untrusted_app_uid()) {
		dput(parent);
		return false;
	}

	parent_path.mnt = path->mnt;
	parent_path.dentry = parent;
	resolved = d_path(&parent_path, buf, sizeof(buf));
	match = !IS_ERR(resolved) &&
		ksu_match_path(resolved, ksu_hidden_vintf_dirs,
			       ARRAY_SIZE(ksu_hidden_vintf_dirs));
	dput(parent);

	return match;
}

static const char * const ksu_hidden_proc_prefixes[] = {
	"/system/",
	"/system_ext/",
	"/product/",
	"/vendor/",
	"/odm/",
	"/data/resource-cache/",
};

static bool ksu_is_hidden_proc_target(const char *path)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(ksu_hidden_proc_prefixes); i++) {
		const char *prefix = ksu_hidden_proc_prefixes[i];

		if (!strncmp(path, prefix, strlen(prefix)))
			return true;
	}

	return false;
}

bool ksu_should_spoof_proc_path(const struct path *path)
{
	struct dentry *dentry;
	const char *dname;
	char buf[256];
	char *resolved;

	if (unlikely(!path || !path->dentry))
		return false;

	dentry = path->dentry;
	dname = dentry->d_name.name;
	if (likely(!dname || !ksu_should_hide_dirent(dname, strnlen(dname, NAME_MAX))))
		return false;

	if (!ksu_is_untrusted_app_uid())
		return false;

	resolved = d_path(path, buf, sizeof(buf));
	return !IS_ERR(resolved) && ksu_is_hidden_proc_target(resolved);
}

#define KSU_SPOOF_PROC_TARGET "/system/framework/framework-res.apk"

static dev_t ksu_spoof_dev;
static unsigned long ksu_spoof_ino;
static atomic_t ksu_spoof_cached = ATOMIC_INIT(0);
static DEFINE_SPINLOCK(ksu_spoof_lock);

static void ksu_cache_spoof_target(const struct path *spoof)
{
	struct inode *inode;
	unsigned long flags;

	if (atomic_read(&ksu_spoof_cached) == 1)
		return;

	inode = d_inode(spoof->dentry);
	if (!inode || !inode->i_sb)
		return;

	spin_lock_irqsave(&ksu_spoof_lock, flags);
	if (atomic_read(&ksu_spoof_cached) != 1) {
		ksu_spoof_dev = inode->i_sb->s_dev;
		ksu_spoof_ino = inode->i_ino;
		smp_wmb();
		atomic_set(&ksu_spoof_cached, 1);
	}
	spin_unlock_irqrestore(&ksu_spoof_lock, flags);
}

void ksu_prepare_spoof_proc_target(void)
{
	struct path spoof;

	if (likely(atomic_read(&ksu_spoof_cached) == 1))
		return;

	if (!ksu_is_untrusted_app_uid())
		return;

	if (!kern_path(KSU_SPOOF_PROC_TARGET, LOOKUP_FOLLOW, &spoof)) {
		ksu_cache_spoof_target(&spoof);
		path_put(&spoof);
	}
}

bool ksu_get_spoof_proc_vma(const struct path *path, dev_t *dev,
			    unsigned long *ino)
{
	if (!ksu_should_spoof_proc_path(path))
		return false;

	if (atomic_read(&ksu_spoof_cached) == 1) {
		smp_rmb();
		*dev = ksu_spoof_dev;
		*ino = ksu_spoof_ino;
	}

	return true;
}

void ksu_spoof_proc_path(struct path *path)
{
	struct path spoof;

	if (!ksu_should_spoof_proc_path(path))
		return;

	if (!kern_path(KSU_SPOOF_PROC_TARGET, LOOKUP_FOLLOW, &spoof)) {
		ksu_cache_spoof_target(&spoof);
		path_put(path);
		*path = spoof;
	}
}

int ksu_handle_openat(const struct filename *filename)
{
	const char *name;

	if (likely(!filename || IS_ERR(filename)))
		return 0;

	name = filename->name;
	if (likely(!name))
		return 0;

	if (!ksu_is_untrusted_app_uid())
		return 0;

	if (!strcmp(name, "/vendor/etc/selinux/vendor_sepolicy.cil") ||
	    !strcmp(name, "/system/vendor/etc/selinux/vendor_sepolicy.cil") ||
	    !strcmp(name, "/system_ext/etc/selinux/system_ext_sepolicy.cil") ||
	    !strcmp(name, "/system/system_ext/etc/selinux/system_ext_sepolicy.cil") ||
	    !strcmp(name, "/vendor/etc/selinux/vendor_file_contexts") ||
	    !strcmp(name, "/system/vendor/etc/selinux/vendor_file_contexts"))
		return -EACCES;

	return 0;
}
