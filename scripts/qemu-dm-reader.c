// SPDX-License-Identifier: GPL-2.0
#include <linux/errno.h>
#include <linux/stat.h>
#include "qemu-probe.h"

#define say(s) call(write, 2, "<5>T72: " s "\n", sizeof("<5>T72: " s "\n") - 1, 0, 0)
#define open(path, flags) call(openat, AT_FDCWD, path, flags | O_NOFOLLOW, 0, 0)

static int contains(const char *path, const char *name)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    char data[32];
    long n = call(read, fd, data, sizeof(data), 0, 0);
    close(fd);
    if (n < 2 || data[n - 1] != '\n') return 0;
    for (long i = 0; i < n - 1; i++)
        if (!name[i] || data[i] != name[i]) return 0;
    return !name[n - 1];
}

static char *decimal(char *p, unsigned int n)
{
    if (n >= 10) p = decimal(p, n / 10);
    *p++ = '0' + n % 10;
    return p;
}

static int check(const char *path, const char *name)
{
    struct statx st;
    if (!contains(path, name) || open(path, O_RDWR) != -EROFS ||
        call(statx, AT_FDCWD, path, AT_SYMLINK_NOFOLLOW, STATX_TYPE, &st)) return 0;
    char sys[64] = "/sys/dev/block/";
    char *p = decimal(sys + sizeof("/sys/dev/block/") - 1, st.stx_dev_major);
    *p++ = ':';
    p = decimal(p, st.stx_dev_minor);
    for (const char *s = "/dm/name"; *s; s++) *p++ = *s;
    *p = 0;
    return contains(sys, name);
}

static int aliases(void)
{
    static const struct { const char *link, *target; } names[] = {
        {"md_udc", "vda13"}, {"cache", "vda40"}, {"protect1", "vda15"}, {"protect2", "vda16"},
        {"nvdata", "vda12"}, {"nvcfg", "vda11"}, {"persist", "vda18"}, {"userdata", "vda41"},
    };
    int dir = open("/dev/block/platform/bootdevice/by-name", O_RDONLY | O_DIRECTORY);
    if (dir < 0) return 0;
    int ok = 1;
    for (unsigned int i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        char target[32];
        long n = call(readlinkat, dir, names[i].link, target, sizeof(target), 0);
        if (n != 16) { ok = 0; continue; }
        for (int j = 0; j < 11; j++) if (target[j] != "/dev/block/"[j]) ok = 0;
        for (int j = 0; j < 5; j++) if (target[j + 11] != names[i].target[j]) ok = 0;
    }
    close(dir);
    return ok;
}

void _start(void)
{
    int inner = call(getpid, 0, 0, 0, 0, 0) == 1;
    int ok = check("/fixture", "system") && check("/vendor/fixture", "vendor") &&
             check("/product/fixture", "product") && check("/odm/fixture", "odm") &&
             check("/system_ext/fixture", "system_ext") &&
             check("/apex/com.android.runtime/fixture", "system");
    if (inner && !aliases()) {
        say("alias mismatch");
        ok = 0;
    } else if (inner) {
        say("aliases verified=8");
    }
    if (!ok) say("reader mismatch");
    else if (inner) say("reader pid1 five_ro=1 runtime=1 names=1");
    else say("reader chroot five_ro=1 runtime=1 names=1");
    call(exit_group, !ok, 0, 0, 0, 0);
    __builtin_unreachable();
}
