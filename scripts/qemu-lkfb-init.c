// SPDX-License-Identifier: GPL-2.0-only
#include <asm/socket.h>
#include <linux/errno.h>
#include <linux/uio.h>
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

enum { AF_NETLINK = 16, SOCK_DGRAM = 2, SCM_CREDENTIALS = 2 };
struct credentials {
    unsigned long len;
    int level, type, pid;
    unsigned uid, gid;
};
struct message {
    struct sockaddr_nl *name;
    int namelen;
    struct iovec *iov;
    unsigned long iovlen;
    struct credentials *control;
    unsigned long controllen;
    unsigned flags;
};
_Static_assert(sizeof(struct message) == 56 && sizeof(struct credentials) == 32, "ARM64 socket ABI");

static int fb_add(const char *buf, unsigned size)
{
    static const char prefix[] =
        "add@/devices/platform/simple-framebuffer/graphics/fb0\0ACTION=add\0"
        "DEVPATH=/devices/platform/simple-framebuffer/graphics/fb0\0SUBSYSTEM=graphics\0"
        "SYNTH_UUID=0\0MAJOR=29\0MINOR=0\0DEVNAME=fb0\0SEQNUM=";
    unsigned pos = sizeof(prefix) - 1;
    if (size < pos + 2 || size > pos + 21 || buf[size - 1] || buf[pos] == '0') return 0;
    for (unsigned i = 0; i < pos; i++)
        if (buf[i] != prefix[i]) return 0;
    __u64 seq = 0;
    for (; pos < size - 1; pos++) {
        unsigned digit = buf[pos] - '0';
        if (digit > 9 || seq > (~0ULL - digit) / 10) return 0;
        seq = seq * 10 + digit;
    }
    return seq != 0;
}

static void coldboot(void)
{
    struct sockaddr_nl addr = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    int sock = call(socket, AF_NETLINK, SOCK_DGRAM | O_NONBLOCK | O_CLOEXEC, NETLINK_KOBJECT_UEVENT, 0, 0);
    int enabled = 1;
    check(sock >= 0 && !call(setsockopt, sock, SOL_SOCKET, SO_PASSCRED, &enabled, sizeof(enabled)) &&
          !call(bind, sock, &addr, sizeof(addr), 0, 0), "uevent socket");
    int fd = open(CLASS "uevent", O_WRONLY);
    check(fd >= 0 && call(write, fd, "add\n", 4, 0, 0) == 4 && !close(fd), "replay add");
    char bytes[4096];
    struct __kernel_timespec wait = {0, 10000000};
    for (int i = 0; i < 64; ++i) {
        struct sockaddr_nl sender = {};
        struct credentials cred = {};
        struct iovec iov = {bytes, sizeof(bytes)};
        struct message msg = { .name = &sender, .namelen = sizeof(sender), .iov = &iov, .iovlen = 1,
                               .control = &cred, .controllen = sizeof(cred) };
        long n = call(recvmsg, sock, &msg, 0, 0, 0);
        if (n == -EAGAIN) {
            call(nanosleep, &wait, 0, 0, 0, 0);
            continue;
        }
        check(n > 0 && n < (long)sizeof(bytes) && !msg.flags, "netlink length");
        check(msg.namelen == sizeof(sender) && sender.nl_family == AF_NETLINK &&
              !sender.nl_pid && sender.nl_groups == 1, "netlink origin");
        check(msg.controllen == sizeof(cred) && cred.len == 28 && cred.level == SOL_SOCKET &&
              cred.type == SCM_CREDENTIALS && !cred.pid && !cred.uid && !cred.gid, "kernel credentials");
        check(fb_add(bytes, n), "unexpected uevent");
        check(!close(sock), "close netlink");
        absent();
        mark("coldboot add graphics fb0 29:0 delivered");
        return;
    }
    check(0, "missing uevent");
}

static void verify_fb(int fd)
{
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    struct statx st;
    unsigned mask = STATX_TYPE | STATX_MODE | STATX_UID | STATX_GID;
    check(!call(statx, fd, "", AT_EMPTY_PATH, mask, &st) && (st.stx_mask & mask) == mask &&
          st.stx_mode == (S_IFCHR | 0600) && !st.stx_uid && !st.stx_gid &&
          st.stx_rdev_major == 29 && !st.stx_rdev_minor, "framebuffer stat");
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
}

static void limits(int fd)
{
    unsigned char byte;
    check(map_fd(fd, 4096, PROT_READ, MAP_SHARED, FRAME) == -EINVAL &&
          map_fd(fd, 8192, PROT_READ, MAP_SHARED, FRAME - 4096) == -EINVAL &&
          !call(pread64, fd, &byte, 1, FRAME, 0) && call(pwrite64, fd, &byte, 1, FRAME, 0) == -ENOSPC,
          "first page after frame");
}

static __u32 bar(unsigned x, unsigned y)
{
    return 0xff000000U | ((x / 90 + 1) * 0x1b0701U) | (y & 255);
}

