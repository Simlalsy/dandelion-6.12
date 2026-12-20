// SPDX-License-Identifier: GPL-2.0
#include <asm/unistd.h>
#include <linux/fcntl.h>
#include <linux/mount.h>
#include <linux/reboot.h>

#define call(n, a, b, c, d, e) syscall5(__NR_##n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e))
#define close(fd) call(close, fd, 0, 0, 0, 0)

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

static void poweroff(void)
{
    call(reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_POWER_OFF, 0, 0);
    __builtin_trap();
}
