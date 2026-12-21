// SPDX-License-Identifier: GPL-2.0
#include <linux/errno.h>
#include "qemu-probe.h"

#define say(s) call(write, fd, "<5>T94: " s "\n", sizeof("<5>T94: " s "\n") - 1, 0, 0)
#define open(p) call(openat, AT_FDCWD, p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW, 0, 0)

void _start(void)
{
    if (call(getpid, 0, 0, 0, 0, 0) != 1) __builtin_trap();
    if (call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0) ||
        call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0)) __builtin_trap();
    int fd = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC, 0, 0);
    int machine = open("/sys/firmware/devicetree/base/compatible");
    char buf[64];
    if (machine < 0 || call(read, machine, buf, sizeof(buf), 0, 0) != sizeof("linux,dummy-virt") ||
        close(machine)) __builtin_trap();
    for (unsigned i = 0; i < sizeof("linux,dummy-virt"); i++)
        if (buf[i] != "linux,dummy-virt"[i]) __builtin_trap();
    int tag = open("/sys/firmware/devicetree/base/t94-pgtable-fixture");
    if (tag >= 0) close(tag);
    for (int i = 0; i < 2; i++) {
        int mod = open("/t94pt.ko");
        if (mod < 0) break;
        long rc = call(finit_module, mod, "", 0, 0, 0);
        close(mod);
        if (tag == -ENOENT && rc == -ENODEV) {
            say("missing fixture refused");
            poweroff();
        }
        if (tag < 0 || rc || call(delete_module, "t94pt", O_NONBLOCK, 0, 0, 0)) break;
        say("unloaded");
        if (i == 1) poweroff();
    }
    say("guest failure");
    poweroff();
}
