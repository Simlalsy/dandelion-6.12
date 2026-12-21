// SPDX-License-Identifier: GPL-2.0
#include <linux/errno.h>
#include <linux/quota.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>T65: " s "\n", sizeof("<5>T65: " s "\n") - 1, 0, 0)

static int logfd;

static long quota(int fd, unsigned int cmd, unsigned int type, void *data)
{
    return call(quotactl_fd, fd, QCMD(cmd, type), 0, data, 0);
}

static int check_accounting(int fd)
{
    struct if_dqblk before[2], after;
    __u32 user = 0, group = 0;
    long u = quota(fd, Q_GETFMT, USRQUOTA, &user);
    long g = quota(fd, Q_GETFMT, GRPQUOTA, &group);
    int active = !u && !g && user == QFMT_VFS_V1 && group == QFMT_VFS_V1;
    if (active) {
        say("user=4 group=4");
        for (int type = USRQUOTA; type <= GRPQUOTA; type++)
            if (quota(fd, Q_GETQUOTA, type, &before[type])) return 0;
    } else if (u == -ESRCH && g == -ESRCH) {
        say("user=-3 group=-3");
    } else {
        say("unexpected quota formats");
        return 0;
    }

    int file = call(openat, fd, "sample", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600, 0);
    if (file < 0) return 0;
    close(file);
    if (active) {
        for (int type = USRQUOTA; type <= GRPQUOTA; type++) {
            if (quota(fd, Q_GETQUOTA, type, &after) || !(after.dqb_valid & QIF_INODES) ||
                after.dqb_curinodes != before[type].dqb_curinodes + 1) return 0;
        }
        say("accounted user=+1 group=+1");
    }
    return !call(unlinkat, fd, "sample", 0, 0, 0);
}

void _start(void)
{
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY, 0, 0);
    if (call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0) || !fixture_present("t65-quota-fixture")) {
        say("fixture rejected");
    } else if (call(mount, "/dev/vda", "/mnt", "f2fs", MS_NOSUID | MS_NODEV | MS_NOEXEC, 0)) {
        say("mount failed");
    } else {
        int fd = call(openat, AT_FDCWD, "/mnt", O_DIRECTORY | O_RDONLY, 0, 0);
        int ok = fd >= 0 && check_accounting(fd);
        if (fd >= 0) close(fd);
        long rc = call(umount2, "/mnt", 0, 0, 0, 0);
        if (ok && !rc) say("unmounted");
        else say("check failed");
    }
    poweroff();
}
