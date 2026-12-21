// SPDX-License-Identifier: GPL-2.0
#include <drm/drm.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/errno.h>
#include <linux/mman.h>
#include <linux/stat.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>T87: " s "\n", sizeof("<5>T87: " s "\n") - 1, 0, 0)
#define require(ok, stage) do { if (!(ok)) { say("failed " stage); poweroff(); } } while (0)
#define open(path, flags) call(openat, AT_FDCWD, path, (flags) | O_CLOEXEC, 0, 0)
#define ioctl(d, n, p) call(ioctl, d, n, p, 0, 0)
#define drm(d, n, p) ioctl(d, DRM_IOCTL_##n, p)
#define unload() call(delete_module, "t87gem", O_NONBLOCK, 0, 0, 0)
#define BYTES (128U * 128U * 4U)

static int logfd;

static __u64 ino(int fd)
{
    struct statx s;
    require(!call(statx, fd, "", AT_EMPTY_PATH, STATX_INO, &s) && (s.stx_mask & STATX_INO), "statx");
    return s.stx_ino;
}

static int export_fd(int card, __u32 handle)
{
    struct drm_prime_handle p = {.handle = handle, .flags = DRM_CLOEXEC | DRM_RDWR};
    require(!drm(card, PRIME_HANDLE_TO_FD, &p) && p.fd >= 0 &&
            call(fcntl, p.fd, F_GETFD, 0, 0, 0) == FD_CLOEXEC, "export");
    return p.fd;
}

static void release(int card, __u32 handle)
{
    struct drm_gem_close c = {.handle = handle};
    require(!drm(card, GEM_CLOSE, &c), "release");
}

static void transfer(int from, int to, __u32 pattern)
{
    struct drm_mode_create_dumb dumb = {.width = 128, .height = 128, .bpp = 32};
    require(!drm(from, MODE_CREATE_DUMB, &dumb) && dumb.size == BYTES && dumb.pitch == 512, "dumb");
    struct drm_mode_map_dumb map = {.handle = dumb.handle};
    require(!drm(from, MODE_MAP_DUMB, &map), "map offset");
    long addr = map_fd(from, BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, map.offset);
    require(addr > 0, "dumb mmap");
    volatile __u32 *pixels = (volatile __u32 *)addr;
    for (unsigned i = 0; i < BYTES / 4; i++) pixels[i] = pattern ^ i;
    require(!call(munmap, addr, BYTES, 0, 0, 0), "dumb unmap");
    int fd = export_fd(from, dumb.handle);
    struct drm_prime_handle self = {.fd = fd}, imported = {.fd = fd}, again = {.fd = fd};
    require(!drm(from, PRIME_FD_TO_HANDLE, &self) && self.handle == dumb.handle, "self import");
    require(!drm(to, PRIME_FD_TO_HANDLE, &imported) && imported.handle, "peer import");
    require(!drm(to, PRIME_FD_TO_HANDLE, &again) && again.handle == imported.handle, "peer cache");
    __u64 id = ino(fd);
    require(!close(fd), "original fd");
    struct drm_mode_destroy_dumb drop = {.handle = dumb.handle};
    require(!drm(from, MODE_DESTROY_DUMB, &drop), "dumb destroy");
    fd = export_fd(to, imported.handle);
    require(id == ino(fd), "re-export identity");
    release(to, imported.handle);
    struct dma_buf_sync access = {.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ};
    addr = map_fd(fd, BYTES, PROT_READ, MAP_SHARED, 0);
    require(addr > 0 && !ioctl(fd, DMA_BUF_IOCTL_SYNC, &access), "prime mmap");
    pixels = (volatile __u32 *)addr;
    for (unsigned i = 0; i < BYTES / 4; i++) require(pixels[i] == (pattern ^ i), "pixels");
    access.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
    require(!ioctl(fd, DMA_BUF_IOCTL_SYNC, &access) && !call(munmap, addr, BYTES, 0, 0, 0) &&
            !close(fd), "prime close");
}

