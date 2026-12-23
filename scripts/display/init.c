// SPDX-License-Identifier: GPL-2.0-only
#include <linux/errno.h>
#include <linux/stat.h>
#include "qemu-probe.h"

#define DT "/sys/firmware/devicetree/base/"
#define open(path, mode) call(openat, AT_FDCWD, path, (mode) | O_CLOEXEC | O_NOFOLLOW, 0, 0)
#define mark(msg) call(write, logfd, "<5>T161Q: " msg "\n", sizeof("<5>T161Q: " msg "\n") - 1, 0, 0)
#define require(c, msg) do { if (!(c)) { mark("FAIL " msg); poweroff(); } } while (0)

static int exact(const char *path, const char *want, unsigned size)
{
    char data[64];
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    long n = call(read, fd, data, sizeof(data), 0, 0);
    if (close(fd) || n != size) return 0;
    for (unsigned i = 0; i < size; i++)
        if (data[i] != want[i]) return 0;
    return 1;
}

static int is_char(const char *path, unsigned major, unsigned minor)
{
    struct statx st;
    return !call(statx, AT_FDCWD, path, 0, STATX_TYPE, &st) && (st.stx_mask & STATX_TYPE) &&
           (st.stx_mode & S_IFMT) == S_IFCHR && st.stx_rdev_major == major && st.stx_rdev_minor == minor;
}

void _start(void)
{
    static const char virt[] = "linux,dummy-virt\0xiaomi,dandelion";
    if (call(getpid, 0, 0, 0, 0, 0) != 1 ||
        call(mount, "sysfs", "/sys", "sysfs", MS_NOSUID | MS_NOEXEC | MS_NODEV, 0) ||
        !exact(DT "t96-virt-only", "", 0) || !exact(DT "compatible", virt, sizeof(virt)) ||
        open(DT "chosen/atag,videolfb", O_RDONLY) != -ENOENT) __builtin_trap();
    if (call(mount, "devtmpfs", "/dev", "devtmpfs", MS_NOSUID | MS_NOEXEC, 0)) poweroff();
    int nullfd = call(openat, AT_FDCWD, "/dev/null", O_RDWR | O_NOFOLLOW, 0, 0);
    if (nullfd < 0 || !is_char("/dev/null", 1, 3)) poweroff();
    for (int i = 0; i < 3; i++)
        if (call(fcntl, i, F_GETFD, 0, 0, 0) == -EBADF && call(dup3, nullfd, i, 0, 0, 0) != i) poweroff();
    if (nullfd > 2) close(nullfd);
    int logfd = open("/dev/kmsg", O_WRONLY);
    if (logfd < 0) poweroff();
    require(!call(mount, "proc", "/proc", "proc", MS_NOSUID | MS_NOEXEC | MS_NODEV, 0), "proc");
    require(!call(mkdirat, AT_FDCWD, "/dev/socket", 0755, 0, 0), "socket directory");
    mark("PID1 t96-virt-only devtmpfs proc sysfs null=1:3 socket ready");
    int pixels = exact(DT "t96-expect-fb", "", 0);
    if (pixels) {
        require(is_char("/dev/fb0", 29, 0), "fb0 device");
        require(!call(mkdirat, AT_FDCWD, "/dev/graphics", 0755, 0, 0) &&
                !call(symlinkat, "/dev/fb0", AT_FDCWD, "/dev/graphics/fb0", 0, 0) &&
                is_char("/dev/graphics/fb0", 29, 0), "fb0 link");
        mark("fb0=29:0 exec /test64 pixels");
    } else {
        require(open(DT "t96-expect-fb", O_RDONLY) == -ENOENT &&
                open("/dev/fb0", O_RDONLY) == -ENOENT && open("/dev/graphics/fb0", O_RDONLY) == -ENOENT,
                "unexpected fb");
        mark("fb0 absent exec /test64 missing");
    }
    const char *args[] = {"/test64", pixels ? "pixels" : "missing", 0};
    const char *env[] = {0};
    call(execve, args[0], args, env, 0, 0);
    mark("FAIL execve /test64");
    poweroff();
}
