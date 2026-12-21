// SPDX-License-Identifier: GPL-2.0
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/errno.h>
#include <linux/mman.h>
#include <linux/poll.h>
#include <linux/sync_file.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>T83: " s "\n", sizeof("<5>T83: " s "\n") - 1, 0, 0)
#define require(ok, stage) do { if (!(ok)) { say("failed " stage); poweroff(); } } while (0)
#define ioctl(d, n, p) call(ioctl, d, n, p, 0, 0)
#define drm(n, p) ioctl(card, DRM_IOCTL_##n, p)
#define count(a) (sizeof(a) / sizeof(*a))
#define W 640U
#define H 480U
#define N (W * H)
#define SIZE (4 * N)

static int card, logfd;
static __u32 crtc, screen, wb, primary, mode_blob;
static struct drm_mode_create_dumb output = {.width = W, .height = H, .bpp = 32};
static __u32 *capture;
static struct {
    __u32 obj[5], nprop[5], keys[40];
    __u64 values[40];
    unsigned n, used, kind;
} request;

void *memset(void *dest, int byte, __SIZE_TYPE__ length)
{
    unsigned char *p = dest;
    while (length--) *p++ = byte;
    return dest;
}

static int equal(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static __u32 property(__u32 obj, __u32 type, const char *name, __u64 *value)
{
    __u32 ids[64];
    __u64 values[64];
    struct drm_mode_obj_get_properties props = {.obj_id = obj, .obj_type = type, .count_props = count(ids),
        .props_ptr = (long)ids, .prop_values_ptr = (long)values};
    require(!drm(MODE_OBJ_GETPROPERTIES, &props) && props.count_props <= count(ids), "properties");
    for (unsigned i = 0; i < props.count_props; i++) {
        struct drm_mode_get_property item = {.prop_id = ids[i]};
        require(!drm(MODE_GETPROPERTY, &item), "property read");
        if (equal(item.name, name)) {
            if (value) *value = values[i];
            return ids[i];
        }
    }
    say("failed property not found");
    poweroff();
    __builtin_unreachable();
}

static void discover(void)
{
    char name[16] = {0};
    struct drm_version version = {.name = name, .name_len = sizeof(name) - 1};
    require(!drm(VERSION, &version) && version.name_len == 4 && equal(name, "vkms"), "not vkms");
    struct drm_set_client_cap cap = {.capability = DRM_CLIENT_CAP_ATOMIC, .value = 1};
    require(!drm(SET_CLIENT_CAP, &cap), "atomic cap");
    cap.capability = DRM_CLIENT_CAP_WRITEBACK_CONNECTORS;
    require(!drm(SET_CLIENT_CAP, &cap), "writeback cap");
    __u32 conns[2];
    struct drm_mode_card_res res = {.count_connectors = 2, .connector_id_ptr = (long)conns,
                                    .count_crtcs = 1, .crtc_id_ptr = (long)&crtc};
    require(!drm(MODE_GETRESOURCES, &res) && res.count_crtcs == 1 && crtc, "resources");
    for (unsigned i = 0; i < res.count_connectors && i < count(conns); i++) {
        struct drm_mode_get_connector c = {.connector_id = conns[i]};
        require(!drm(MODE_GETCONNECTOR, &c), "connector");
        if (c.connector_type == DRM_MODE_CONNECTOR_WRITEBACK) wb = c.connector_id;
        if (c.connector_type != DRM_MODE_CONNECTOR_VIRTUAL) continue;
        screen = c.connector_id;
        static struct drm_mode_modeinfo modes[128];
        c.count_encoders = c.count_props = 0;
        c.modes_ptr = (long)modes;
        require(c.count_modes <= count(modes) && !drm(MODE_GETCONNECTOR, &c) &&
                c.count_modes <= count(modes), "modes");
        for (unsigned j = 0; j < c.count_modes; j++) {
            if (modes[j].hdisplay != W || modes[j].vdisplay != H || modes[j].vrefresh != 60) continue;
            struct drm_mode_create_blob blob = {.length = sizeof(modes[j]), .data = (long)&modes[j]};
            require(!drm(MODE_CREATEPROPBLOB, &blob), "mode blob");
            mode_blob = blob.blob_id;
            break;
        }
    }
    require(screen && mode_blob, "640x480");
    if (!wb) { say("vkms no writeback"); poweroff(); }
    __u32 planes[16];
    struct drm_mode_get_plane_res pr = {.plane_id_ptr = (long)planes, .count_planes = count(planes)};
    require(!drm(MODE_GETPLANERESOURCES, &pr) && pr.count_planes <= count(planes), "planes");
    for (unsigned i = 0; i < pr.count_planes; i++) {
        __u64 type;
        property(planes[i], DRM_MODE_OBJECT_PLANE, "type", &type);
        if (type == 1) primary = planes[i];
    }
    require(primary, "primary");
    say("vkms atomic primary+writeback 640x480");
}

static __u32 pixel(unsigned i, unsigned phase)
{
    unsigned x = i % W, y = i / W;
    return 0xff000000 | (((x + phase * 47) & 255) << 16) |
           (((y + phase * 13) & 255) << 8) | ((x ^ y ^ (phase * 63)) & 255);
}

static __u32 framebuffer(__u32 handle, __u32 pitch, __u32 width)
{
    struct drm_mode_fb_cmd2 fb = {.width = width, .height = H, .pixel_format = DRM_FORMAT_XRGB8888,
                                  .handles = {handle}, .pitches = {pitch}};
    require(!drm(MODE_ADDFB2, &fb) && fb.fb_id, "framebuffer");
    return fb.fb_id;
}

static __u32 input(unsigned phase)
{
    int heap = call(openat, AT_FDCWD, "/dev/dma_heap/system", O_RDONLY | O_CLOEXEC, 0, 0);
    struct dma_heap_allocation_data alloc = {.len = SIZE, .fd_flags = O_CLOEXEC | O_RDWR};
    require(heap >= 0 && !ioctl(heap, DMA_HEAP_IOCTL_ALLOC, &alloc), "system heap");
    close(heap);
    int fd = alloc.fd;
    long ptr = map_fd(fd, SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, 0);
    struct dma_buf_sync sync = {.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE};
    require(ptr > 0 && !ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync), "input access");
    for (unsigned i = 0; i < N; i++) ((__u32 *)ptr)[i] = pixel(i, phase);
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE;
    require(!ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync) && !call(munmap, ptr, SIZE, 0, 0, 0), "input end");
    struct drm_prime_handle prime = {.fd = fd};
    int ret = drm(PRIME_FD_TO_HANDLE, &prime);
    if (ret == -EIO) { say("PRIME import EIO"); poweroff(); }
    require(!ret, "PRIME import");
    close(fd);
    __u32 id = framebuffer(prime.handle, W * 4, W);
    struct drm_gem_close release = {.handle = prime.handle};
    require(!drm(GEM_CLOSE, &release), "GEM release");
    return id;
}

