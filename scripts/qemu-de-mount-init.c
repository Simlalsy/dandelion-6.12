// SPDX-License-Identifier: GPL-2.0
#include <stddef.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/prctl.h>
#include <linux/stat.h>
#include "qemu-probe.h"

#define SYS "/sys/class/block/vda41/"
#define TARGET "/dev/block/vda41"
#define ALIAS "/dev/block/platform/bootdevice/by-name/userdata"
#define mark(s) call(write, 2, "<5>DE-MOUNT: " s "\n", sizeof("<5>DE-MOUNT: " s "\n") - 1, 0, 0)
#define require(c, label) do { if (!(c)) { mark("failed " label); finish(1); } } while (0)
#define open_ro(path) call(openat, AT_FDCWD, path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC, 0, 0)

static __attribute__((noreturn)) void finish(int status)
{
    call(exit_group, status, 0, 0, 0, 0);
    __builtin_unreachable();
}

static int same(const char *a, const char *b, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) if (a[i] != b[i]) return 0;
    return 1;
}

static long read_file(const char *path, char *bytes, unsigned len)
{
    int fd = open_ro(path);
    require(fd >= 0, "open");
    long n = call(read, fd, bytes, len, 0, 0);
    require(n >= 0 && n < len && !call(read, fd, bytes + n, 1, 0, 0) && !close(fd), "read");
    return n;
}

static unsigned number(const char *buf, long n, long *pos, char end, unsigned max)
{
    unsigned value = 0;
    long start = *pos;
    while (*pos < n && buf[*pos] != end) {
        unsigned next = buf[(*pos)++] - '0';
        require(next < 10 && value <= (max - next) / 10, "device number");
        value = value * 10 + next;
    }
    require(*pos > start && *pos < n && (*pos == start + 1 || buf[start] != '0'), "device delimiter");
    ++*pos;
    return value;
}

static void read_markers(void);

#ifdef QEMU_DE_HANDOFF
#define VOLD "/system/bin/vold"
#define OTHER "/system/bin/other/vold"

#ifdef QEMU_DE_FDS
static int redirect_stderr(void)
{
    struct statx st;
    long ret = call(statx, AT_FDCWD, "/redirect-stderr", AT_SYMLINK_NOFOLLOW, STATX_TYPE, &st);
    require(ret == -ENOENT || (!ret && (st.stx_mode & S_IFMT) == S_IFREG), "redirect fixture");
    return !ret;
}

static void check_fds(int redirected, int report)
{
    struct statx fd[3], device, count;
    const unsigned mask = STATX_TYPE | STATX_INO | STATX_MNT_ID;
    for (int i = 0; i < 3; ++i) {
        long flags = call(fcntl, i, F_GETFL, 0, 0, 0);
        require(flags >= 0 && (flags & O_ACCMODE) == (i ? O_WRONLY : O_RDWR) &&
                !call(fcntl, i, F_GETFD, 0, 0, 0), "stdio flags");
        require(!call(statx, i, "", AT_EMPTY_PATH, mask, &fd[i]) && (fd[i].stx_mask & mask) == mask &&
                (fd[i].stx_mode & S_IFMT) == S_IFCHR && fd[i].stx_mnt_id && fd[i].stx_ino &&
                fd[i].stx_rdev_major == (i ? 1u : 5u) &&
                fd[i].stx_rdev_minor == (!i ? 1u : i == 2 && redirected ? 3u : 11u), "stdio identity");
    }
    require(!call(statx, AT_FDCWD, "/proc/self/fd", 0, STATX_SIZE, &count) &&
            (count.stx_mask & STATX_SIZE) && count.stx_size == 3, "extra fd");
    require(!call(statx, AT_FDCWD, "/dev/kmsg", AT_SYMLINK_NOFOLLOW, mask, &device) &&
            (device.stx_mask & mask) == mask && (device.stx_mode & S_IFMT) == S_IFCHR &&
            device.stx_rdev_major == 1 && device.stx_rdev_minor == 11 &&
            device.stx_mnt_id && device.stx_mnt_id != fd[1].stx_mnt_id, "new kmsg");
    if (redirected) {
        require(!call(statx, AT_FDCWD, "/dev/null", AT_SYMLINK_NOFOLLOW, mask, &device) &&
                fd[2].stx_mnt_id == device.stx_mnt_id && fd[2].stx_ino == device.stx_ino, "stderr null");
    } else {
        require(fd[1].stx_mnt_id == fd[2].stx_mnt_id && fd[1].stx_ino == fd[2].stx_ino, "stderr kmsg");
    }
    if (!report) return;
    static char row[200] = "<5>FD-CHECK:";
    char *p = row + sizeof("<5>FD-CHECK:") - 1;
    const struct statx *nodes[] = {fd, fd + 1, fd + 2, &device};
    for (int i = 0; i < 4; ++i) {
        *p++ = ' ';
        p = decimal(p, nodes[i]->stx_mnt_id);
        *p++ = ':';
        p = decimal(p, nodes[i]->stx_ino);
    }
    *p++ = '\n';
    require(call(write, 2, row, p - row, 0, 0) == p - row, "fd report");
}
#endif

