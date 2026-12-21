// SPDX-License-Identifier: GPL-2.0
#include <linux/errno.h>
#include <linux/signal.h>
#include <linux/time_types.h>
#include <linux/wait.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>TaskGroups: " s "\n", sizeof("<5>TaskGroups: " s "\n") - 1, 0, 0)
#define require(ok, reason) do { if (!(ok)) { say("failed: " reason); poweroff(); } } while (0)
#define mount(type, path, opts) call(mount, type, path, type, MS_NOSUID | MS_NODEV | MS_NOEXEC, opts)
#define count(a) (sizeof(a) / sizeof((a)[0]))

static int logfd, command[2], reply[2];
static long child;
static const struct {
    const char *name, *cpus;
    unsigned char mask;
} sets[] = {
    {"foreground", "0-7", 0xff}, {"foreground/boost", "0-7", 0xff},
    {"background", "0-3", 0x0f}, {"system-background", "4-7", 0xf0},
    {"restricted", "2-7", 0xfc}, {"top-app", "0-7", 0xff},
};

static int openat(int dir, const char *name, int flags)
{
    int fd = call(openat, dir, name, flags, 0, 0);
    require(fd >= 0, "openat");
    return fd;
}

static int group(int parent, const char *name)
{
    if (parent != AT_FDCWD)
        require(!call(mkdirat, parent, name, 0755, 0, 0), "mkdir");
    return openat(parent, name, O_RDONLY | O_DIRECTORY);
}

static void remove_group(int dir, const char *name)
{
    require(!call(unlinkat, dir, name, AT_REMOVEDIR, 0, 0), "rmdir");
}

static void put(int dir, const char *name, const char *value)
{
    int fd = openat(dir, name, O_WRONLY);
    long n = 0;
    while (value[n]) n++;
    require(call(write, fd, value, n, 0, 0) == n, "write");
    close(fd);
}

static void get(int dir, const char *name, char buf[128])
{
    int fd = openat(dir, name, O_RDONLY);
    long n = call(read, fd, buf, 128, 0, 0);
    close(fd);
    require(n >= 0 && n < 128, "read");
    if (n && buf[n - 1] == '\n') n--;
    buf[n] = 0;
}

static int matches(int dir, const char *name, const char *expected)
{
    char buf[128];
    get(dir, name, buf);
    int n = 0;
    while (buf[n] && buf[n] == expected[n]) n++;
    return buf[n] == expected[n];
}

static void set(int dir, const char *name, const char *value)
{
    put(dir, name, value);
    require(matches(dir, name, value), "readback");
}

static unsigned long usage(int dir)
{
    char buf[128];
    get(dir, "cpuacct.usage", buf);
    unsigned long value = 0;
    require(buf[0], "empty cpuacct");
    for (int i = 0; buf[i]; i++) {
        require(buf[i] >= '0' && buf[i] <= '9', "cpuacct format");
        value = value * 10 + buf[i] - '0';
    }
    return value;
}

static void migrate(int dir, const char *file)
{
    char pid[16], *s = pid + sizeof(pid) - 1;
    *s = 0;
    for (long n = child; n; n /= 10) *--s = '0' + n % 10;
    set(dir, file, s);
}

static int pause_ms(int ms)
{
    struct __kernel_timespec delay = {0, 1000000L * ms};
    return call(nanosleep, &delay, 0, 0, 0, 0);
}

static int receive(int fd, unsigned char *value)
{
    for (int i = 0; i < 3000; i++) {
        long n = call(read, fd, value, 1, 0, 0);
        if (n != -EAGAIN && n != -EINTR) return n == 1;
        pause_ms(1);
    }
    return 0;
}

static int worker(void)
{
    close(command[1]);
    close(reply[0]);
    unsigned char mask;
    while (receive(command[0], &mask)) {
        if (!mask) return 0;
        unsigned long allowed = 0;
        unsigned cpu;
        if (call(sched_getaffinity, 0, sizeof(allowed), &allowed, 0, 0) != sizeof(allowed) ||
            allowed != mask || call(getcpu, &cpu, 0, 0, 0, 0) || cpu >= 8 || !(mask & (1U << cpu)))
            return 2;
        if (call(write, reply[1], &mask, 1, 0, 0) != 1) return 3;
    }
    return 4;
}

static void send(unsigned char mask)
{
    require(call(write, command[1], &mask, 1, 0, 0) == 1, "child request");
}

static void confirm(unsigned char mask)
{
    unsigned char answer;
    require(receive(reply[0], &answer) && answer == mask, "child affinity or CPU");
}