static void object(__u32 obj, __u32 type)
{
    require(request.n < count(request.obj), "object count");
    request.kind = type;
    request.nprop[request.n] = 0;
    request.obj[request.n++] = obj;
}

static void set(const char *name, __u64 value)
{
    unsigned k = request.n - 1, i = request.used++;
    require(i < count(request.keys), "property count");
    request.keys[i] = property(request.obj[k], request.kind, name, 0);
    request.values[i] = value;
    request.nprop[k]++;
}

static int commit(__u32 in, __u32 out, unsigned flags, unsigned phase, int *fence)
{
    request.n = request.used = 0;
    object(screen, DRM_MODE_OBJECT_CONNECTOR);
    set("CRTC_ID", 0);
    object(wb, DRM_MODE_OBJECT_CONNECTOR);
    set("CRTC_ID", in ? crtc : 0);
    if (in) {
        set("WRITEBACK_FB_ID", out);
        if (fence) set("WRITEBACK_OUT_FENCE_PTR", (long)fence);
    }
    object(crtc, DRM_MODE_OBJECT_CRTC);
    set("MODE_ID", in ? mode_blob : 0);
    set("ACTIVE", !!in);
    object(primary, DRM_MODE_OBJECT_PLANE);
    set("FB_ID", in);
    set("CRTC_ID", in ? crtc : 0);
    if (in) {
        set("SRC_X", 0); set("SRC_Y", 0); set("SRC_W", W << 16); set("SRC_H", H << 16);
        set("CRTC_X", 0); set("CRTC_Y", 0); set("CRTC_W", W); set("CRTC_H", H);
    }
    struct drm_mode_atomic atomic = {.flags = flags, .count_objs = request.n, .user_data = phase,
        .objs_ptr = (long)request.obj, .count_props_ptr = (long)request.nprop,
        .props_ptr = (long)request.keys, .prop_values_ptr = (long)request.values};
    return drm(MODE_ATOMIC, &atomic);
}

