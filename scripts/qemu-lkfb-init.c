// SPDX-License-Identifier: GPL-2.0-only
#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/mman.h>
#include <linux/netlink.h>
#include <linux/stat.h>
#include "qemu-probe.h"

#define ROOT "/sys/firmware/devicetree/base/"
#define CLASS "/sys/class/graphics/fb0/"
#define PITCH 2944U
#define HEIGHT 1600U
#define FRAME (PITCH * HEIGHT)
#define open(path, flags) call(openat, AT_FDCWD, path, (flags) | O_CLOEXEC, 0, 0)
#define mark(s) call(write, logfd, "<5>LKTEST: " s "\n", sizeof("<5>LKTEST: " s "\n") - 1, 0, 0)
#define check(c, s) do { if (!(c)) { mark("failed " s); poweroff(); } } while (0)

static int logfd;

static int matches(const char *path, const char *expected, unsigned size)
{
    char bytes[80];
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    long n = call(read, fd, bytes, sizeof(bytes), 0, 0);
    if (close(fd) || n != size) return 0;
    for (unsigned i = 0; i < size; ++i)
        if (bytes[i] != expected[i]) return 0;
    return 1;
}

static void absent(void)
{
    check(open("/dev/fb0", O_RDONLY) == -ENOENT && open("/dev/graphics/fb0", O_RDONLY) == -ENOENT,
          "unexpected device node");
}

static int fb_add(const char *buf, unsigned size)
{
    static const char *const fields[] = {
        "add@/devices/platform/simple-framebuffer/graphics/fb0", "ACTION=add",
        "DEVPATH=/devices/platform/simple-framebuffer/graphics/fb0", "SUBSYSTEM=graphics",
        "MAJOR=29", "MINOR=0", "DEVNAME=fb0", "SYNTH_UUID=0",
    };
    unsigned bits = 0;
    for (unsigned pos = 0; pos < size;) {
        unsigned end = pos;
        while (end < size && buf[end]) ++end;
        if (end == size) return 0;
        for (unsigned i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i) {
            unsigned j = 0;
            while (j < end - pos && fields[i][j] && buf[pos + j] == fields[i][j]) ++j;
            if (j == end - pos && !fields[i][j]) bits |= 1U << i;
        }
        pos = end + 1;
    }
    return bits == 255;
}

static void coldboot(void)
{
    enum { AF_NETLINK = 16, SOCK_DGRAM = 2 };
    struct sockaddr_nl addr = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    int sock = call(socket, AF_NETLINK, SOCK_DGRAM | O_NONBLOCK | O_CLOEXEC, NETLINK_KOBJECT_UEVENT, 0, 0);
    check(sock >= 0 && !call(bind, sock, &addr, sizeof(addr), 0, 0), "uevent socket");
    int fd = open(CLASS "uevent", O_WRONLY);
    check(fd >= 0 && call(write, fd, "add\n", 4, 0, 0) == 4 && !close(fd), "replay add");
    char bytes[4096];
    struct __kernel_timespec wait = {0, 10000000};
    for (int i = 0; i < 64; ++i) {
        long n = call(read, sock, bytes, sizeof(bytes), 0, 0);
        if (n == -EAGAIN) {
            call(nanosleep, &wait, 0, 0, 0, 0);
            continue;
        }
        check(n > 0 && n < (long)sizeof(bytes), "netlink length");
        if (fb_add(bytes, n)) {
            check(!close(sock), "close netlink");
            absent();
            mark("coldboot add graphics fb0 29:0 delivered");
            return;
        }
    }
    check(0, "missing uevent");
}