static void service_reader(void)
{
    char path[64];
    struct statx exe, file, data, parent;
    long n = call(readlinkat, AT_FDCWD, "/proc/self/exe", path, sizeof(path), 0);
    int other = n == sizeof(OTHER) - 1 && same(path, OTHER, n);
    require(call(getpid, 0, 0, 0, 0, 0) > 1 && call(getppid, 0, 0, 0, 0, 0) == 1 &&
            fixture_present("t76-super-fixture") && is_vold_reader(), "service identity");
    require((other || (n == sizeof(VOLD) - 1 && same(path, VOLD, n))) &&
            !call(statx, AT_FDCWD, "/proc/self/exe", 0, STATX_INO | STATX_MNT_ID, &exe) &&
            !call(statx, AT_FDCWD, other ? OTHER : VOLD, AT_SYMLINK_NOFOLLOW, STATX_INO | STATX_MNT_ID, &file) &&
            exe.stx_ino && exe.stx_ino == file.stx_ino && exe.stx_mnt_id && exe.stx_mnt_id == file.stx_mnt_id,
            "service executable");
    require(!call(statx, AT_FDCWD, "/data", AT_SYMLINK_NOFOLLOW, STATX_MNT_ID, &data) &&
            !call(statx, AT_FDCWD, "/proc/1/root/data", AT_SYMLINK_NOFOLLOW, STATX_MNT_ID, &parent) &&
            data.stx_mnt_id && data.stx_mnt_id == parent.stx_mnt_id, "service mount");
#ifdef QEMU_DE_FDS
    require(!other, "service path");
    check_fds(redirect_stderr(), 0);
#endif
    if (other) mark("service ppid=1 mount=same exe=other");
    else mark("service ppid=1 mount=same exe=expected");
    read_markers();
    finish(0);
}

static void run_service(void)
{
    struct statx st;
    long alt = call(statx, AT_FDCWD, OTHER, AT_SYMLINK_NOFOLLOW, STATX_TYPE, &st);
    require(!alt || alt == -ENOENT, "service selection");
    long child = call(clone, 17 /* SIGCHLD */, 0, 0, 0, 0);
    if (!child) {
#ifdef QEMU_DE_FDS
        if (redirect_stderr()) {
            int fd = call(openat, AT_FDCWD, "/dev/null", O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0, 0);
            require(fd > 2 && call(dup3, fd, 2, 0, 0, 0) == 2 && !close(fd), "redirect stderr");
        }
#endif
        const char *argv[] = {VOLD, 0};
        call(execve, alt ? VOLD : OTHER, argv, 0, 0, 0);
        finish(127);
    }
    require(child > 1, "service fork");
    int status;
    long ret;
    do {
        ret = call(wait4, child, &status, 0, 0, 0);
    } while (ret == -EINTR);
    require(ret == child && !status, "service wait");
    mark("service reaped status=0");
}