static void events(int dir, const char *expected)
{
    for (int i = 0; i < 2000; i++) {
        if (matches(dir, "cgroup.events", expected)) return;
        pause_ms(1);
    }
    require(0, "v2 event timeout");
}

static void reap(void)
{
    int status;
    send(0);
    for (int i = 0; i < 2000; i++) {
        long pid = call(wait4, child, &status, WNOHANG, 0, 0);
        require(pid == 0 || (pid == child && !status), "wait4");
        if (pid == child) {
            close(command[1]);
            close(reply[0]);
            return;
        }
        pause_ms(1);
    }
    require(0, "wait timeout");
}

void _start(void)
{
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = openat(AT_FDCWD, "/dev/kmsg", O_WRONLY);
    require(!mount("cpuset", "/cpuset", 0), "cpuset");
    require(!mount("cgroup", "/memcg", "memory"), "memory");
    require(!mount("cgroup", "/acct", "cpuacct"), "cpuacct");
    require(!mount("cgroup2", "/v2", 0), "cgroup2");
    int cpus = group(AT_FDCWD, "/cpuset"), mem = group(AT_FDCWD, "/memcg");
    int acct = group(AT_FDCWD, "/acct"), v2 = group(AT_FDCWD, "/v2");
    require(matches(cpus, "cpus", "0-7") && matches(cpus, "mems", "0"), "eight CPUs");
    say("v1 root cpus=0-7 mems=0");
    int apps = group(mem, "apps"), system = group(mem, "system");
    set(mem, "memory.swappiness", "180");
    set(apps, "memory.swappiness", "180");
    set(system, "memory.swappiness", "180");
    say("swappiness=180 root apps system");

    int uid = group(acct, "uid"), leaf = group(v2, "worker");
    events(leaf, "populated 0\nfrozen 0");
    unsigned long before = usage(uid);
    require(!call(pipe2, command, O_NONBLOCK, 0, 0, 0) &&
            !call(pipe2, reply, O_NONBLOCK, 0, 0, 0), "pipes");
    child = call(clone, SIGCHLD, 0, 0, 0, 0);
    require(child >= 0, "clone");
    if (!child) {
        call(exit, worker(), 0, 0, 0, 0);
        __builtin_unreachable();
    }
    close(command[0]);
    close(reply[1]);
    migrate(uid, "cgroup.procs");
    migrate(apps, "cgroup.procs");
    migrate(leaf, "cgroup.procs");
    events(leaf, "populated 1\nfrozen 0");
    for (unsigned i = 0; i < count(sets); i++) {
        int g = group(cpus, sets[i].name);
        set(g, "mems", "0");
        set(g, "cpus", sets[i].cpus);
        migrate(g, "tasks");
        send(sets[i].mask);
        confirm(sets[i].mask);
        close(g);
    }
    // Keep the complete probe below the kernel's ten-message /dev/kmsg burst limit.
    say("cpus=0-7 foreground+boost/top-app, 0-3 background, 4-7 system-background, 2-7 restricted");
    say("child affinity + execution CPU verified");
    migrate(system, "cgroup.procs");
    require(matches(apps, "cgroup.procs", ""), "memory migration");
    set(leaf, "cgroup.freeze", "1");
    events(leaf, "populated 1\nfrozen 1");
    send(0xff);
    unsigned char answer;
    require(!pause_ms(50) && call(read, reply[0], &answer, 1, 0, 0) == -EAGAIN, "frozen reply");
    say("v2 frozen pending request silent 50ms");
    set(leaf, "cgroup.freeze", "0");
    events(leaf, "populated 1\nfrozen 0");
    confirm(0xff);
    say("v2 thawed reply received");
    reap();
    events(leaf, "populated 0\nfrozen 0");
    require(usage(uid) > before && matches(uid, "cgroup.procs", ""), "cpuacct after exit");
    say("child reaped cpuacct usage increased v2 empty");
    close(uid);
    close(apps);
    close(system);
    close(leaf);
    remove_group(v2, "worker");
    remove_group(acct, "uid");
    remove_group(mem, "apps");
    remove_group(mem, "system");
    for (unsigned i = count(sets); i; i--) remove_group(cpus, sets[i - 1].name);
    close(cpus);
    close(mem);
    close(acct);
    close(v2);
    require(!call(umount2, "/v2", 0, 0, 0, 0) && !call(umount2, "/acct", 0, 0, 0, 0) &&
            !call(umount2, "/memcg", 0, 0, 0, 0) && !call(umount2, "/cpuset", 0, 0, 0, 0), "unmount");
    say("groups removed hierarchies unmounted");
    poweroff();
}