static void frame(void)
{
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    struct statx st;
    unsigned char byte;
    int fd = open("/dev/fb0", O_RDWR | O_NOFOLLOW);
    check(fd >= 0 && open("/dev/fb1", O_RDONLY) == -ENOENT, "unique fb0");
    check(!call(statx, fd, "", AT_EMPTY_PATH, STATX_TYPE | STATX_MODE, &st) &&
          S_ISCHR(st.stx_mode) && (st.stx_mode & 0777) == 0600 && st.stx_rdev_major == 29 &&
          !st.stx_rdev_minor, "devtmpfs stat");
    check(matches(CLASS "dev", "29:0\n", 5) && matches(CLASS "name", "simple\n", 7), "sysfs");
    check(!call(ioctl, fd, FBIOGET_FSCREENINFO, &fix, 0, 0) &&
          !call(ioctl, fd, FBIOGET_VSCREENINFO, &var, 0, 0), "ioctl");
    check(fix.smem_start == 0x7ec50000U && fix.smem_len == FRAME && !fix.mmio_len &&
          fix.line_length == PITCH && fix.visual == FB_VISUAL_TRUECOLOR &&
          var.xres == 720 && var.yres == HEIGHT && var.xres_virtual == 720 && var.yres_virtual == HEIGHT &&
          !var.xoffset && !var.yoffset && var.bits_per_pixel == 32 && var.red.offset == 16 &&
          var.green.offset == 8 && !var.blue.offset && var.transp.offset == 24 &&
          var.red.length == 8 && var.green.length == 8 && var.blue.length == 8 && var.transp.length == 8,
          "pixel layout");
    mark("devtmpfs 0600 and sysfs 29:0 match single frame");
    long addr = map_fd(fd, FRAME, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    check(!map_failed(addr), "mmap");
    volatile __u32 *buf = (volatile __u32 *)addr;
    for (unsigned i = 0; i < FRAME / 4; i++)
        check(buf[i] == 0x5a5a5a5aU, "inherited bytes");
    mark("inherited bytes preserved");
    for (unsigned y = 0; y < HEIGHT; y++)
        for (unsigned x = 0; x < 720; x++)
            buf[y * (PITCH / 4) + x] = 0xff000000U | ((x / 90 + 1) * 0x1b0701U) | (y & 255);
    check(!call(munmap, addr, FRAME, 0, 0, 0), "unmap");
    check(map_fd(fd, 4096, PROT_READ, MAP_SHARED, FRAME) == -EINVAL &&
          map_fd(fd, 8192, PROT_READ, MAP_SHARED, FRAME - 4096) == -EINVAL &&
          !call(pread64, fd, &byte, 1, FRAME, 0) && call(pwrite64, fd, &byte, 1, FRAME, 0) == -ENOSPC,
          "first page after frame");
    check(!close(fd), "close");
    mark("bars written and next page denied");
    check(!call(mount, 0, "/", 0, MS_REC | MS_PRIVATE, 0) && !call(umount2, "/dev", 2, 0, 0, 0),
          "detach devtmpfs");
    check(!call(mount, "tmpfs", "/dev", "tmpfs", MS_NOSUID | MS_NOEXEC, "mode=0755"), "fresh dev");
    absent();
    check(matches(CLASS "dev", "29:0\n", 5), "class after dev replacement");
    mark("fresh dev empty with sysfs still registered");
    coldboot();
}

void _start(void)
{
    if (call(getpid, 0, 0, 0, 0, 0) != 1 ||
        call(mount, "sysfs", "/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, 0) ||
        call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0)) __builtin_trap();
    logfd = open("/dev/kmsg", O_WRONLY);
    check(matches(ROOT "t96-virt-only", "", 0) &&
          (matches(ROOT "compatible", "linux,dummy-virt\0xiaomi,dandelion", sizeof("linux,dummy-virt\0xiaomi,dandelion")) ||
           matches(ROOT "compatible", "linux,dummy-virt", sizeof("linux,dummy-virt"))) &&
          open(ROOT "chosen/atag,videolfb", O_RDONLY) == -ENOENT &&
          open(ROOT "reserved-memory/mblock-14-framebuffer/reg", O_RDONLY) == -ENOENT, "live tree");
    mark("embedded virt tree active");
    if (matches(ROOT "t96-expect-fb", "", 0)) {
        char fps[4];
        int f = open(ROOT "chosen/xiaomi,xinli-fps-x100", O_RDONLY);
        check(f >= 0 && call(read, f, fps, sizeof(fps), 0, 0) == 4 && !close(f) &&
              matches(ROOT "t96-rate", fps, 4), "LK rate");
        frame();
    } else {
        absent();
        check(open(CLASS "dev", O_RDONLY) == -ENOENT, "unexpected registration");
        mark("no framebuffer registered");
    }
    poweroff();
}