static void handoff_data(void)
#else
void _start(void)
#endif
{
    require(call(getpid, 0, 0, 0, 0, 0) == 1 && fixture_present("t76-super-fixture"), "fixture");
#ifndef QEMU_DE_HANDOFF
    if (!is_vold_reader()) require(!exec_vold_reader(), "reader exec");
#endif
    char buf[128];
    require(read_file(SYS "partition", buf, sizeof(buf)) == 3 && same(buf, "41\n", 3), "partition");
    require(read_file(SYS "ro", buf, sizeof(buf)) == 2 && same(buf, "1\n", 2), "read-only");
    require(call(readlinkat, AT_FDCWD, ALIAS, buf, sizeof(buf), 0) == sizeof(TARGET) - 1 &&
            same(buf, TARGET, sizeof(TARGET) - 1), "alias");
    require(open_ro(TARGET) == -ENOENT && call(openat, AT_FDCWD, ALIAS, O_RDONLY, 0, 0) == -ENOENT,
            "expected absent node");
    mark("alias unresolved before node");
    long pos = 0, n = read_file(SYS "dev", buf, sizeof(buf));
    unsigned major = number(buf, n, &pos, ':', 4095);
    unsigned minor = number(buf, n, &pos, '\n', 1048575);
    require(major && pos == n, "dev");
    unsigned dev = (major << 8) | (minor & 255) | ((minor & ~255u) << 12);
    require(!call(mknodat, AT_FDCWD, TARGET, S_IFBLK | 0600, dev, 0), "node");
    int fd = call(openat, AT_FDCWD, ALIAS, O_RDONLY | O_CLOEXEC, 0, 0);
    struct statx st;
    int ro = 0;
    __u64 bytes = 0;
    require(fd >= 0 && !call(statx, fd, "", AT_EMPTY_PATH, STATX_BASIC_STATS, &st) &&
            st.stx_mode == (S_IFBLK | 0600) && !st.stx_uid && !st.stx_gid &&
            st.stx_rdev_major == major && st.stx_rdev_minor == minor &&
            !call(ioctl, fd, BLKROGET, &ro, 0, 0) && ro == 1 &&
            !call(ioctl, fd, BLKGETSIZE64, &bytes, 0, 0) && !close(fd), "device identity");
    if (bytes != (128UL << 20)) {
        mark("rejected size");
        finish(0);
    }
#ifdef QEMU_DE_HANDOFF
    require(!call(statx, AT_FDCWD, "/data", AT_SYMLINK_NOFOLLOW, STATX_TYPE, &st) &&
            (st.stx_mode & S_IFMT) == S_IFDIR, "data directory");
#endif
    require(!call(mount, ALIAS, "/data", "f2fs", MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOEXEC,
                  "norecovery,inlinecrypt"), "mount");
    require(!call(statx, AT_FDCWD, "/data", AT_SYMLINK_NOFOLLOW, STATX_TYPE, &st) &&
            st.stx_dev_major == major && st.stx_dev_minor == minor, "mount identity");
    mark("matched read-only F2FS mount");
#ifdef QEMU_DE_HANDOFF
    run_service();
#else
    read_markers();
#endif
    require(!call(umount2, "/data", 0, 0, 0, 0), "unmount");
    mark("four markers checked and unmounted");
#ifndef QEMU_DE_HANDOFF
    finish(0);
#endif
}

static void read_markers(void)
{
    char buf[128];
    require(read_file("/data/misc/vold/user_keys/de/0/version", buf, sizeof(buf)) == 1 && buf[0] == 'X', "single");
    int empty = open_ro("/data/misc/vold/user_keys/de/23/version");
    require(empty >= 0 && !call(read, empty, buf, sizeof(buf), 0, 0) &&
            !call(lseek, empty, 0, SEEK_CUR, 0, 0) && !call(read, empty, buf, 1, 0, 0) &&
            !call(lseek, empty, 0, SEEK_CUR, 0, 0) && !close(empty), "empty offset");
    mark("two EOF reads at offset zero");
    require(read_file("/data/misc/vold/user_keys/de/41/version", buf, sizeof(buf)) == 1 && !buf[0], "sparse");
    require(read_file("/data/misc/vold/user_keys/de/007/version", buf, sizeof(buf)) == 3 && same(buf, "XYZ", 3), "multiple");
}
