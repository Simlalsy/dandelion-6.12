// SPDX-License-Identifier: GPL-2.0-only
#include <linux/errno.h>
#include "qemu-probe.h"

#define say(s) call(write, fd, "<5>T95: " s "\n", sizeof("<5>T95: " s "\n") - 1, 0, 0)
#define open(p) call(openat, AT_FDCWD, p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW, 0, 0)

static long load(const char *path)
{
    int file = open(path);
    if (file < 0) return file;
    long rc = call(finit_module, file, "", 0, 0, 0);
    if (close(file)) __builtin_trap();
    return rc;
}

void _start(void)
{
    if (call(getpid, 0, 0, 0, 0, 0) != 1 ||
        call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0) ||
        call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0)) __builtin_trap();
    int fd = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0, 0);
    int info = open("/sys/firmware/devicetree/base/compatible");
    static const char expected[] = "linux,dummy-virt";
    char buf[sizeof(expected)];
    if (fd < 0 || info < 0 || call(read, info, buf, sizeof(buf), 0, 0) != sizeof(buf) || close(info))
        __builtin_trap();
    for (unsigned i = 0; i < sizeof(buf); i++) if (buf[i] != expected[i]) __builtin_trap();
    int tag = open("/sys/firmware/devicetree/base/t95-panel-fixture");
    if (tag < 0 && tag != -ENOENT) __builtin_trap();
    if (tag >= 0) close(tag);
    if (load("/backlight.ko")) __builtin_trap();
    for (int round = 0; round < 2; round++) {
        if (load("/xinli.ko")) __builtin_trap();
        long rc = load("/t95test.ko");
        if (tag < 0 && rc == -ENODEV) {
            say("missing fixture refused");
            poweroff();
        }
        if (rc || call(delete_module, "t95test", O_NONBLOCK, 0, 0, 0) ||
            call(delete_module, "xinli", O_NONBLOCK, 0, 0, 0)) {
            say("module failure");
            poweroff();
        }
        say("panel and host unloaded");
    }
    if (call(delete_module, "backlight", O_NONBLOCK, 0, 0, 0)) __builtin_trap();
    say("backlight unloaded");
    poweroff();
}
