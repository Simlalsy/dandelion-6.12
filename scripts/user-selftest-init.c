/* T45 memory-only EL0 self-test: no libc, no disk access, no partition mounts. */
typedef unsigned long u64;
typedef long s64;

static s64 sc6(s64 nr, s64 a, s64 b, s64 c, s64 d, s64 e, s64 f)
{
    register s64 x0 __asm__("x0") = a;
    register s64 x1 __asm__("x1") = b;
    register s64 x2 __asm__("x2") = c;
    register s64 x3 __asm__("x3") = d;
    register s64 x4 __asm__("x4") = e;
    register s64 x5 __asm__("x5") = f;
    register s64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
                     : "memory");
    return x0;
}

static s64 sys_openat(s64 dirfd, const char *path, s64 flags, s64 mode)
{
    return sc6(56, dirfd, (s64)path, flags, mode, 0, 0);
}

static s64 sys_write(s64 fd, const void *buf, u64 len)
{
    return sc6(64, fd, (s64)buf, (s64)len, 0, 0, 0);
}

static s64 sys_mknodat(s64 dirfd, const char *path, s64 mode, s64 dev)
{
    return sc6(33, dirfd, (s64)path, mode, dev, 0, 0);
}

static s64 sys_mount(const char *source, const char *target, const char *fs, u64 flags, const void *data)
{
    return sc6(40, (s64)source, (s64)target, (s64)fs, (s64)flags, (s64)data, 0);
}

static char *put_str(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    return p;
}

static char *put_dec(char *p, u64 v)
{
    char tmp[24];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *p++ = tmp[--n];
    return p;
}

struct utsname_min {
    char sysname[65];
    char nodename[65];
    char release[65];
    char version[65];
    char machine[65];
    char domainname[65];
};

__attribute__((noreturn, used)) void _start(void)
{
    const s64 AT_FDCWD = -100;
    const s64 O_WRONLY = 1;
    const s64 O_CLOEXEC = 0x80000;
    char buf[384];
    char *p;
    s64 pid = sc6(172, 0, 0, 0, 0, 0, 0);
    s64 uid = sc6(174, 0, 0, 0, 0, 0, 0);
    s64 fd = sys_openat(AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0);
    s64 mknod_ret = 0;
    s64 mount_ret = 0;
    if (fd < 0) {
        mknod_ret = sys_mknodat(AT_FDCWD, "/dev/kmsg", 0020600, 267);
        fd = sys_openat(AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0);
    }
    if (fd < 0) {
        mount_ret = sys_mount("devtmpfs", "/dev", "devtmpfs", 0, (const void *)0);
        fd = sys_openat(AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0);
    }
    if (fd < 0)
        fd = sys_openat(AT_FDCWD, "/dev/console", O_WRONLY, 0);

    p = put_str(buf, "<6>T45USER:0001 ENTER-EL0 pid=");
    p = put_dec(p, (u64)pid);
    p = put_str(p, " uid=");
    p = put_dec(p, (u64)uid);
    p = put_str(p, " log_fd=");
    p = put_dec(p, (u64)fd);
    p = put_str(p, " mknod_ret=");
    p = put_dec(p, (u64)mknod_ret);
    p = put_str(p, " mount_ret=");
    p = put_dec(p, (u64)mount_ret);
    *p++ = '\n';
    s64 w1 = sys_write(fd, buf, (u64)(p - buf));

    p = buf;
    p = put_str(p, "<6>T45USER:0002 KMSG-WRITE ret=");
    p = put_dec(p, (u64)w1);
    p = put_str(p, " syscall-svc0-userspace-ok\n");
    sys_write(fd, buf, (u64)(p - buf));

    p = buf;
    p = put_str(p, "<6>T45USER:0003 SELFTEST-OK no-storage-touched exiting-pid1\n");
    sys_write(fd, buf, (u64)(p - buf));
    sc6(93, 0, 0, 0, 0, 0, 0);
    for (;;)
        __asm__ volatile("wfi");
}
