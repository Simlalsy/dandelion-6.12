// SPDX-License-Identifier: GPL-2.0
#ifdef __arm__
#include <linux/errno.h>
#include <asm/unistd_32.h>
#else
#include <asm/unistd.h>
#endif
#include <linux/fcntl.h>
#include <linux/mount.h>
#include <linux/prctl.h>
#include <linux/reboot.h>
#include <linux/time_types.h>

#define call(n, a, b, c, d, e) syscall5(__NR_##n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e))
#define close(fd) call(close, fd, 0, 0, 0, 0)

#ifdef __arm__
static inline long syscall6(long nr, long a, long b, long c, long d, long e, long f)
{
    register long r0 asm("r0") = a;
    register long r1 asm("r1") = b;
    register long r2 asm("r2") = c;
    register long r3 asm("r3") = d;
    register long r4 asm("r4") = e;
    register long r5 asm("r5") = f;
    register long r7 asm("r7") = nr;
    asm volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5), "r"(r7) : "memory", "cc");
    return r0;
}

#define syscall5(nr, a, b, c, d, e) syscall6(nr, a, b, c, d, e, 0)

static inline long map_fd(int fd, unsigned long len, int prot, int flags, unsigned long offset)
{
    if (offset & 4095) return -EINVAL;
    return syscall6(__NR_mmap2, 0, len, prot, flags, fd, offset >> 12);
}
#else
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

static inline long map_fd(int fd, unsigned long len, int prot, int flags, unsigned long offset)
{
    register long x0 asm("x0") = 0;
    register long x1 asm("x1") = len;
    register long x2 asm("x2") = prot;
    register long x3 asm("x3") = flags;
    register long x4 asm("x4") = fd;
    register long x5 asm("x5") = offset;
    register long x8 asm("x8") = __NR_mmap;
    asm volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory", "cc");
    return x0;
}

#endif

static inline int map_failed(long addr)
{
    return (unsigned long)addr >= (unsigned long)-4095;
}

static inline int fixture_present(const char *expected)
{
    struct __kernel_timespec wait = {0, 50000000};
    char buf[32];
    for (int i = 0; i < 60; i++) {
        int fd = call(openat, AT_FDCWD, "/sys/block/vda/serial", O_RDONLY, 0, 0);
        if (fd >= 0) {
            long n = call(read, fd, buf, sizeof(buf), 0, 0);
            close(fd);
            if (n <= 0 || n == sizeof(buf)) return 0;
            if (buf[n - 1] == '\n') n--;
            for (long j = 0; j < n; j++)
                if (!expected[j] || buf[j] != expected[j]) return 0;
            return !expected[n];
        }
        call(nanosleep, &wait, 0, 0, 0, 0);
    }
    return 0;
}

static inline int is_vold_reader(void)
{
    char name[16];
    if (call(prctl, PR_GET_NAME, name, 0, 0, 0)) return 0;
    for (unsigned i = 0; i < sizeof("vold"); i++)
        if (name[i] != "vold"[i]) return 0;
    return 1;
}

static inline long exec_vold_reader(void)
{
    const char *argv[] = {"/system/bin/vold", 0};
    return call(execve, argv[0], argv, 0, 0, 0);
}

static inline void poweroff(void)
{
    call(reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_POWER_OFF, 0, 0);
    __builtin_trap();
}
