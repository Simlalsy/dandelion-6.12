// SPDX-License-Identifier: GPL-2.0-only
#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/mman.h>
#include "qemu-probe.h"

#define logmsg(s) call(write, logfd, "<5>SFB: " s "\n", sizeof("<5>SFB: " s "\n") - 1, 0, 0)
#define check(ok, where) do { if (!(ok)) { logmsg("failed " where); poweroff(); } } while (0)
#define open(path, flags) call(openat, AT_FDCWD, path, (flags) | O_CLOEXEC, 0, 0)
#define ROOT "/sys/firmware/devicetree/base/"
#define FB ROOT "chosen/framebuffer@5e000000/"
#define RES ROOT "reserved-memory/test-fb@5e000000/"
#define BASE 0x5e000000U
#define RESERVED 0xfb0000U
#define PITCH 2944U
#define WIDTH 720U
#define HEIGHT 1600U
#define FRAME (PITCH * HEIGHT)
#define PAGE 4096U

static int logfd;
static __u32 row[PITCH / 4];

static void property(const char *path, const void *expected, unsigned size)
{
    unsigned char data[64];
    int fd = open(path, O_RDONLY);
    check(fd >= 0 && call(read, fd, data, sizeof(data), 0, 0) == size && !close(fd), "fixture property");
    for (unsigned i = 0; i < size; ++i)
        check(data[i] == ((const unsigned char *)expected)[i], "fixture value");
}

static void load(const char *path)
{
    int fd = open(path, O_RDONLY);
    check(fd >= 0 && !call(finit_module, fd, "", 0, 0, 0) && !close(fd), "module load");
}

static int field(struct fb_bitfield value, unsigned offset)
{
    return value.length == 8 && value.offset == offset && !value.msb_right;
}

static void pixels(int fd)
{
    long addr = map_fd(fd, FRAME, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    check(addr > 0, "frame mmap");
    for (unsigned y = 0; y < HEIGHT; y++) {
        volatile __u32 *line = (volatile __u32 *)(addr + y * PITCH);
        __u32 padding[16];
        for (unsigned i = 0; i < 16; i++) padding[i] = 0xa5000000U ^ (y << 8) ^ i;
        check(call(pwrite64, fd, padding, sizeof(padding), y * PITCH + WIDTH * 4, 0) == sizeof(padding),
              "write row padding");
        for (unsigned x = 0; x < WIDTH; x++) line[x] = 0xff000000U | (y << 10) | x;
        check(call(pread64, fd, row, PITCH, y * PITCH, 0) == PITCH, "read row");
        for (unsigned x = 0; x < WIDTH; x++)
            check(row[x] == (0xff000000U | (y << 10) | x), "visible pixel");
        for (unsigned i = 0; i < 16; i++)
            check(line[WIDTH + i] == padding[i] && row[WIDTH + i] == padding[i], "row padding");
    }
    check(!call(munmap, addr, FRAME, 0, 0, 0), "frame unmap");
    logmsg("mmap and pread rows=1600 visible=720 padding=64");
}

static void limits(int fd, unsigned bytes)
{
    long extra = map_fd(fd, PAGE, PROT_READ, MAP_SHARED, FRAME);
    if (bytes == FRAME) {
        check(extra == -EINVAL, "frame end mmap");
        logmsg("frame boundary enforced");
    } else {
        check(extra > 0 && !call(munmap, extra, PAGE, 0, 0, 0), "full reserve mapping");
        logmsg("extra page mappable within larger reg");
    }
    check(map_fd(fd, PAGE * 2, PROT_READ, MAP_SHARED, bytes - PAGE) == -EINVAL &&
          map_fd(fd, PAGE, PROT_READ, MAP_SHARED, bytes) == -EINVAL, "resource mmap");
    check(call(pread64, fd, row, 8, bytes - 4, 0) == 4 && !call(pread64, fd, row, 4, bytes, 0), "EOF");
    check(call(pwrite64, fd, row, 4, bytes, 0) == -ENOSPC &&
          call(pwrite64, fd, row, 4, bytes + 4, 0) == -EFBIG, "resource write");
    logmsg("resource boundary enforced");
}

void _start(void)
{
    if (call(getpid, 0, 0, 0, 0, 0) != 1 || call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0) ||
        call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0)) __builtin_trap();
    logfd = open("/dev/kmsg", O_WRONLY);
    property(ROOT "compatible", "linux,dummy-virt", sizeof("linux,dummy-virt"));
    property(ROOT "qemu-simplefb-fixture", 0, 0);
    property(RES "no-map", 0, 0);
    __u64 ranges[2] = {__builtin_bswap64(BASE), __builtin_bswap64(RESERVED)};
    property(RES "reg", ranges, sizeof(ranges));
    property(FB "compatible", "simple-framebuffer", sizeof("simple-framebuffer"));
    property(FB "format", "a8r8g8b8", sizeof("a8r8g8b8"));
    __u64 reg[3];
    int f = open(FB "reg", O_RDONLY);
    check(f >= 0 && call(read, f, reg, sizeof(reg), 0, 0) == 16 && !close(f) && reg[0] == ranges[0] &&
          (reg[1] == ranges[1] || reg[1] == __builtin_bswap64(FRAME)), "framebuffer reg");
    check(open("/dev/fb0", O_RDONLY) == -ENOENT, "existing fb0");
    load("/fb_io_fops.ko");
    load("/cfbfillrect.ko");
    load("/cfbcopyarea.ko");
    load("/cfbimgblt.ko");
    load("/simplefb.ko");
    int fd = open("/dev/fb0", O_RDWR);
    check(fd >= 0 && open("/dev/fb1", O_RDONLY) == -ENOENT, "fb0 registration");
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    check(!call(ioctl, fd, FBIOGET_FSCREENINFO, &fix, 0, 0) &&
          !call(ioctl, fd, FBIOGET_VSCREENINFO, &var, 0, 0), "fb ioctl");
    for (unsigned i = 0; i < sizeof("simple"); i++) check(fix.id[i] == "simple"[i], "driver");
    check(fix.smem_start == BASE && fix.smem_len == __builtin_bswap64(reg[1]) && !fix.mmio_len &&
          fix.line_length == PITCH && fix.type == FB_TYPE_PACKED_PIXELS &&
          fix.visual == FB_VISUAL_TRUECOLOR, "fix");
    check(var.xres == WIDTH && var.xres_virtual == WIDTH && var.yres == HEIGHT &&
          var.yres_virtual == HEIGHT && !var.xoffset && !var.yoffset && var.bits_per_pixel == 32 &&
          field(var.red, 16) && field(var.green, 8) && field(var.blue, 0) && field(var.transp, 24), "var");
    logmsg("fb0 a8r8g8b8 720x1600 stride=2944");
    pixels(fd);
    limits(fd, fix.smem_len);
    check(!close(fd) && !call(delete_module, "simplefb", O_NONBLOCK, 0, 0, 0) &&
          open("/dev/fb0", O_RDONLY) == -ENOENT, "unregister");
    logmsg("closed and unregistered");
    poweroff();
}