static void intact(volatile const __u32 *buf)
{
    for (unsigned y = 0; y < HEIGHT; y++)
        for (unsigned x = 0; x < PITCH / 4; x++)
            check(buf[y * (PITCH / 4) + x] == (x < 720 ? bar(x, y) : 0x5a5a5a5aU), "frame integrity");
}

static void check_single_frame(int fd, volatile const __u32 *buf)
{
    struct fb_var_screeninfo var;
    check(!call(ioctl, fd, FBIOGET_VSCREENINFO, &var, 0, 0), "get before resize");
    intact(buf);
    // simplefb can accept the ioctl while returning the original fixed mode.
    var.yres_virtual = HEIGHT * 2;
    var.activate = FB_ACTIVATE_NOW;
    check(!call(ioctl, fd, FBIOPUT_VSCREENINFO, &var, 0, 0) &&
          var.yres_virtual == HEIGHT && !var.yoffset, "fixed mode returned");
    var.yres_virtual = 0;
    check(!call(ioctl, fd, FBIOGET_VSCREENINFO, &var, 0, 0) &&
          var.yres_virtual == HEIGHT && !var.yoffset, "fixed mode retained");
    intact(buf);
    var.yoffset = HEIGHT;
    check(call(ioctl, fd, FBIOPAN_DISPLAY, &var, 0, 0) == -EINVAL, "no second frame");
    var.yres_virtual = 0;
    check(!call(ioctl, fd, FBIOGET_VSCREENINFO, &var, 0, 0) &&
          var.yres_virtual == HEIGHT && !var.yoffset, "unchanged after pan");
    intact(buf);
    verify_fb(fd);
    limits(fd);
    mark("double height clamped; pan rejected; frame intact");
}

static void rebuild(void)
{
    int dir = open("/dev", O_DIRECTORY | O_NOFOLLOW | O_RDONLY);
    check(dir >= 0 && !call(mkdirat, dir, "graphics", 0700, 0, 0), "private directory");
    int graphics = call(openat, dir, "graphics", O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC, 0, 0);
    check(graphics >= 0 && !call(mknodat, graphics, "fb0", S_IFCHR | 0600, 29U << 8, 0), "private node");
    int fd = call(openat, graphics, "fb0", O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0, 0);
    check(fd >= 0 && open("/dev/fb0", O_RDONLY) == -ENOENT, "private fb0");
    verify_fb(fd);
    limits(fd);
    long addr = map_fd(fd, FRAME, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    check(!map_failed(addr), "private mmap");
    volatile __u32 *buf = (volatile __u32 *)addr;
    for (unsigned y = 0; y < HEIGHT; y++) {
        volatile __u32 *row = buf + y * (PITCH / 4);
        check(row[629] == bar(629, y), "previous bar");
        for (unsigned x = 630; x < 720; x++) {
            check(row[x] == 0x5a5a5a5aU, "unwritten final bar");
            row[x] = bar(x, y);
        }
    }
    check_single_frame(fd, buf);
    check(!call(munmap, addr, FRAME, 0, 0, 0) && !close(fd), "private close");
    check(!call(unlinkat, graphics, "fb0", 0, 0, 0) && !close(graphics) &&
          !call(unlinkat, dir, "graphics", AT_REMOVEDIR, 0, 0) && !close(dir), "private cleanup");
    absent();
    static const char done[] = "<5>LKDEV: private graphics/fb0 0600 ioctl and final bar verified\n";
    check(call(write, logfd, done, sizeof(done) - 1, 0, 0) == sizeof(done) - 1, "private marker");
}

static void frame(void)
{
    int fd = open("/dev/fb0", O_RDWR | O_NOFOLLOW);
    check(fd >= 0 && open("/dev/fb1", O_RDONLY) == -ENOENT, "unique fb0");
    verify_fb(fd);
    mark("devtmpfs 0600 and sysfs 29:0 match single frame");
    long addr = map_fd(fd, FRAME, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    check(!map_failed(addr), "mmap");
    volatile __u32 *buf = (volatile __u32 *)addr;
    for (unsigned i = 0; i < FRAME / 4; i++)
        check(buf[i] == 0x5a5a5a5aU, "inherited bytes");
    mark("inherited bytes preserved");
    /* The final stripe must come from the rebuilt node for the QMP comparison to pass. */
    for (unsigned y = 0; y < HEIGHT; y++)
        for (unsigned x = 0; x < 630; x++)
            buf[y * (PITCH / 4) + x] = bar(x, y);
    check(!call(munmap, addr, FRAME, 0, 0, 0), "unmap");
    limits(fd);
    check(!close(fd), "close");
    mark("bars written and next page denied");
    check(!call(mount, 0, "/", 0, MS_REC | MS_PRIVATE, 0) && !call(umount2, "/dev", 2, 0, 0, 0),
          "detach devtmpfs");
    check(!call(mount, "tmpfs", "/dev", "tmpfs", MS_NOSUID | MS_NOEXEC, "mode=0755"), "fresh dev");
    absent();
    check(matches(CLASS "dev", "29:0\n", 5), "class after dev replacement");
    mark("fresh dev empty with sysfs still registered");
    coldboot();
    rebuild();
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