static int heap(int card, int uncached)
{
    int h = open(uncached ? "/dev/dma_heap/system-uncached" : "/dev/dma_heap/system", O_RDONLY);
    struct dma_heap_allocation_data alloc = {.len = BYTES, .fd_flags = O_CLOEXEC | O_RDWR};
    require(h >= 0 && !ioctl(h, DMA_HEAP_IOCTL_ALLOC, &alloc) && !close(h), "heap");
    __u64 id = ino(alloc.fd);
    struct drm_prime_handle imp = {.fd = alloc.fd};
    int rc = drm(card, PRIME_FD_TO_HANDLE, &imp);
    if (uncached && rc == -EINVAL) {
        require(!imp.handle && ino(alloc.fd) == id, "uncached failed import state");
    } else {
        require(!rc && imp.handle, "heap import");
        int fd = export_fd(card, imp.handle);
        require(ino(fd) == id && !close(fd), "heap re-export");
        release(card, imp.handle);
    }
    require(!close(alloc.fd), "heap close");
    return rc;
}

static int no_cards(void)
{
    return open("/dev/dri/card0", O_RDWR) == -ENOENT && open("/dev/dri/card1", O_RDWR) == -ENOENT;
}

void _start(void)
{
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = open("/dev/kmsg", O_WRONLY);
    require(call(getpid, 0, 0, 0, 0, 0) == 1 && !call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0), "init");
    char compat[64];
    int info = open("/sys/firmware/devicetree/base/compatible", O_RDONLY);
    require(info >= 0 && call(read, info, compat, sizeof(compat), 0, 0) == sizeof("linux,dummy-virt") &&
            !close(info), "compatibility");
    for (unsigned i = 0; i < sizeof("linux,dummy-virt"); i++)
        require(compat[i] == "linux,dummy-virt"[i], "machine");
    int tag = open("/sys/firmware/devicetree/base/t87-gem-fixture", O_RDONLY);
    require(tag == -ENOENT || (tag >= 0 && !close(tag)), "tag");
    int high = open("/sys/firmware/devicetree/base/t87-check-high-pages", O_RDONLY);
    int high_pages = high >= 0;
    require(high == -ENOENT || (high_pages && tag >= 0 && !close(high)), "high-page tag");
    for (int repeat = 0; repeat < 2; repeat++) {
        require(no_cards(), "pre-existing DRM device");
        int mod = open("/t87gem.ko", O_RDONLY);
        require(mod >= 0, "guest module");
        int rc = call(finit_module, mod, "", 0, 0, 0);
        require(!close(mod), "module fd");
        if (tag == -ENOENT) {
            require(rc == -ENODEV && no_cards(), "fixture guard");
            say("missing fixture refused");
            poweroff();
        }
        require(!rc, "module registration");
        int parent = open("/dev/dri/card0", O_RDWR), overlay = open("/dev/dri/card1", O_RDWR);
        require(parent >= 0 && overlay >= 0, "cards");
        require(unload() == -EWOULDBLOCK, "busy module");
        say("busy unload refused");
        transfer(parent, overlay, 0x1942a6c3u);
        transfer(overlay, parent, 0xb278e013u);
        say("two-way dumb mmap and re-export");
        heap(overlay, 0);
        say("cached imported");
        if (!heap(overlay, 1)) {
            say("uncached imported");
        } else if (high_pages) {
            /* Two cycles must fit the ten-message devkmsg burst. */
            heap(overlay, 0);
            transfer(parent, overlay, 0x5dc8e190u ^ repeat);
            transfer(overlay, parent, 0x7214bc36u ^ repeat);
            say("uncached bounce refused; cached retry imported; two-way dumb pixels verified");
        } else {
            say("uncached bounce refused");
        }
        require(!close(overlay) && !close(parent) && !unload() && no_cards(), "clean unload");
        say("unloaded and nodes gone");
    }
    poweroff();
}
