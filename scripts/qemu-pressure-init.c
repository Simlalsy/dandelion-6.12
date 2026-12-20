// SPDX-License-Identifier: GPL-2.0
#include <linux/errno.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>T66: " s "\n", sizeof("<5>T66: " s "\n") - 1, 0, 0)
#define open(path, flags) call(openat, AT_FDCWD, path, flags, 0, 0)
#define mount(type, path, options) call(mount, type, path, type, MS_NOSUID | MS_NODEV | MS_NOEXEC, options)

static int logfd;

static int readable(const char *name)
{
    int fd = open(name, O_RDONLY);
    if (fd < 0) return fd;
    char buf[128];
    long n = call(read, fd, buf, sizeof(buf), 0, 0);
    close(fd);
    return n > 0 ? 0 : -EIO;
}

static int psi_trigger(const char *spec, long len)
{
    int fd = open("/proc/pressure/memory", O_RDWR);
    if (fd < 0) return fd;
    int ok = call(write, fd, spec, len, 0, 0) == len &&
             call(write, fd, spec, len, 0, 0) == -EBUSY;
    close(fd);
    return ok ? 0 : -EIO;
}

static char *decimal(char *s, unsigned int n)
{
    if (n >= 10) s = decimal(s, n / 10);
    *s++ = '0' + n % 10;
    return s;
}

static int vmpressure(void)
{
    int notify = call(eventfd2, 0, 0, 0, 0, 0);
    int level = open("/memory/memory.pressure_level", O_RDONLY);
    int control = open("/memory/cgroup.event_control", O_WRONLY);
    int ok = 0;
    if (notify >= 0 && level >= 0 && control >= 0) {
        char args[40];
        char *s = decimal(args, notify);
        *s++ = ' ';
        s = decimal(s, level);
        for (const char *p = " medium"; *p; p++) *s++ = *p;
        ok = call(write, control, args, s - args, 0, 0) == s - args;
    }
    if (control >= 0) close(control);
    if (level >= 0) close(level);
    if (notify >= 0) close(notify);
    return ok;
}

void _start(void)
{
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = open("/dev/kmsg", O_WRONLY);
    if (mount("proc", "/proc", 0)) {
        say("proc failed");
        poweroff();
    }
    int rc = readable("/proc/pressure/memory");
    if (rc == -ENOENT) say("global=absent");
    else if (!rc && !psi_trigger("some 150000 1000000\n", sizeof("some 150000 1000000\n") - 1) &&
             !psi_trigger("full 100000 1000000\n", sizeof("full 100000 1000000\n") - 1))
        say("global=some+full duplicate=busy");
    else say("global failed");

    rc = mount("cpuset", "/cpuset", 0);
    if (rc == -ENODEV) say("cpuset=ENODEV");
    else if (!rc && !readable("/cpuset/cpus") && !readable("/cpuset/mems") &&
             !readable("/cpuset/tasks")) say("cpuset=cpus+mems+tasks");
    else say("cpuset failed");

    rc = mount("cgroup", "/memory", "memory");
    if (rc == -EINVAL) say("memory=EINVAL");
    else if (!rc && !readable("/memory/memory.usage_in_bytes") && vmpressure())
        say("memory=usage+eventfd");
    else say("memory failed");

    rc = mount("cgroup2", "/v2", 0);
    if (rc) say("v2 mount failed");
    else {
        rc = readable("/v2/memory.pressure");
        if (!rc) say("v2=readable");
        else if (rc == -ENOENT) say("v2=absent");
        else say("v2 read failed");
    }
    if (mount("cgroup", "/stune", "schedtune") == -EINVAL) say("schedtune=EINVAL");
    say("done");
    poweroff();
}
