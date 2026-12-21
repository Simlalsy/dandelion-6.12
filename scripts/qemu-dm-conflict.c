// SPDX-License-Identifier: GPL-2.0
#include <linux/reboot.h>
#define _start storage_init
#include "user-storage-init.c"
#undef _start

static int named_status(int ctl, const char *name, struct dm_ioctl *io)
{
    dm_header(io, sizeof(*io), 0);
    for (size_t i = 0; name[i]; i++) io->name[i] = name[i];
    return ioctl(ctl, DM_DEV_STATUS, io);
}

static int conflict(void)
{
    int super = open_super();
    if (super < 0 || !probe(super) || !init_ok) return 0;
    int ctl = dm_control();
    if (ctl < 0) return 0;
    struct dm_ioctl io;
    dm_header(&io, sizeof(io), 0);
    __builtin_memcpy(io.name, "product", sizeof("product"));
    if (ioctl(ctl, DM_DEV_CREATE, &io) || !io.dev) return 0;
    __u64 existing = io.dev;
    t61_canonical_root(super);
    if (named_status(ctl, "system", &io) != -ENXIO || named_status(ctl, "vendor", &io) != -ENXIO ||
        named_status(ctl, "product", &io) || io.dev != existing || io.target_count ||
        (io.flags & (DM_ACTIVE_PRESENT_FLAG | DM_INACTIVE_PRESENT_FLAG))) return 0;
    dm_header(&io, sizeof(io), existing);
    int removed = ioctl(ctl, DM_DEV_REMOVE, &io);
    close(ctl);
    close(super);
    return !removed;
}

void _start(void)
{
    if (!call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0, 0) &&
        !call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0, 0) &&
        sysfs_token("/sys/firmware/devicetree/base/compatible", "linux,dummy-virt",
                    sizeof("linux,dummy-virt") - 1, 0)) {
        kmsg = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY, 0, 0, 0);
        if (!call(mount, "proc", "/proc", "proc", 0, 0, 0)) {
            int fd = call(openat, AT_FDCWD, "/proc/sys/kernel/printk_devkmsg", O_WRONLY, 0, 0, 0);
            if (fd >= 0) { call(write, fd, "on\n", 3, 0, 0, 0); close(fd); }
        }
        if (conflict()) { put("<5>T72: existing untouched; owned removed"); send(); }
    }
    call(reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_POWER_OFF, 0, 0, 0);
    __builtin_trap();
}
