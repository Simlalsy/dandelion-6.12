// SPDX-License-Identifier: GPL-2.0
#include <linux/errno.h>
#include <linux/fiemap.h>
#include <linux/fs.h>
#include <linux/mman.h>
#include <linux/prctl.h>
#include <linux/signal.h>
#include <linux/time.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>PLAIN: " s "\n", sizeof("<5>PLAIN: " s "\n") - 1, 0, 0)
#define require(ok, label) do { if (!(ok)) { say("failed: " label); poweroff(); } } while (0)
#define BASE "/data/misc/vold/user_keys"
#define DE BASE "/de"
#define ONE DE "/0/version"
#define EMPTY DE "/23/version"
#define HOLE DE "/41/version"
#define MULTI DE "/007/version"

static int logfd;

static void make_file(const char *path, const char *data, unsigned int size)
{
    int fd = call(openat, AT_FDCWD, path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600, 0);
    require(fd >= 0, "create");
    if (!data) require(!call(ftruncate, fd, size, 0, 0, 0), "sparse size");
    else require(call(write, fd, data, size, 0, 0) == size, "write");
    require(!call(fsync, fd, 0, 0, 0, 0) && !close(fd), "sync");
}

static int reader(const char *path)
{
    int fd = call(openat, AT_FDCWD, path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW, 0, 0);
    require(fd >= 0, "open");
    return fd;
}

static void populate(void)
{
    static const char *const dirs[] = {
        "/data/misc", "/data/misc/vold", BASE, DE, DE "/0", DE "/23", DE "/41", DE "/007",
        DE "/0/child", DE "/3x", BASE "/dex", BASE "/dex/0",
    };
    for (unsigned int i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
        require(!call(mkdirat, AT_FDCWD, dirs[i], 0700, 0, 0), "mkdir");
    make_file(ONE, "X", 1);
    make_file(EMPTY, "", 0);
    make_file(HOLE, 0, 1);
    make_file(MULTI, "XYZ", 3);
    make_file(DE "/0/version.bak", "X", 1);
    make_file(DE "/0/child/version", "X", 1);
    make_file(DE "/3x/version", "X", 1);
    make_file(BASE "/dex/0/version", "X", 1);
    int fd = reader(HOLE);
    struct fiemap map = {.fm_length = FIEMAP_MAX_OFFSET};
    require(!call(ioctl, fd, FS_IOC_FIEMAP, &map, 0, 0) && !map.fm_mapped_extents, "hole map");
    require(!close(fd), "hole close");
}

static void expect(int fd, unsigned int count, const char *expected, unsigned int size)
{
    char buf[8];
    require(count <= sizeof(buf) && call(read, fd, buf, count, 0, 0) == size, "read length");
    for (unsigned int i = 0; i < size; i++) require(buf[i] == expected[i], "read bytes");
}

static void check_file(const char *path, const char *expected, unsigned int size)
{
    int fd = reader(path);
    expect(fd, 8, expected, size);
    require(!close(fd), "close");
}

static void negative_cases(void)
{
    int fd = reader(ONE);
    int child = call(clone, SIGCHLD, 0, 0, 0, 0);
    require(child >= 0, "clone");
    if (!child) {
        // Open first so EACCES cannot masquerade as the effective-UID filter.
        if (call(setresuid, -1, 1000, -1, 0, 0) || call(geteuid, 0, 0, 0, 0, 0) != 1000 ||
            call(getuid, 0, 0, 0, 0, 0) != 0) call(exit, 2, 0, 0, 0, 0);
        char byte;
        long n = call(read, fd, &byte, 1, 0, 0);
        call(exit, n == 1 && byte == 'X' ? 0 : 3, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    int status;
    require(call(wait4, child, &status, 0, 0, 0) == child && !status && !close(fd), "effective uid");
    require(call(geteuid, 0, 0, 0, 0, 0) == 0, "root");
    check_file(BASE "/dex/0/version", "X", 1);
    check_file(DE "/3x/version", "X", 1);
    check_file(DE "/0/version.bak", "X", 1);
    check_file(DE "/0/child/version", "X", 1);
    fd = reader(MULTI);
    expect(fd, 0, "", 0);
    require(call(lseek, fd, 1, SEEK_SET, 0, 0) == 1, "seek");
    expect(fd, 8, "YZ", 2);
    require(!close(fd), "offset close");
    say("eight exclusions checked");
}

static void positive_cases(void)
{
    check_file(ONE, "X", 1);
    check_file(EMPTY, "", 0);
    check_file(HOLE, "\0", 1);
    check_file(MULTI, "XYZ", 3);
    int fd = reader(MULTI);
    expect(fd, 1, "X", 1);
    expect(fd, 8, "YZ", 2);
    require(!close(fd), "split close");
    fd = reader(ONE);
    long buf = map_fd(-1, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, 0);
    require(!map_failed(buf) && call(read, fd, buf, 1, 0, 0) == -EFAULT, "read fault");
    require(!call(munmap, buf, 4096, 0, 0, 0) && !close(fd), "fault cleanup");
    check_file(ONE, "X", 1);
    check_file(ONE, "X", 1);
    say("eight eligible reads");
    check_file(ONE, "X", 1);
    say("ninth read");
    check_file(ONE, "X", 1);
    check_file(MULTI, "XYZ", 3);
    say("post-limit reads");
}

static long uptime(void)
{
    struct __kernel_timespec now;
    require(!call(clock_gettime, CLOCK_BOOTTIME, &now, 0, 0, 0), "clock");
    return now.tv_sec;
}

void _start(void)
{
    int second = is_vold_reader();
    if (!second) call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0, 0);
    if (!second) require(!call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0), "sysfs");
    if (!fixture_present("de-read-fixture")) {
        say("fixture rejected");
        poweroff();
    }
    if (!second) {
        require(!call(mount, "/dev/vda", "/data", "f2fs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "noinline_data"), "mount");
        populate();
        require(!call(prctl, PR_SET_NAME, "vold-test", 0, 0, 0), "wrong name");
        check_file(ONE, "X", 1);
        require(!exec_vold_reader(), "reader exec");
    }
    negative_cases();
    require(uptime() < 30, "late start");
#ifdef EXPIRED
    // T97 samples coarse boottime. The guest never suspends, so coarse monotonic is a lower bound.
    struct __kernel_timespec deadline = {.tv_sec = 30, .tv_nsec = 50000000}, coarse;
    require(!call(clock_nanosleep, CLOCK_BOOTTIME, TIMER_ABSTIME, &deadline, 0, 0), "deadline");
    require(!call(clock_gettime, CLOCK_MONOTONIC_COARSE, &coarse, 0, 0, 0) &&
            coarse.tv_sec == 30 && uptime() == 30, "coarse deadline");
    say("expired window");
#else
    say("active window");
#endif
    positive_cases();
#ifndef EXPIRED
    require(uptime() < 30, "late finish");
#endif
    require(!call(umount2, "/data", 0, 0, 0, 0), "unmount");
    say("unmounted");
    poweroff();
}
