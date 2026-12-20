// SPDX-License-Identifier: GPL-2.0
#include <asm/unistd.h>
#include <linux/errno.h>
#include <linux/fcntl.h>
#include <linux/mount.h>
#include <linux/quota.h>
#include <linux/reboot.h>
#include <linux/time_types.h>

#define call(n, a, b, c, d, e) syscall5(__NR_##n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e))
#define close(fd) call(close, fd, 0, 0, 0, 0)
#define say(s) call(write, logfd, "<5>T65: " s "\n", sizeof("<5>T65: " s "\n") - 1, 0, 0)

static long syscall5(long nr, long a, long b, long c, long d, long e)
{
    register long x0 asm("x0") = a;
    register long x1 asm("x1") = b;
    register long x2 asm("x2") = c;
    register long x3 asm("x3") = d;
    register long x4 asm("x4") = e;
    register long x8 asm("x8") = nr;
    asm volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x8) : "memory", "cc");
    return x0;
}

static int logfd;

static int fixture_present(void)
{
    static const char expected[] = "t65-quota-fixture";
    struct __kernel_timespec wait = {0, 50000000};
    char buf[32];
    for (int i = 0; i < 60; i++) {
        int fd = call(openat, AT_FDCWD, "/sys/block/vda/serial", O_RDONLY, 0, 0);
        if (fd >= 0) {
            long n = call(read, fd, buf, sizeof(buf), 0, 0);
            close(fd);
            if (n != sizeof(expected) - 1 && !(n == sizeof(expected) && buf[n - 1] == '\n'))
                return 0;
            for (unsigned int j = 0; j < sizeof(expected) - 1; j++)
                if (buf[j] != expected[j]) return 0;
            return 1;
        }
        call(nanosleep, &wait, 0, 0, 0, 0);
    }
    return 0;
}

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
    if (call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0) || !fixture_present()) {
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
    call(reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_POWER_OFF, 0, 0);
    __builtin_trap();
}