static int readable(int fd)
{
    struct pollfd poll = {.fd = fd, .events = POLLIN};
    struct __kernel_timespec wait = {4, 0};
    return call(ppoll, &poll, 1, &wait, 0, 0) == 1 && poll.revents == POLLIN;
}

static void frame(__u32 in, __u32 out, unsigned phase)
{
    static __u32 last;
    int fence = -1;
    unsigned flags = DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT;
    if (phase == 1) flags |= DRM_MODE_ATOMIC_ALLOW_MODESET;
    require(!commit(in, out, flags, phase, &fence) && fence >= 0, "atomic commit");
    struct drm_event_vblank flip;
    require(readable(card) && call(read, card, &flip, sizeof(flip), 0, 0) == sizeof(flip) &&
            flip.base.type == DRM_EVENT_FLIP_COMPLETE && flip.base.length == sizeof(flip) &&
            flip.user_data == phase && flip.crtc_id == crtc && flip.sequence > last, "flip");
    last = flip.sequence;
    struct sync_file_info info = {0};
    require(readable(fence) && !ioctl(fence, SYNC_IOC_FILE_INFO, &info) && info.status == 1,
            "writeback fence");
    close(fence);
    for (unsigned y = 0; y < H; y++) {
        const __u32 *row = capture + y * (output.pitch / 4);
        for (unsigned x = 0; x < W; x++)
            require(row[x] == pixel(y * W + x, phase), "pixel mismatch");
    }
    if (phase == 1) say("frame=1 PRIME flip writeback-fence pixels=307200");
    else say("frame=2 PRIME flip writeback-fence pixels=307200");
}

void _start(void)
{
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = call(openat, AT_FDCWD, "/dev/kmsg", O_WRONLY, 0, 0);
    card = call(openat, AT_FDCWD, "/dev/dri/card0", O_RDWR | O_CLOEXEC, 0, 0);
    if (card == -ENOENT) { say("no card"); poweroff(); }
    require(card >= 0, "open");
    discover();
    require(!drm(MODE_CREATE_DUMB, &output) && output.pitch >= W * 4 && output.size >= H * output.pitch,
            "output buffer");
    struct drm_mode_map_dumb map = {.handle = output.handle};
    require(!drm(MODE_MAP_DUMB, &map), "dumb offset");
    long address = map_fd(card, output.size, PROT_READ | PROT_WRITE, MAP_SHARED, map.offset);
    require(address > 0, "capture map");
    capture = (__u32 *)address;
    __u32 out = framebuffer(output.handle, output.pitch, W);
    __u32 wrong = framebuffer(output.handle, output.pitch, W - 1);
    __u32 first = input(1), second = input(2);
    unsigned test = DRM_MODE_ATOMIC_ALLOW_MODESET | DRM_MODE_ATOMIC_TEST_ONLY;
    require(commit(first, wrong, test, 0, 0) == -EINVAL, "writeback size rejection");
    require(!commit(first, out, test, 0, 0), "test only");
    say("wrong size rejected; valid TEST_ONLY accepted");
    frame(first, out, 1);
    frame(second, out, 2);
    require(!commit(0, 0, DRM_MODE_ATOMIC_ALLOW_MODESET, 0, 0), "disable");
    struct drm_mode_destroy_blob blob = {.blob_id = mode_blob};
    require(!drm(MODE_DESTROYPROPBLOB, &blob) && !drm(MODE_RMFB, &wrong) && !drm(MODE_RMFB, &out) &&
            !drm(MODE_RMFB, &first) && !drm(MODE_RMFB, &second), "release framebuffers");
    struct drm_mode_destroy_dumb release = {.handle = output.handle};
    require(!call(munmap, capture, output.size, 0, 0, 0) && !drm(MODE_DESTROY_DUMB, &release) &&
            !close(card), "release output");
    say("disabled and released");
    poweroff();
}
