// SPDX-License-Identifier: GPL-2.0-only
#include <drm/drm_fourcc.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/errno.h>
#include <linux/mman.h>
#include <linux/poll.h>
#include <linux/stat.h>
#include <linux/sync_file.h>
#include "qemu-probe.h"

#define ROOT "/sys/firmware/devicetree/base/"
#define WIDTH 720U
#define HEIGHT 1600U
#define open(path, flags) call(openat, AT_FDCWD, path, (flags) | O_NOFOLLOW | O_CLOEXEC, 0, 0)
#define mark(s) call(write, logfd, "<5>LKTEST: " s "\n", sizeof("<5>LKTEST: " s "\n") - 1, 0, 0)
#define check(ok, s) do { if (!(ok)) { mark("failed " s); poweroff(); } } while (0)
#define drm(op, arg) call(ioctl, card, DRM_IOCTL_##op, &(arg), 0, 0)
#define ptr(p) ((__u64)(unsigned long)(p))

static int logfd, card, tty;

static int same(const char *a, const char *b, unsigned n)
{
    for (unsigned i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static int matches(const char *path, const char *expected, unsigned size)
{
    char bytes[80];
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    long n = call(read, fd, bytes, sizeof(bytes), 0, 0);
    return !close(fd) && n == size && same(bytes, expected, size);
}

static void checkpoint(char expected)
{
    char byte;
    do {
        check(call(read, tty, &byte, 1, 0, 0) == 1, "sync input");
    } while (byte == '\n' || byte == '\r');
    check(byte == expected, "capture order");
}

static __u32 make_frame(__u32 tint)
{
    struct drm_mode_create_dumb b = { .height = HEIGHT, .width = WIDTH, .bpp = 32 };
    check(!drm(MODE_CREATE_DUMB, b) && b.handle && b.pitch == WIDTH * 4 && b.size == b.pitch * HEIGHT,
          "SHMEM geometry");
    struct drm_mode_map_dumb m = { .handle = b.handle };
    check(!drm(MODE_MAP_DUMB, m), "map offset");
    long addr = map_fd(card, b.size, PROT_READ | PROT_WRITE, MAP_SHARED, m.offset);
    check(!map_failed(addr), "SHMEM mmap");
    volatile __u32 *pixels = (volatile __u32 *)addr;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x)
            pixels[y * WIDTH + x] = (((x / 90 + 1) * 0x1b0701U) | (y & 255)) ^ tint;
    check(!call(munmap, addr, b.size, 0, 0, 0), "SHMEM munmap");
    struct drm_mode_fb_cmd2 fb = { .width = WIDTH, .height = HEIGHT, .pixel_format = DRM_FORMAT_XRGB8888 };
    fb.handles[0] = b.handle;
    fb.pitches[0] = b.pitch;
    check(!drm(MODE_ADDFB2, fb) && fb.fb_id, "XR24 framebuffer");
    return fb.fb_id;
}

static __u32 make_external_frame(void)
{
    int heap = open("/dev/dma_heap/system", O_RDONLY);
    struct dma_heap_allocation_data alloc = { .len = WIDTH * HEIGHT * 4, .fd_flags = O_RDWR | O_CLOEXEC };
    check(heap >= 0 && !call(ioctl, heap, DMA_HEAP_IOCTL_ALLOC, &alloc, 0, 0) && !close(heap),
          "system heap allocation");
    int fd = alloc.fd;
    check(call(fcntl, fd, F_GETFD, 0, 0, 0) == FD_CLOEXEC &&
          call(lseek, fd, 0, 2, 0, 0) == WIDTH * HEIGHT * 4 && !call(lseek, fd, 0, 0, 0, 0),
          "external size and flags");
    long addr = map_fd(fd, alloc.len, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    struct dma_buf_sync sync = { .flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE };
    check(!map_failed(addr) && !call(ioctl, fd, DMA_BUF_IOCTL_SYNC, &sync, 0, 0), "external CPU start");
    volatile __u32 *pixels = (volatile __u32 *)addr;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x)
            pixels[y * WIDTH + x] = 0x5a000000U | (((x / 90 + 1) * 0x110319U) ^ (y << 8));
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE;
    check(!call(ioctl, fd, DMA_BUF_IOCTL_SYNC, &sync, 0, 0) && !call(munmap, addr, alloc.len, 0, 0, 0),
          "external CPU end");

    struct drm_prime_handle imp = { .fd = fd };
    check(!drm(PRIME_FD_TO_HANDLE, imp) && imp.handle && !close(fd), "external PRIME import");
    struct drm_mode_fb_cmd2 fb = {
        .width = WIDTH, .height = HEIGHT, .pixel_format = DRM_FORMAT_ABGR8888,
        .handles = { imp.handle }, .pitches = { WIDTH * 4 },
        .flags = DRM_MODE_FB_MODIFIERS, .modifier = { DRM_FORMAT_MOD_LINEAR }
    };
    check(drm(MODE_ADDFB2, fb) == -EINVAL && !fb.fb_id, "AB24 rejection");
    fb.pixel_format = DRM_FORMAT_XRGB8888;
    check(!drm(MODE_ADDFB2, fb) && fb.fb_id, "linear XR24 import");
    struct drm_gem_close release = { .handle = imp.handle };
    check(!drm(GEM_CLOSE, release), "imported GEM close");
    return fb.fb_id;
}

static void properties(__u32 object, __u32 type, const char *const *names, __u32 *ids, unsigned count)
{
    __u32 props[48];
    __u64 values[48];
    struct drm_mode_obj_get_properties list = {
        .obj_id = object, .obj_type = type, .count_props = 48,
        .props_ptr = ptr(props), .prop_values_ptr = ptr(values)
    };
    check(!drm(MODE_OBJ_GETPROPERTIES, list) && list.count_props <= 48, "property list");
    for (unsigned i = 0; i < list.count_props; ++i) {
        struct drm_mode_get_property p = { .prop_id = props[i] };
        check(!drm(MODE_GETPROPERTY, p), "property info");
        for (unsigned j = 0; j < count; ++j) {
            unsigned k = 0;
            while (k < sizeof(p.name) && names[j][k] && p.name[k] == names[j][k]) ++k;
            if (k < sizeof(p.name) && !names[j][k] && !p.name[k]) ids[j] = props[i];
        }
    }
    for (unsigned j = 0; j < count; ++j) check(ids[j], "missing atomic property");
}

static void verify_active(__u32 crtc, __u32 plane, __u32 fb)
{
    struct drm_mode_get_plane p = { .plane_id = plane };
    struct drm_mode_crtc c = { .crtc_id = crtc };
    check(!drm(MODE_GETPLANE, p) && p.crtc_id == crtc && p.fb_id == fb, "active primary");
    check(!drm(MODE_GETCRTC, c) && c.mode_valid && c.fb_id == fb && !c.x && !c.y &&
          c.mode.hdisplay == WIDTH && c.mode.vdisplay == HEIGHT, "active CRTC");
}

static void wait_fence(int fd)
{
    struct pollfd poll = { .fd = fd, .events = POLLIN };
    struct __kernel_timespec timeout = { 4, 0 };
    struct sync_fence_info detail;
    struct sync_file_info info = { .num_fences = 1, .sync_fence_info = ptr(&detail) };
    check(fd >= 0 && call(fcntl, fd, F_GETFD, 0, 0, 0) == FD_CLOEXEC, "out fence fd");
    check(call(ppoll, &poll, 1, &timeout, 0, 0) == 1 && poll.revents == POLLIN, "out fence poll");
    check(!call(ioctl, fd, SYNC_IOC_FILE_INFO, &info, 0, 0) && info.num_fences == 1 &&
          info.status == 1 && detail.status == 1 && detail.timestamp_ns, "signaled sync file");
}

static void prime_frames(__u32 *objects, __u32 a, __u32 b)
{
    static const char *const names[] = {"OUT_FENCE_PTR", "FB_ID", "IN_FENCE_FD"};
    __u32 ids[3] = {}, counts[] = {1, 2};
    properties(objects[1], DRM_MODE_OBJECT_CRTC, names, ids, 1);
    properties(objects[2], DRM_MODE_OBJECT_PLANE, names + 1, ids + 1, 2);
    int out = -1;
    __u64 values[] = {ptr(&out), a, (__u64)-1};
    struct drm_mode_atomic req = {
        .count_objs = 2, .objs_ptr = ptr(objects + 1), .count_props_ptr = ptr(counts),
        .props_ptr = ptr(ids), .prop_values_ptr = ptr(values)
    };
    check(!drm(MODE_ATOMIC, req), "fenced flip A");
    wait_fence(out);
    verify_active(objects[1], objects[2], a);
    mark("frame-a-again");
    checkpoint('3');

    __u32 external = make_external_frame();
    check(external != a && external != b, "distinct external framebuffer");
    int previous = out;
    values[1] = external;
    values[2] = card;
    req.flags = DRM_MODE_ATOMIC_TEST_ONLY;
    out = -2;
    check(drm(MODE_ATOMIC, req) == -EINVAL && out == -1, "non-fence fd rejection");
    values[2] = previous;
    out = -2;
    check(!drm(MODE_ATOMIC, req) && out == -1, "external test-only fence");
    verify_active(objects[1], objects[2], a);
    mark("prime-test-only");
    checkpoint('4');

    req.flags = DRM_MODE_ATOMIC_NONBLOCK;
    check(!drm(MODE_ATOMIC, req) && out != previous, "external atomic commit");
    wait_fence(out);
    check(!close(previous), "close A fence");
    verify_active(objects[1], objects[2], external);
    mark("frame-prime");
    checkpoint('5');

    previous = out;
    values[1] = a;
    values[2] = previous;
    out = -1;
    check(!drm(MODE_ATOMIC, req) && out != previous, "restore A");
    wait_fence(out);
    check(!close(previous) && !close(out) && !drm(MODE_RMFB, external), "external release");
    verify_active(objects[1], objects[2], a);
    mark("frame-restored");
    checkpoint('6');
}

static void submit(void)
{
    char name[32];
    struct drm_version v = { .name = name, .name_len = sizeof(name) };
    check(!drm(VERSION, v) && v.name_len == 9 && same(name, "simpledrm", 9), "driver name");
    struct drm_set_client_cap cap = { .capability = DRM_CLIENT_CAP_ATOMIC, .value = 1 };
    check(!drm(SET_CLIENT_CAP, cap), "atomic capability");
    __u32 objects[3] = {};
    struct drm_mode_card_res res = {
        .connector_id_ptr = ptr(&objects[0]), .count_connectors = 1,
        .crtc_id_ptr = ptr(&objects[1]), .count_crtcs = 1
    };
    check(!drm(MODE_GETRESOURCES, res) && res.count_connectors == 1 && res.count_crtcs == 1 &&
          res.count_encoders == 1 && !res.count_fbs && objects[0] && objects[1], "KMS topology");
    struct drm_mode_get_plane_res planes = { .plane_id_ptr = ptr(&objects[2]), .count_planes = 1 };
    check(!drm(MODE_GETPLANERESOURCES, planes) && planes.count_planes == 1 && objects[2], "one plane");
    struct drm_mode_get_connector connector = { .connector_id = objects[0] };
    check(!drm(MODE_GETCONNECTOR, connector) && connector.connector_type == DRM_MODE_CONNECTOR_Unknown &&
          connector.connection == 1 && connector.count_modes == 1, "connected fixed output");
    struct drm_mode_modeinfo mode;
    connector.modes_ptr = ptr(&mode);
    connector.count_props = 0;
    connector.count_encoders = 0;
    check(!drm(MODE_GETCONNECTOR, connector) && connector.count_modes == 1 &&
          mode.hdisplay == WIDTH && mode.vdisplay == HEIGHT && mode.vrefresh == 60, "fixed mode");
    struct drm_mode_create_blob blob = { .data = ptr(&mode), .length = sizeof(mode) };
    check(!drm(MODE_CREATEPROPBLOB, blob) && blob.blob_id, "mode blob");
    static const char *const names[] = {"CRTC_ID", "MODE_ID", "ACTIVE", "FB_ID", "CRTC_ID",
        "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H"};
    static __u32 ids[13];
    __u32 counts[] = {1, 2, 10};
    properties(objects[0], DRM_MODE_OBJECT_CONNECTOR, names, ids, counts[0]);
    properties(objects[1], DRM_MODE_OBJECT_CRTC, names + 1, ids + 1, counts[1]);
    properties(objects[2], DRM_MODE_OBJECT_PLANE, names + 3, ids + 3, counts[2]);
    __u32 a = make_frame(0), b = make_frame(0x00ffffff);
    check(a != b, "distinct buffers");
    __u64 values[] = {objects[1], blob.blob_id, 1, a, objects[1], 0, 0, (WIDTH + 1) << 16,
                      HEIGHT << 16, 0, 0, WIDTH, HEIGHT};
    struct drm_mode_atomic req = {
        .flags = DRM_MODE_ATOMIC_TEST_ONLY | DRM_MODE_ATOMIC_ALLOW_MODESET,
        .count_objs = 3, .objs_ptr = ptr(objects), .count_props_ptr = ptr(counts),
        .props_ptr = ptr(ids), .prop_values_ptr = ptr(values)
    };
    check(drm(MODE_ATOMIC, req) == -ENOSPC, "source beyond buffer");
    values[7] = WIDTH << 16;
    check(!drm(MODE_ATOMIC, req), "atomic test");
    mark("test-only");
    checkpoint('0');
    req.flags = DRM_MODE_ATOMIC_ALLOW_MODESET;
    check(!drm(MODE_ATOMIC, req), "initial modeset");
    verify_active(objects[1], objects[2], a);
    mark("frame-a");
    checkpoint('1');
    counts[2] = 1;
    req = (struct drm_mode_atomic){ .count_objs = 1, .objs_ptr = ptr(objects + 2),
        .count_props_ptr = ptr(counts + 2), .props_ptr = ptr(ids + 3), .prop_values_ptr = ptr(values + 3) };
    values[3] = b;
    check(!drm(MODE_ATOMIC, req), "flip B");
    verify_active(objects[1], objects[2], b);
    mark("frame-b");
    checkpoint('2');
    if (matches("/t103-prime", "", 0)) {
        prime_frames(objects, a, b);
    } else {
        values[3] = a;
        check(!drm(MODE_ATOMIC, req), "flip A");
        verify_active(objects[1], objects[2], a);
        mark("frame-a-again");
        checkpoint('3');
    }
    check(!close(card) && !close(tty), "close");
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
          open(ROOT "reserved-memory/mblock-14-framebuffer/reg", O_RDONLY) == -ENOENT, "fixture identity");
    check(open("/dev/fb0", O_RDONLY) == -ENOENT && open("/sys/class/graphics/fb0/dev", O_RDONLY) == -ENOENT,
          "fbdev competitor");
    card = open("/dev/dri/card0", O_RDWR);
    check(open("/dev/dri/card1", O_RDONLY) == -ENOENT, "competing card");
    if (matches(ROOT "t96-expect-fb", "", 0)) {
        char rate[4];
        int fd = open(ROOT "chosen/xiaomi,xinli-fps-x100", O_RDONLY);
        check(fd >= 0 && call(read, fd, rate, sizeof(rate), 0, 0) == 4 && !close(fd) &&
              matches(ROOT "t96-rate", rate, 4), "LK rate");
        tty = open("/dev/ttyAMA0", O_RDONLY | O_NOCTTY);
        check(tty >= 0 && card >= 0 && matches("/sys/class/drm/card0/dev", "226:0\n", 6), "card and UART");
        submit();
    } else {
        check(card == -ENOENT && open("/sys/class/drm/card0/dev", O_RDONLY) == -ENOENT, "unexpected card");
        mark("no KMS device");
    }
    poweroff();
}
