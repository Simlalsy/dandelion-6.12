/*
 * libvnc_ahb_shim.so - CPU ingestion for vendor vncserver on Redroid/ANGLE.
 *
 * Loaded only into vendor.vncserver with LD_PRELOAD.  The vendor process imports
 * each HWC buffer as an EGL_LINUX_DMA_BUF_EXT image, but Redroid supplies a
 * readable ashmem/memfd and Pastel does not expose Vulkan dma-buf import.
 *
 * VNC_SHIM_MODE=direct (default): copy the mapped rows to a cached CPU frame;
 *   skip the vendor's helper draw and serve that frame from glReadPixels.
 *   Vendor LibVNCServer, RFB input, HWC registration, and transport stay intact.
 * VNC_SHIM_MODE=ahb: copy rows into one cached AHardwareBuffer and return a real
 *   ANGLE EGLImage for EGL_NATIVE_BUFFER_ANDROID; normal GPU draw/readback runs.
 * VNC_SHIM_MODE=auto: try ahb, fall back to direct if setup fails.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#ifdef VNC_SHIM_HOST_TEST
#include <dlfcn.h>
#include "shim_host_mock.h"
#define SHIM_API __attribute__((visibility("default")))
#define LOGI(...) host_mock_log('I', __VA_ARGS__)
#define LOGW(...) host_mock_log('W', __VA_ARGS__)
#define LOGE(...) host_mock_log('E', __VA_ARGS__)
#else
#include <android/hardware_buffer.h>
#include <android/log.h>
#include <dlfcn.h>
#include <sys/system_properties.h>
#define SHIM_API __attribute__((visibility("default")))
#define LOG_TAG "VncShim"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#endif

typedef void *EGLImageKHR;
typedef void *(*EglCreateImageFn)(void *, void *, unsigned int, void *, const int32_t *);
typedef void (*GlDrawArraysFn)(unsigned int, int, int);
typedef unsigned int (*GlGetErrorFn)(void);
typedef void (*GlReadPixelsFn)(int, int, int, int, unsigned int, unsigned int, void *);
typedef void (*GlTargetTextureFn)(unsigned int, void *);
typedef int (*AhbAllocateFn)(const AHardwareBuffer_Desc *, AHardwareBuffer **);
typedef int (*AhbLockPlanesFn)(AHardwareBuffer *, uint64_t, int32_t, const void *, AHardwareBuffer_Planes *);
typedef int (*AhbUnlockFn)(AHardwareBuffer *, int32_t *);
typedef void (*AhbReleaseFn)(AHardwareBuffer *);

struct ahb_api {
    AhbAllocateFn allocate;
    AhbLockPlanesFn lock_planes;
    AhbUnlockFn unlock;
    AhbReleaseFn release;
};

#define EGL_DMA_BUF_TARGET       0x3270u
#define EGL_NATIVE_BUFFER_ANDROID 0x3142u
#define EGL_ATTR_NONE            0x3038
#define EGL_ATTR_WIDTH           0x3057
#define EGL_ATTR_HEIGHT          0x3056
#define EGL_ATTR_FOURCC          0x3271
#define EGL_ATTR_PLANE0_FD       0x3272
#define EGL_ATTR_PLANE0_OFFSET   0x3273
#define EGL_ATTR_PLANE0_PITCH    0x3274
#define DRM_FORMAT_ABGR8888      0x34324241u
#define GL_TEXTURE_EXTERNAL_OES  0x8D65u
#define GL_RGBA                  0x1908u
#define GL_UNSIGNED_BYTE         0x1401u
#define MAX_DIMENSION            8192
#define MAX_PITCH                (1 << 20)

enum shim_mode { MODE_UNSET = 0, MODE_AHB, MODE_DIRECT, MODE_FAILED };

struct dma_desc {
    uint32_t fourcc, width, height, pitch;
    int32_t fd, offset;
    uint32_t seen;
    int terminated;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_mode = MODE_UNSET;
static int g_verbose_once;

static AHardwareBuffer *g_ahb;
static EGLImageKHR g_ahb_image;
static uint32_t g_ahb_w, g_ahb_h;

static unsigned char *g_frame;
static size_t g_frame_bytes;
static uint32_t g_frame_w, g_frame_h;

static EglCreateImageFn g_real_create;
static GlDrawArraysFn g_real_draw;
static GlReadPixelsFn g_real_read;
static GlGetErrorFn g_real_get_error;
static struct ahb_api g_ahb_api;
static GlTargetTextureFn g_real_target;

static unsigned char g_direct_cookie;
static __thread int t_direct_active;
static unsigned long g_direct_frames, g_ahb_frames;
static int g_error_logged;

/* T201: mirror each direct CPU frame into LK-held simplefb (/dev/fb0) as opaque BGRA. */
#define T201_FB_W 720u
#define T201_FB_H 1600u
static int g_fb_tried;
static int g_fb_ok;
static int g_fb_fd = -1;
static unsigned char *g_fb_map;
static uint32_t g_fb_stride;
static size_t g_fb_bytes;
static unsigned long g_fb_frames;
static int g_defer_to_rfb = -1;
static const unsigned char *g_deferred_src;
static uint32_t g_deferred_w, g_deferred_h, g_deferred_pitch;
static unsigned long g_deferred_seq;
static int g_deferred_sync_fd = -1;
static void *g_deferred_map;
static size_t g_deferred_map_len;
static int g_deferred_ephemeral;
static int g_real_gpu_mode = -1;
static int g_real_gpu_logged;
static int g_async_mirror = -1;
static int g_mirror_started;
static pthread_t g_mirror_thread;
static pthread_mutex_t g_mirror_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_mirror_wake = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_mirror_idle = PTHREAD_COND_INITIALIZER;
static const unsigned char *g_mirror_src;
static uint32_t g_mirror_pitch;
static int g_mirror_sync_fd;
static unsigned long g_mirror_gen;
static int g_mirror_busy;

static void *resolve_real(const char *name)
{
    dlerror();
    void *sym = dlsym(RTLD_NEXT, name);
    const char *why = dlerror();
    if (why) LOGE("cannot resolve real %s", name);
    return why ? NULL : sym;
}

static EglCreateImageFn real_create_sym(void)
{
    if (!g_real_create) g_real_create = (EglCreateImageFn)resolve_real("eglCreateImageKHR");
    return g_real_create;
}

static GlDrawArraysFn real_draw_sym(void)
{
    if (!g_real_draw) g_real_draw = (GlDrawArraysFn)resolve_real("glDrawArrays");
    return g_real_draw;
}

static GlReadPixelsFn real_read_sym(void)
{
    if (!g_real_read) g_real_read = (GlReadPixelsFn)resolve_real("glReadPixels");
    return g_real_read;
}

static GlTargetTextureFn real_target_sym(void)
{
    if (!g_real_target) g_real_target = (GlTargetTextureFn)resolve_real("glEGLImageTargetTexture2DOES");
    return g_real_target;
}

static GlGetErrorFn real_get_error_sym(void)
{
    if (!g_real_get_error) g_real_get_error = (GlGetErrorFn)resolve_real("glGetError");
    return g_real_get_error;
}

static int load_ahb_api(void)
{
    if (g_ahb_api.allocate) return 0;
#ifdef VNC_SHIM_HOST_TEST
    void *handle = NULL; /* Host mocks are already loaded as real-symbol stand-ins. */
#define AHB_SYM(field, name) do { g_ahb_api.field = (void *)dlsym(RTLD_NEXT, name); \
    if (!g_ahb_api.field) { LOGE("cannot resolve mock " name); return -1; } } while (0)
#else
    /* Optional: direct mode never loads libandroid, so a restricted vendor linker
       namespace cannot prevent the CPU backend from starting. */
    void *handle = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!handle) { LOGE("AHB mode: libandroid.so unavailable"); return -1; }
#define AHB_SYM(field, name) do { g_ahb_api.field = (void *)dlsym(handle, name); \
    if (!g_ahb_api.field) { LOGE("AHB mode: libandroid.so lacks " name); return -1; } } while (0)
#endif
    (void)handle;
    AHB_SYM(allocate, "AHardwareBuffer_allocate");
    AHB_SYM(lock_planes, "AHardwareBuffer_lockPlanes");
    AHB_SYM(unlock, "AHardwareBuffer_unlock");
    AHB_SYM(release, "AHardwareBuffer_release");
#undef AHB_SYM
    return 0;
}

#define LOG_ERROR_ONCE(...) do { if (!g_error_logged) { g_error_logged = 1; LOGE(__VA_ARGS__); } } while (0)

/* Vendor attribute list, verified at vncserver 0x7e44..0x7ea0. */
static int parse_dma_attrs(const int32_t *a, struct dma_desc *d)
{
    memset(d, 0, sizeof(*d));
    d->fd = -1;
    d->offset = -1;
    if (!a) return -1;
    for (int i = 0; i < 256; i += 2) {
        int32_t name = a[i];
        uint32_t value = (uint32_t)a[i + 1];
        if (name == EGL_ATTR_NONE) {
            d->terminated = 1;
            return d->seen == 0x3Fu ? 0 : -1;
        }
        switch ((uint32_t)name) {
        case EGL_ATTR_WIDTH: d->width = value; d->seen |= 1u; break;
        case EGL_ATTR_HEIGHT: d->height = value; d->seen |= 2u; break;
        case EGL_ATTR_FOURCC: d->fourcc = value; d->seen |= 4u; break;
        case EGL_ATTR_PLANE0_FD: d->fd = (int32_t)value; d->seen |= 8u; break;
        case EGL_ATTR_PLANE0_OFFSET: d->offset = (int32_t)value; d->seen |= 16u; break;
        case EGL_ATTR_PLANE0_PITCH: d->pitch = value; d->seen |= 32u; break;
        default: break;
        }
    }
    return -1;
}

static int boot_dimension(const char *name, uint32_t *out)
{
#ifdef VNC_SHIM_HOST_TEST
    const char *text = host_mock_property(name);
    if (!text) return -1;
#else
    char value[128];
    if (__system_property_get(name, value) <= 0) return -1;
    const char *text = value;
#endif
    uint32_t v = 0;
    int digits = 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return -1;
        v = v * 10u + (uint32_t)(*text - '0');
        if (v > MAX_DIMENSION) return -1;
        ++digits;
    }
    if (!digits || v == 0) return -1;
    *out = v;
    return 0;
}

/*
 * T172: HWC sends Redroid's raw gralloc private_handle_t to vncserver, which
 * misreads +0x18 (allocation size) as width, +0x1c (zero) as height and +0x28
 * (allocator PID) as pitch.  The real geometry is the boot display size that
 * vendor vncserver itself uses; gralloc returns stride as even-aligned width
 * in pixels and allocates tightly packed rows.  Only normalize that exact
 * signature, and only when the allocation is large enough for the derived rows.
 */
static int normalize_dma_attrs(struct dma_desc *d)
{
    if (d->fourcc != DRM_FORMAT_ABGR8888 || d->fd < 0 || d->offset < 0) return -1;
    if (d->width > 0 && d->width <= MAX_DIMENSION && d->height > 0 && d->height <= MAX_DIMENSION &&
        d->pitch >= d->width * 4u && d->pitch <= MAX_PITCH) {
        return (uint64_t)d->pitch * d->height + (uint64_t)d->offset <= (uint64_t)SIZE_MAX ? 0 : -1;
    }
    /*
     * T202: vendor gralloc.rogue hands RfbServer a different raw handle layout,
     * which it misreads as width=-1, height=<real pixel width> and
     * pitch=<real stride in pixels>.  Recover full-screen geometry from the
     * boot display size; Rogue rows are stride pixels * 4 bytes.
     */
    if (d->width > MAX_DIMENSION && d->height > 0 && d->height <= MAX_DIMENSION &&
        d->pitch > 0 && d->pitch <= MAX_DIMENSION) {
        uint32_t width, height;
        if (boot_dimension("ro.boot.redroid_width", &width) != 0 ||
            boot_dimension("ro.boot.redroid_height", &height) != 0) return -1;
        uint64_t pitch = (uint64_t)d->pitch * 4u;
        uint64_t needed = pitch * height + (uint64_t)d->offset;
        if (d->height != width || pitch < (uint64_t)width * 4u || pitch > MAX_PITCH ||
            needed > (uint64_t)SIZE_MAX) return -1;
        struct stat st;
        long long size = -1;
        if (fstat(d->fd, &st) == 0 && st.st_size > 0) {
            size = (long long)st.st_size;
            if ((uint64_t)st.st_size < needed) {
                LOGE("rogue DMA-BUF too small: fd=%d size=%lld needed=%llu (%ux%u pitch=%u)",
                     d->fd, size, (unsigned long long)needed, width, height, (uint32_t)pitch);
                return -1;
            }
        }
        LOGI("normalized PowerVR rogue gralloc handle: raw format=%u width=%u stride=%u px, fd=%d fstat_size=%lld -> %ux%u pitch=%u stride=%u px",
             d->height, d->width, d->pitch, d->fd, size, width, height, (uint32_t)pitch, d->pitch);
        d->width = width;
        d->height = height;
        d->pitch = (uint32_t)pitch;
        return 0;
    }
    if (d->height != 0 || d->width <= MAX_DIMENSION || d->pitch == 0 || d->pitch > MAX_PITCH) return -1;
    uint32_t width, height;
    if (boot_dimension("ro.boot.redroid_width", &width) != 0 ||
        boot_dimension("ro.boot.redroid_height", &height) != 0) return -1;
    uint32_t stride_pixels = (width + 1u) & ~1u;
    uint64_t pitch = (uint64_t)stride_pixels * 4u;
    uint64_t needed = pitch * height + (uint64_t)d->offset;
    if (pitch > MAX_PITCH || needed > (uint64_t)SIZE_MAX || needed > (uint64_t)d->width) return -1;
    LOGI("normalized Redroid gralloc handle: raw width=%u (allocation bytes) height=%u pitch=%u (allocator pid) -> %ux%u pitch=%u stride=%u px from ro.boot.redroid_width/height",
         d->width, d->height, d->pitch, width, height, (uint32_t)pitch, stride_pixels);
    d->width = width;
    d->height = height;
    d->pitch = (uint32_t)pitch;
    return 0;
}

/* T172 runtime diagnostic: bounded to 16 pairs, stops after EGL_NONE. */
static void log_dma_rejection(const int32_t *a, const struct dma_desc *d)
{
    char raw[512];
    size_t used = 0;
    int pairs = 0;
    raw[0] = '\0';
    if (!a) {
        snprintf(raw, sizeof(raw), "<null>");
    } else {
        for (; pairs < 16; ++pairs) {
            int32_t name = a[pairs * 2];
            int32_t value = a[pairs * 2 + 1];
            int n = snprintf(raw + used, sizeof(raw) - used, "%s%08x=%08x",
                             pairs ? " " : "", (uint32_t)name, (uint32_t)value);
            if (n < 0) break;
            if ((size_t)n >= sizeof(raw) - used) { used = sizeof(raw) - 1; break; }
            used += (size_t)n;
            if (name == EGL_ATTR_NONE) { ++pairs; break; }
        }
    }
    LOGE("DMA-BUF rejected parsed: width=%u height=%u fourcc=0x%08x fd=%d offset=%d pitch=%u seen=0x%02x terminated=%d",
         d->width, d->height, d->fourcc, d->fd, d->offset, d->pitch, d->seen, d->terminated);
    LOGE("DMA-BUF rejected raw pairs=%d: %s", pairs, raw);
}

static int setup_ahb_locked(void *dpy, void *ctx, uint32_t width, uint32_t height)
{
    EglCreateImageFn create = real_create_sym();
    if (!create || load_ahb_api() != 0) return -1;
    AHardwareBuffer_Desc desc;
    memset(&desc, 0, sizeof(desc));
    desc.width = width;
    desc.height = height;
    desc.layers = 1;
    desc.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
    desc.usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN;
    int rc = g_ahb_api.allocate(&desc, &g_ahb);
    if (rc != 0 || !g_ahb) {
        LOGE("AHardwareBuffer_allocate %ux%u usage=0x%llx failed rc=%d", width, height,
             (unsigned long long)desc.usage, rc);
        g_ahb = NULL;
        return -1;
    }
    EGLImageKHR image = create(dpy, ctx, EGL_NATIVE_BUFFER_ANDROID, (void *)g_ahb, NULL);
    if (!image) {
        LOGE("real eglCreateImageKHR(EGL_NATIVE_BUFFER_ANDROID) returned NULL for cached AHB");
        g_ahb_api.release(g_ahb);
        g_ahb = NULL;
        return -1;
    }
    g_ahb_image = image;
    g_ahb_w = width;
    g_ahb_h = height;
    LOGI("AHB backend ready: cached %ux%u RGBA8 usage=0x%llx image=%p", width, height,
         (unsigned long long)desc.usage, image);
    return 0;
}

static int copy_to_ahb_locked(const unsigned char *src, uint32_t width, uint32_t height, uint32_t pitch)
{
    AHardwareBuffer_Planes planes;
    memset(&planes, 0, sizeof(planes));
    int rc = g_ahb_api.lock_planes(g_ahb, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, -1, NULL, &planes);
    if (rc != 0 || planes.planeCount < 1 || !planes.planes[0].data || planes.planes[0].rowStride < width * 4u) {
        LOG_ERROR_ONCE("AHardwareBuffer_lockPlanes failed rc=%d planes=%d", rc, (int)planes.planeCount);
        return -1;
    }
    const size_t row = (size_t)width * 4u;
    unsigned char *dst = (unsigned char *)planes.planes[0].data;
    for (uint32_t y = 0; y < height; ++y) memcpy(dst + (size_t)y * planes.planes[0].rowStride, src + (size_t)y * pitch, row);
    rc = g_ahb_api.unlock(g_ahb, NULL);
    if (rc != 0) {
        LOG_ERROR_ONCE("AHardwareBuffer_unlock failed rc=%d", rc);
        return -1;
    }
    return 0;
}

static void t201_fb_init_locked(void)
{
    if (g_fb_tried) return;
    g_fb_tried = 1;
    const char *off = getenv("T201_FB_MIRROR");
    if (off && strcmp(off, "0") == 0) return;
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        LOGW("T201 fb mirror: open /dev/fb0 failed errno=%d", errno);
        return;
    }
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    memset(&fix, 0, sizeof(fix));
    memset(&var, 0, sizeof(var));
    if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0 || ioctl(fd, FBIOGET_VSCREENINFO, &var) != 0) {
        LOGW("T201 fb mirror: fb ioctl failed errno=%d", errno);
        close(fd);
        return;
    }
    if (var.xres != T201_FB_W || var.yres != T201_FB_H || var.bits_per_pixel != 32 ||
        fix.line_length < T201_FB_W * 4u || fix.line_length > 8192u ||
        fix.smem_len < (size_t)fix.line_length * T201_FB_H) {
        LOGW("T201 fb mirror: unexpected fb geometry %ux%u bpp=%u stride=%u smem=%u",
             var.xres, var.yres, var.bits_per_pixel, fix.line_length, fix.smem_len);
        close(fd);
        return;
    }
    g_fb_stride = fix.line_length;
    g_fb_bytes = (size_t)g_fb_stride * T201_FB_H;
    void *m = mmap(NULL, g_fb_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        LOGW("T201 fb mirror: mmap /dev/fb0 failed errno=%d", errno);
        close(fd);
        return;
    }
    g_fb_fd = fd;
    g_fb_map = (unsigned char *)m;
    g_fb_ok = 1;
    LOGI("T201 fb mirror: mapped /dev/fb0 %ux%u stride=%u bytes=%u opaque-alpha mode enabled",
         T201_FB_W, T201_FB_H, g_fb_stride, (unsigned)g_fb_bytes);
}

static void t201_fb_mirror_locked(const unsigned char *rgba, uint32_t w, uint32_t h)
{
    if (!g_fb_tried) t201_fb_init_locked();
    if (!g_fb_ok || !g_fb_map || w != T201_FB_W || h != T201_FB_H) return;
    for (uint32_t y = 0; y < T201_FB_H; ++y) {
        const uint32_t *srow = (const uint32_t *)(rgba + (size_t)y * T201_FB_W * 4u);
        uint32_t *drow = (uint32_t *)(g_fb_map + (size_t)y * g_fb_stride);
        for (uint32_t x = 0; x < T201_FB_W; ++x) {
            uint32_t v = srow[x]; /* RGBA bytes in memory: R | G<<8 | B<<16 | A<<24 */
            drow[x] = ((v & 0x000000FFu) << 16) | (v & 0x0000FF00u) | ((v >> 16) & 0x000000FFu) | 0xFF000000u;
        }
    }
#if defined(__aarch64__)
    __asm__ __volatile__("dsb sy" ::: "memory");
#endif
    if (g_fb_frames++ == 0) LOGI("T201 fb mirror: first frame written to /dev/fb0");
}

static void t202_dump_frame_locked(const unsigned char *rgba, uint32_t w, uint32_t h, unsigned long seq)
{
    char path[128];
    snprintf(path, sizeof(path), "/data/local/tmp/t202-frame-%lu-%ux%u.rgba", seq, w, h);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        LOGE("frame dump open failed path=%s errno=%d", path, errno);
        return;
    }
    const size_t total = (size_t)w * h * 4u;
    size_t off = 0;
    while (off < total) {
        ssize_t n = write(fd, rgba + off, total - off);
        if (n <= 0) break;
        off += (size_t)n;
    }
    close(fd);
    if (off == total) {
        uint32_t hash = 2166136261u, nonzero = 0;
        for (size_t i = 0; i + 3 < total; i += 4u) {
            uint32_t v;
            memcpy(&v, rgba + i, 4);
            hash = (hash ^ v) * 16777619u;
            if (v & 0x00ffffffu) nonzero++;
        }
        LOGI("frame dump seq=%lu %s bytes=%zu fnv1a=%08x nonzero_rgb_pixels=%u", seq, path, off, hash, nonzero);
    } else {
        LOGE("frame dump short write seq=%lu wrote=%zu expected=%zu", seq, off, total);
    }
}

static long long t203_ns(void)
{
    struct timespec ts = {0, 0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static int t203_logging_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("T203_TIMING");
        enabled = !(e && atoi(e) == 0);
    }
    return enabled;
}

static void t203_write_log(const char *name, const char *buf, int n)
{
    if (!t203_logging_enabled()) return;
    if (n <= 0) return;
    if (n >= 192) n = 191;
    int fd = open(name, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
    if (fd >= 0) {
        ssize_t ignored = write(fd, buf, (size_t)n);
        (void)ignored;
        close(fd);
    }
}

#define T202_MAX_COPY_THREADS 32
#define T202_DEFAULT_COPY_THREADS 8
struct t202_copy_job {
    const unsigned char *src;
    unsigned char *dst;
    uint32_t width, pitch, height;
    unsigned threads;
    int mirror_fb;
};
static pthread_mutex_t g_t202_pool_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_t202_pool_start = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_t202_pool_done = PTHREAD_COND_INITIALIZER;
static struct t202_copy_job g_t202_job;
static unsigned long g_t202_job_gen;
static int g_t202_pool_ready;
static unsigned g_t202_copy_threads;
static unsigned g_t202_pool_workers;
static unsigned g_t202_pool_pending;

static void t202_copy_slice(const struct t202_copy_job *job, unsigned index)
{
    const size_t row = (size_t)job->width * 4u;
    const uint32_t begin = (uint32_t)(((uint64_t)job->height * index) / job->threads);
    const uint32_t end = (uint32_t)(((uint64_t)job->height * (index + 1)) / job->threads);
    const int want_mirror = job->mirror_fb && g_fb_ok && g_fb_map && job->width == T201_FB_W && job->height == T201_FB_H;
    for (uint32_t y = begin; y < end; ++y) {
        unsigned char *d = job->dst + (size_t)y * row;
        if (job->src != job->dst)
            memcpy(d, job->src + (size_t)y * job->pitch, row);
        if (want_mirror) {
            const uint32_t *srow = (const uint32_t *)d;
            uint32_t *drow = (uint32_t *)(g_fb_map + (size_t)y * g_fb_stride);
            uint32_t x = 0;
#if defined(__aarch64__)
            const uint32x4_t alpha = vdupq_n_u32(0xFF000000u);
            for (; x + 4u <= job->width; x += 4u) {
                uint8x16_t v = vld1q_u8((const uint8_t *)(srow + x));
                uint32x4_t w = vshrq_n_u32(vreinterpretq_u32_u8(vrev32q_u8(v)), 8);
                vst1q_u32(drow + x, vorrq_u32(w, alpha));
            }
#endif
            for (; x < job->width; ++x) {
                uint32_t v = srow[x];
                drow[x] = ((v & 0x000000FFu) << 16) | (v & 0x0000FF00u) | ((v >> 16) & 0x000000FFu) | 0xFF000000u;
            }
        }
    }
}

static unsigned t202_copy_thread_count(void)
{
    if (!g_t202_copy_threads) {
        unsigned n = T202_DEFAULT_COPY_THREADS;
        const char *env = getenv("T202_COPY_THREADS");
        if (env) {
            int v = atoi(env);
            if (v > 0 && v <= T202_MAX_COPY_THREADS) n = (unsigned)v;
        }
        g_t202_copy_threads = n;
    }
    return g_t202_copy_threads;
}

static void *t202_pool_worker(void *opaque)
{
    const unsigned index = (unsigned)(uintptr_t)opaque;
    unsigned long seen = 0;
    pthread_mutex_lock(&g_t202_pool_lock);
    for (;;) {
        while (seen == g_t202_job_gen) pthread_cond_wait(&g_t202_pool_start, &g_t202_pool_lock);
        seen = g_t202_job_gen;
        const struct t202_copy_job job = g_t202_job;
        pthread_mutex_unlock(&g_t202_pool_lock);
        t202_copy_slice(&job, index);
        pthread_mutex_lock(&g_t202_pool_lock);
        if (--g_t202_pool_pending == 0) pthread_cond_signal(&g_t202_pool_done);
    }
    return NULL;
}

static void t202_pool_init(void)
{
    if (g_t202_pool_ready) return;
    const unsigned requested = t202_copy_thread_count();
    unsigned created = 0;
    for (unsigned index = 1; index < requested; ++index) {
        pthread_t tid;
        if (pthread_create(&tid, NULL, t202_pool_worker, (void *)(uintptr_t)index) != 0) break;
        ++created;
    }
    g_t202_pool_workers = created + 1;
    g_t202_pool_ready = 1;
}

/* Source dmabuf mappings can be uncached/WC and are the dominant per-frame cost on MT6765.
   A persistent pool avoids per-frame pthread creation while splitting the read across cores. */
static void t202_copy_frame_ex(const unsigned char *src, unsigned char *dst, uint32_t width, uint32_t pitch, uint32_t height, int mirror_fb)
{
    t202_pool_init();
    const unsigned nt = g_t202_pool_workers < height ? g_t202_pool_workers : height;
    struct t202_copy_job local = {src, dst, width, pitch, height, nt, mirror_fb};
    if (nt <= 1) {
        t202_copy_slice(&local, 0);
        return;
    }
    pthread_mutex_lock(&g_t202_pool_lock);
    g_t202_job = local;
    g_t202_pool_pending = nt - 1;
    ++g_t202_job_gen;
    pthread_cond_broadcast(&g_t202_pool_start);
    pthread_mutex_unlock(&g_t202_pool_lock);
    t202_copy_slice(&local, 0);
    pthread_mutex_lock(&g_t202_pool_lock);
    while (g_t202_pool_pending != 0) pthread_cond_wait(&g_t202_pool_done, &g_t202_pool_lock);
    pthread_mutex_unlock(&g_t202_pool_lock);
}

static void t202_copy_frame(const unsigned char *src, unsigned char *dst, uint32_t width, uint32_t pitch, uint32_t height)
{
    t202_copy_frame_ex(src, dst, width, pitch, height, 0);
}

#define T202_MAP_SLOTS 32
struct t202_map_slot {
    dev_t dev;
    ino_t ino;
    int fd;
    void *addr;
    size_t len;
    unsigned long age;
    int used;
};
static struct t202_map_slot g_t202_maps[T202_MAP_SLOTS];
static unsigned long g_t202_map_clock;

/* Re-faulting a fresh 4.7 MB uncached mapping for every frame costs tens of ms in page faults.
   Keep one durable alias per dma-buf inode; the held dup prevents inode reuse while cached. */
static void *t202_map_acquire(int fd, size_t len, int *ephemeral)
{
    *ephemeral = 1;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_ino == 0)
        return mmap(NULL, len, PROT_READ, MAP_SHARED, fd, 0);
    for (int i = 0; i < T202_MAP_SLOTS; ++i) {
        struct t202_map_slot *s = &g_t202_maps[i];
        if (s->used && s->dev == st.st_dev && s->ino == st.st_ino && s->len == len) {
            s->age = ++g_t202_map_clock;
            *ephemeral = 0;
            return s->addr;
        }
    }
    void *addr = mmap(NULL, len, PROT_READ, MAP_SHARED, fd, 0);
    if (addr == MAP_FAILED) return addr;
    int held = dup(fd);
    if (held < 0) return addr;
    int slot = -1;
    for (int i = 0; i < T202_MAP_SLOTS; ++i) {
        if (!g_t202_maps[i].used) { slot = i; break; }
        if (slot < 0 || g_t202_maps[i].age < g_t202_maps[slot].age) slot = i;
    }
    struct t202_map_slot *s = &g_t202_maps[slot];
    if (s->used) {
        munmap(s->addr, s->len);
        close(s->fd);
    }
    s->dev = st.st_dev;
    s->ino = st.st_ino;
    s->fd = held;
    s->addr = addr;
    s->len = len;
    s->age = ++g_t202_map_clock;
    s->used = 1;
    *ephemeral = 0;
    return addr;
}

static void t202_map_release(void *addr, size_t len, int ephemeral)
{
    if (ephemeral && addr && addr != MAP_FAILED) munmap(addr, len);
}

static void (*g_real_mark_modified)(void *, int, int, int, int);
static void *g_rfb_screen;
static int g_skip_unused_rfb = -1;
static int g_skip_logged;

static int t203_rfb_client_count(void)
{
    typedef void *(*GetIterFn)(void *);
    typedef void *(*IterNextFn)(void *);
    typedef void (*ReleaseIterFn)(void *);
    static GetIterFn get_iter;
    static IterNextFn iter_next;
    static ReleaseIterFn release_iter;
    if (!get_iter) get_iter = (GetIterFn)dlsym(RTLD_NEXT, "rfbGetClientIterator");
    if (!iter_next) iter_next = (IterNextFn)dlsym(RTLD_NEXT, "rfbClientIteratorNext");
    if (!release_iter) release_iter = (ReleaseIterFn)dlsym(RTLD_NEXT, "rfbReleaseClientIterator");
    if (!get_iter || !iter_next || !release_iter || !g_rfb_screen) return -1;
    void *it = get_iter(g_rfb_screen);
    if (!it) return -1;
    int count = 0;
    while (iter_next(it)) ++count;
    release_iter(it);
    return count;
}

SHIM_API void rfbMarkRectAsModified(void *screen, int x1, int y1, int x2, int y2)
{
    if (!g_real_mark_modified) g_real_mark_modified = (void (*)(void *, int, int, int, int))dlsym(RTLD_NEXT, "rfbMarkRectAsModified");
    g_rfb_screen = screen;
    static int trace_mode = -1;
    if (trace_mode < 0) {
        const char *e = getenv("T203_TRACE_RFB");
        trace_mode = e && atoi(e) != 0;
    }
    long long t0 = t203_ns();
    if (trace_mode != 2 && g_real_mark_modified) g_real_mark_modified(screen, x1, y1, x2, y2);
    long long t1 = t203_ns();
    if (trace_mode != 0) {
        char tb[112];
        int tn = snprintf(tb, sizeof(tb), "M ns=%lld t0=%lld t1=%lld\n", t1 - t0, t0, t1);
        t203_write_log("/data/local/tmp/t202-vnc-timing.log", tb, tn);
    }
}

static void *t203_mirror_worker(void *unused)
{
    (void)unused;
    const char *nice_value = getenv("T203_MIRROR_NICE");
    if (nice_value) setpriority(PRIO_PROCESS, 0, atoi(nice_value));
    unsigned long seen = 0;
    pthread_mutex_lock(&g_mirror_lock);
    for (;;) {
        while (seen == g_mirror_gen) pthread_cond_wait(&g_mirror_wake, &g_mirror_lock);
        seen = g_mirror_gen;
        const unsigned char *src = g_mirror_src;
        const uint32_t pitch = g_mirror_pitch;
        const int sync_fd = g_mirror_sync_fd;
        pthread_mutex_unlock(&g_mirror_lock);
        for (uint32_t y = 0; y < T201_FB_H; ++y) {
            const uint32_t *srow = (const uint32_t *)(src + (size_t)y * pitch);
            uint32_t *drow = (uint32_t *)(g_fb_map + (size_t)y * g_fb_stride);
            uint32_t x = 0;
#if defined(__aarch64__)
            const uint32x4_t alpha = vdupq_n_u32(0xFF000000u);
            for (; x + 4u <= T201_FB_W; x += 4u) {
                uint8x16_t v = vld1q_u8((const uint8_t *)(srow + x));
                uint32x4_t w = vshrq_n_u32(vreinterpretq_u32_u8(vrev32q_u8(v)), 8);
                vst1q_u32(drow + x, vorrq_u32(w, alpha));
            }
#endif
            for (; x < T201_FB_W; ++x) {
                uint32_t v = srow[x];
                drow[x] = ((v & 0x000000FFu) << 16) | (v & 0x0000FF00u) | ((v >> 16) & 0x000000FFu) | 0xFF000000u;
            }
        }
#if defined(__aarch64__)
        __asm__ __volatile__("dsb sy" ::: "memory");
#endif
        if (sync_fd >= 0) {
            struct dma_buf_sync end_req;
            end_req.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
            (void)ioctl(sync_fd, DMA_BUF_IOCTL_SYNC, &end_req);
            close(sync_fd);
        }
        if (g_fb_frames++ == 0) LOGI("T201 fb mirror: first asynchronous NEON frame written to /dev/fb0");
        pthread_mutex_lock(&g_mirror_lock);
        g_mirror_busy = 0;
        pthread_cond_signal(&g_mirror_idle);
    }
    return NULL;
}

static void t203_frame_progress(unsigned long seq, const unsigned char *rgba, size_t total)
{
    static int scan_pixels = -1;
    if (scan_pixels < 0) {
        const char *e = getenv("T203_SCAN_PIXELS");
        scan_pixels = e && atoi(e) != 0;
    }
    if (seq > 24 && !scan_pixels) {
        if ((seq & 7u) != 0) return;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        char pb[160];
        int pn = snprintf(pb, sizeof(pb), "seq=%lu mono=%ld.%03ld nonzero_rgb=0 fb_frames=%lu fb_ok=%d scan=0\n",
                          seq, (long)ts.tv_sec, (long)(ts.tv_nsec / 1000000), g_direct_frames, g_fb_ok);
        t203_write_log("/data/local/tmp/t202-vnc-progress.log", pb, pn);
        return;
    }
    if (seq > 48 && (seq & 7u) != 0) return;
    uint32_t nonzero = 0;
    for (size_t i = 0; i + 3 < total; i += 4u)
        if (rgba[i] | rgba[i + 1] | rgba[i + 2]) nonzero++;
    struct timespec ts = {0, 0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    char buf[192];
    int n = snprintf(buf, sizeof(buf), "seq=%lu mono=%ld.%03ld nonzero_rgb=%u fb_frames=%lu fb_ok=%d\n",
                     seq, (long)ts.tv_sec, ts.tv_nsec / 1000000L, nonzero, g_fb_frames, g_fb_ok);
    if (n <= 0) return;
    if (n >= (int)sizeof(buf)) n = (int)sizeof(buf) - 1;
    int fd = open("/data/local/tmp/t202-vnc-progress.log", O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
    if (fd >= 0) {
        ssize_t ignored = write(fd, buf, (size_t)n);
        (void)ignored;
        close(fd);
    }
}

SHIM_API EGLImageKHR eglCreateImageKHR(void *dpy, void *ctx, unsigned int target, void *buffer, const int32_t *attribs)
{
    EglCreateImageFn real = real_create_sym();
    if (target != EGL_DMA_BUF_TARGET) {
        if (!real) return NULL;
        return real(dpy, ctx, target, buffer, attribs);
    }
    struct dma_desc d;
    if (parse_dma_attrs(attribs, &d) != 0 || normalize_dma_attrs(&d) != 0) {
        if (!g_error_logged) {
            g_error_logged = 1;
            log_dma_rejection(attribs, &d);
        }
        if (!real) return NULL;
        return real(dpy, ctx, target, buffer, attribs);
    }

    if (g_real_gpu_mode < 0) {
        const char *e = getenv("T203_REAL_GPU");
        g_real_gpu_mode = e && atoi(e) != 0;
    }
    if (g_real_gpu_mode) {
        if (!real) return NULL;
        int32_t normalized_attrs[] = {
            EGL_ATTR_WIDTH, (int32_t)d.width,
            EGL_ATTR_HEIGHT, (int32_t)d.height,
            EGL_ATTR_FOURCC, (int32_t)d.fourcc,
            EGL_ATTR_PLANE0_FD, d.fd,
            EGL_ATTR_PLANE0_OFFSET, d.offset,
            EGL_ATTR_PLANE0_PITCH, (int32_t)d.pitch,
            EGL_ATTR_NONE, 0
        };
        long long t0 = t203_ns();
        EGLImageKHR image = real(dpy, ctx, target, buffer, normalized_attrs);
        long long t1 = t203_ns();
        if (!g_real_gpu_logged) {
            g_real_gpu_logged = 1;
            if (image) LOGI("T203 real vendor eglCreateImageKHR OK image=%p %llu us", image, (unsigned long long)((t1 - t0) / 1000));
            else LOGE("T203 real vendor eglCreateImageKHR returned NULL after %llu us", (unsigned long long)((t1 - t0) / 1000));
        }
        return image;
    }

    pthread_mutex_lock(&g_lock);
    if (!real) {
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }
    if (!g_verbose_once) {
        g_verbose_once = 1;
        LOGI("DMA-BUF request: %ux%u fourcc=0x%08x fd=%d offset=%d pitch=%u (CPU-readable Redroid buffer)",
             d.width, d.height, d.fourcc, d.fd, d.offset, d.pitch);
    }
    if (g_mode == MODE_UNSET) {
        const char *requested = getenv("VNC_SHIM_MODE");
        int want = MODE_DIRECT;
        if (requested && strcmp(requested, "ahb") == 0) want = MODE_AHB;
        else if (requested && strcmp(requested, "auto") == 0) want = MODE_AHB;
        else if (requested && strcmp(requested, "direct") != 0) LOGW("unknown VNC_SHIM_MODE, using direct CPU readback");
        if (want == MODE_AHB && setup_ahb_locked(dpy, ctx, d.width, d.height) == 0) {
            g_mode = MODE_AHB;
        } else if (requested && strcmp(requested, "ahb") == 0) {
            g_mode = MODE_FAILED;
            LOGE("AHB backend requested but setup failed; no CPU fallback in ahb mode");
        } else {
            if (want == MODE_AHB) LOGW("AHB setup failed in auto mode; falling back to direct CPU readback");
            g_mode = MODE_DIRECT;
            LOGI("direct CPU backend selected: vendor RFB buffer receives source rows; dummy GPU draw skipped");
        }
    }
    if (g_mode == MODE_FAILED) {
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }

    long long tw0 = t203_ns();
    const size_t map_len = (size_t)d.offset + (size_t)d.pitch * d.height;
    int ephemeral = 1;
    void *map = t202_map_acquire(d.fd, map_len, &ephemeral);
    long long tw1 = t203_ns();
    if (map == MAP_FAILED) {
        LOG_ERROR_ONCE("mmap of vendor pixel fd failed errno=%d", errno);
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }
    const unsigned char *src = (const unsigned char *)map + d.offset;
    long long ts0 = t203_ns();
    struct dma_buf_sync sync_req;
    sync_req.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ;
    int sync_started = ioctl(d.fd, DMA_BUF_IOCTL_SYNC, &sync_req) == 0;
    long long ts1 = t203_ns();

    if (g_mode == MODE_AHB) {
        if ((d.width != g_ahb_w || d.height != g_ahb_h) || copy_to_ahb_locked(src, d.width, d.height, d.pitch) != 0) {
            if (d.width != g_ahb_w || d.height != g_ahb_h) LOGE("geometry changed after AHB cache creation: %ux%u", d.width, d.height);
            if (sync_started) { sync_req.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ; (void)ioctl(d.fd, DMA_BUF_IOCTL_SYNC, &sync_req); }
            t202_map_release(map, map_len, ephemeral);
            pthread_mutex_unlock(&g_lock);
            return NULL;
        }
        if (sync_started) { sync_req.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ; (void)ioctl(d.fd, DMA_BUF_IOCTL_SYNC, &sync_req); }
        t202_map_release(map, map_len, ephemeral);
        EGLImageKHR image = g_ahb_image;
        if (g_ahb_frames++ == 0) LOGI("first frame copied to cached AHB; returning real ANGLE EGLImage");
        pthread_mutex_unlock(&g_lock);
        return image;
    }

    if (g_defer_to_rfb < 0) {
        const char *e = getenv("T203_DEFER_RFB");
        g_defer_to_rfb = e && atoi(e) != 0;
        e = getenv("T203_ASYNC_MIRROR");
        g_async_mirror = e && atoi(e) != 0;
    }
    if (g_defer_to_rfb && g_async_mirror && !g_mirror_started) {
        if (!g_fb_tried) t201_fb_init_locked();
        if (g_fb_ok && g_fb_map && pthread_create(&g_mirror_thread, NULL, t203_mirror_worker, NULL) == 0) {
            g_mirror_started = 1;
            LOGI("T203 asynchronous framebuffer mirror worker started");
        }
    }
    static int nice_applied;
    if (!nice_applied) {
        nice_applied = 1;
        const char *e = getenv("T203_NICE");
        if (e && atoi(e) != 0) {
            errno = 0;
            int rc = setpriority(PRIO_PROCESS, 0, atoi(e));
            LOGI("T203 capture thread priority request nice=%d rc=%d errno=%d", atoi(e), rc, errno);
        }
    }
    if (g_defer_to_rfb) {
        if (g_deferred_src) {
            if (g_deferred_sync_fd >= 0) {
                sync_req.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
                (void)ioctl(g_deferred_sync_fd, DMA_BUF_IOCTL_SYNC, &sync_req);
                close(g_deferred_sync_fd);
            }
            t202_map_release(g_deferred_map, g_deferred_map_len, g_deferred_ephemeral);
            g_deferred_sync_fd = -1;
            g_deferred_src = NULL;
        }
        g_deferred_sync_fd = sync_started ? dup(d.fd) : -1;
        if (sync_started && g_deferred_sync_fd < 0) {
            sync_req.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
            (void)ioctl(d.fd, DMA_BUF_IOCTL_SYNC, &sync_req);
        }
        g_deferred_src = src;
        g_deferred_w = d.width;
        g_deferred_h = d.height;
        g_deferred_pitch = d.pitch;
        g_deferred_seq = g_direct_frames;
        g_deferred_map = map;
        g_deferred_map_len = map_len;
        g_deferred_ephemeral = ephemeral;
        long long tw4 = t203_ns();
        long long tw5 = tw4;
        if (g_deferred_seq <= 48 || (g_deferred_seq & 7u) == 0) {
            char tb[192];
            int tn = snprintf(tb, sizeof(tb), "F seq=%lu mmap=%lld sync=%lld copy=%lld usync=%lld prog=%lld fb=%lld unmap=%lld total=%lld sstat=%d t0=%lld t1=%lld\n", g_deferred_seq,
                              (tw1 - tw0) / 1000, (ts1 - tw1) / 1000, 0LL, 0LL, 0LL,
                              0LL, (tw5 - tw4) / 1000, (tw5 - tw0) / 1000, sync_started, tw0, tw5);
            t203_write_log("/data/local/tmp/t202-vnc-timing.log", tb, tn);
        }
        if (g_direct_frames++ == 0) LOGI("first frame deferred zero-intermediate (%ux%u, pitch=%u); copied directly into RFB pixels", d.width, d.height, d.pitch);
        pthread_mutex_unlock(&g_lock);
        return (EGLImageKHR)&g_direct_cookie;
    }

    const size_t needed = (size_t)d.width * d.height * 4u;
    if (needed != g_frame_bytes || !g_frame) {
        free(g_frame);
        g_frame = (unsigned char *)malloc(needed);
        g_frame_bytes = g_frame ? needed : 0;
        g_frame_w = g_frame ? d.width : 0;
        g_frame_h = g_frame ? d.height : 0;
    }
    if (!g_frame) {
        LOG_ERROR_ONCE("malloc of CPU frame failed bytes=%d errno=%d", (int)needed, errno);
        if (sync_started) { sync_req.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ; (void)ioctl(d.fd, DMA_BUF_IOCTL_SYNC, &sync_req); }
        t202_map_release(map, map_len, ephemeral);
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }
    if (!g_fb_tried) t201_fb_init_locked();
    t202_copy_frame_ex(src, g_frame, d.width, d.pitch, d.height, 1);
    long long tw2 = t203_ns();
    if (sync_started) { sync_req.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ; (void)ioctl(d.fd, DMA_BUF_IOCTL_SYNC, &sync_req); }
    long long ts2 = t203_ns();
    unsigned long seq = g_direct_frames;
    t203_frame_progress(seq, g_frame, (size_t)d.width * d.height * 4u);
    long long tw3 = t203_ns();
#ifdef T203_FRAME_DEBUG
    if (seq == 24 || seq == 88 || seq == 96 || seq == 104 || seq == 112 || seq == 120 ||
        seq == 128 || seq == 144 || seq == 160 || seq == 176)
        t202_dump_frame_locked(g_frame, d.width, d.height, seq);
#endif
    if (g_fb_ok && g_fb_map && d.width == T201_FB_W && d.height == T201_FB_H) {
#if defined(__aarch64__)
        __asm__ __volatile__("dsb sy" ::: "memory");
#endif
        if (g_fb_frames++ == 0) LOGI("T201 fb mirror: first parallel frame written to /dev/fb0");
    }
    long long tw4 = t203_ns();
    t202_map_release(map, map_len, ephemeral);
    long long tw5 = t203_ns();
    if (seq <= 48 || (seq & 7u) == 0) {
        char tb[192];
        int tn = snprintf(tb, sizeof(tb), "F seq=%lu mmap=%lld sync=%lld copy=%lld usync=%lld prog=%lld fb=%lld unmap=%lld total=%lld sstat=%d t0=%lld t1=%lld\n", seq,
                          (tw1 - tw0) / 1000, (ts1 - tw1) / 1000, (tw2 - ts1) / 1000,
                          (ts2 - tw2) / 1000, (tw3 - ts2) / 1000,
                          (tw4 - tw3) / 1000, (tw5 - tw4) / 1000, (tw5 - tw0) / 1000, sync_started, tw0, tw5);
        t203_write_log("/data/local/tmp/t202-vnc-timing.log", tb, tn);
    }
    if (g_direct_frames++ == 0) LOGI("first frame copied CPU-side (%ux%u, pitch=%u); vendor draw bypassed, input/RFB unchanged", d.width, d.height, d.pitch);
    pthread_mutex_unlock(&g_lock);
    return (EGLImageKHR)&g_direct_cookie;
}

SHIM_API void glEGLImageTargetTexture2DOES(unsigned int target, void *image)
{
    (void)target;
    if (image == (EGLImageKHR)&g_direct_cookie) {
        t_direct_active = 1;
        return;
    }
    GlTargetTextureFn real = real_target_sym();
    if (real) real(target, image);
}

SHIM_API void glDrawArrays(unsigned int mode, int first, int count)
{
    if (t_direct_active && mode == 5u && first == 0 && count == 4) return;
    GlDrawArraysFn real = real_draw_sym();
    if (real) real(mode, first, count);
}

SHIM_API unsigned int glGetError(void)
{
    GlGetErrorFn real = real_get_error_sym();
    if (!real) return 0;
    if (!t_direct_active) return real();
    /* The vendor checks errors around its dummy textured draw. Drain any errors
       from the unused external texture and report the CPU copy as successful. */
    for (int i = 0; i < 16 && real() != 0; ++i) {}
    return 0;
}

SHIM_API void glReadPixels(int x, int y, int width, int height, unsigned int format, unsigned int type, void *pixels)
{
    if (!t_direct_active) {
        GlReadPixelsFn real = real_read_sym();
        long long tr0 = t203_ns();
        if (real) real(x, y, width, height, format, type, pixels);
        long long trg = t203_ns();
        if (g_real_gpu_mode > 0 && pixels && format == GL_RGBA && type == GL_UNSIGNED_BYTE && x == 0 && y == 0 && width > 0 && height > 0) {
            pthread_mutex_lock(&g_lock);
            if (!g_fb_tried) t201_fb_init_locked();
            t202_copy_frame_ex((const unsigned char *)pixels, (unsigned char *)pixels, (uint32_t)width, (uint32_t)width * 4u, (uint32_t)height, 1);
            if (g_fb_ok && g_fb_map && width == (int)T201_FB_W && height == (int)T201_FB_H) {
#if defined(__aarch64__)
                __asm__ __volatile__("dsb sy" ::: "memory");
#endif
                if (g_fb_frames++ == 0) LOGI("T201 fb mirror: first real-GPU frame written to /dev/fb0");
            }
            long long tr1 = t203_ns();
            pthread_mutex_unlock(&g_lock);
            char tb[176];
            int tn = snprintf(tb, sizeof(tb), "R pid=%d real=1 x=%d y=%d w=%d h=%d bytes=%lld ns=%lld gpu_ns=%lld t0=%lld t1=%lld\n",
                              (int)getpid(), x, y, width, height, (long long)width * height * 4LL, tr1 - tr0, trg - tr0, tr0, tr1);
            t203_write_log("/data/local/tmp/t202-vnc-timing.log", tb, tn);
        }
        return;
    }
    t_direct_active = 0;
    if (!pixels || format != GL_RGBA || type != GL_UNSIGNED_BYTE || x < 0 || y < 0 || width <= 0 || height <= 0) {
        LOG_ERROR_ONCE("unexpected direct glReadPixels arguments format=%d type=%d", (int)format, (int)type);
        return;
    }
    pthread_mutex_lock(&g_lock);
    long long tr0 = t203_ns();
    unsigned char *dst = (unsigned char *)pixels;
    if (g_deferred_src) {
        const int async_mirror = g_async_mirror && g_mirror_started && g_fb_ok && g_fb_map && g_deferred_w == T201_FB_W && g_deferred_h == T201_FB_H;
        int copied_ok = 0;
        if (width != (int)g_deferred_w || height != (int)g_deferred_h || x != 0 || y != 0) {
            LOG_ERROR_ONCE("deferred source geometry mismatch got %dx%d expected %ux%u", width, height, g_deferred_w, g_deferred_h);
        } else {
            if (!g_fb_tried) t201_fb_init_locked();
            if (g_skip_unused_rfb < 0) {
                const char *e = getenv("T203_SKIP_NO_CLIENT");
                g_skip_unused_rfb = e && atoi(e) != 0;
            }
            int skip_pixels = 0;
            if (async_mirror && g_skip_unused_rfb) {
                const int clients = t203_rfb_client_count();
                if (clients == 0) {
                    skip_pixels = 1;
                    if (!g_skip_logged) { g_skip_logged = 1; LOGI("T203 zero VNC clients: skipping unused RFB pixel buffer copy; physical mirror remains active"); }
                }
            }
            if (!skip_pixels) {
                t202_copy_frame_ex(g_deferred_src, dst, g_deferred_w, g_deferred_pitch, g_deferred_h, async_mirror ? 0 : 1);
                copied_ok = 1;
            } else {
                copied_ok = 1;
            }
            if (!async_mirror && g_fb_ok && g_fb_map && g_deferred_w == T201_FB_W && g_deferred_h == T201_FB_H) {
#if defined(__aarch64__)
                __asm__ __volatile__("dsb sy" ::: "memory");
#endif
                if (g_fb_frames++ == 0) LOGI("T201 fb mirror: first deferred frame written to /dev/fb0");
            }
        }
        if (async_mirror && copied_ok) {
            pthread_mutex_lock(&g_mirror_lock);
            while (g_mirror_busy) pthread_cond_wait(&g_mirror_idle, &g_mirror_lock);
            g_mirror_src = g_deferred_src;
            g_mirror_pitch = g_deferred_pitch;
            g_mirror_sync_fd = g_deferred_sync_fd;
            g_deferred_sync_fd = -1;
            g_mirror_busy = 1;
            ++g_mirror_gen;
            pthread_cond_signal(&g_mirror_wake);
            pthread_mutex_unlock(&g_mirror_lock);
            g_deferred_src = NULL;
        } else {
            if (g_deferred_sync_fd >= 0) {
                struct dma_buf_sync end_req;
                end_req.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
                (void)ioctl(g_deferred_sync_fd, DMA_BUF_IOCTL_SYNC, &end_req);
                close(g_deferred_sync_fd);
                g_deferred_sync_fd = -1;
            }
            t202_map_release(g_deferred_map, g_deferred_map_len, g_deferred_ephemeral);
            g_deferred_src = NULL;
        }
        long long tr1 = t203_ns();
        pthread_mutex_unlock(&g_lock);
        static int stats_enabled = -1;
        static unsigned long stats_count, stats_prev_count;
        static long long stats_prev_ns, stats_sum_ns;
        if (stats_enabled < 0) {
            const char *e = getenv("T203_STATS");
            stats_enabled = e && atoi(e) != 0;
        }
        if (stats_enabled) {
            ++stats_count;
            stats_sum_ns += tr1 - tr0;
            if (!stats_prev_ns) stats_prev_ns = tr1;
            const unsigned long span = stats_count - stats_prev_count;
            if (span >= 120) {
                const long long dt = tr1 - stats_prev_ns;
                char sb[176];
                int sn = snprintf(sb, sizeof(sb), "S frames=%lu elapsed_ms=%lld fps_milli=%lld avg_copy_us=%lld t1=%lld\n",
                                  stats_count, dt / 1000000LL, dt > 0 ? (long long)(span * 1000000000000LL / (unsigned long long)dt) : 0LL,
                                  stats_sum_ns / (long long)span / 1000LL, tr1);
                if (sn > 0) {
                    int fd = open("/data/local/tmp/t202-vnc-stats.log", O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
                    if (fd >= 0) { ssize_t ignored = write(fd, sb, (size_t)sn); (void)ignored; close(fd); }
                }
                stats_prev_ns = tr1;
                stats_prev_count = stats_count;
                stats_sum_ns = 0;
            }
        }
        char tb[176];
        int tn = snprintf(tb, sizeof(tb), "R pid=%d seq=%lu deferred=1 x=%d y=%d w=%d h=%d bytes=%lld ns=%lld t0=%lld t1=%lld\n",
                          (int)getpid(), g_deferred_seq, x, y, width, height, (long long)width * height * 4LL, tr1 - tr0, tr0, tr1);
        t203_write_log("/data/local/tmp/t202-vnc-timing.log", tb, tn);
        return;
    }
    if (!g_frame || x > (int)g_frame_w || y > (int)g_frame_h || width > (int)g_frame_w - x || height > (int)g_frame_h - y) {
        pthread_mutex_unlock(&g_lock);
        LOG_ERROR_ONCE("direct glReadPixels rectangle outside cached frame width=%d height=%d", width, height);
        return;
    }
    if (x == 0 && y == 0 && width == (int)g_frame_w && height == (int)g_frame_h) {
        t202_copy_frame(g_frame, dst, (uint32_t)width, (uint32_t)width * 4u, (uint32_t)height);
    } else {
        for (int r = 0; r < height; ++r) {
            memcpy(dst + (size_t)r * width * 4u, g_frame + ((size_t)(y + r) * g_frame_w + x) * 4u, (size_t)width * 4u);
        }
    }
    long long tr1 = t203_ns();
    pthread_mutex_unlock(&g_lock);
    {
        char tb[160];
        int tn = snprintf(tb, sizeof(tb), "R pid=%d x=%d y=%d w=%d h=%d bytes=%lld ns=%lld t0=%lld t1=%lld\n",
                          (int)getpid(), x, y, width, height, (long long)width * height * 4LL, tr1 - tr0, tr0, tr1);
        t203_write_log("/data/local/tmp/t202-vnc-timing.log", tb, tn);
    }
}

#ifdef VNC_SHIM_HOST_TEST
/* Test-only reset; never exported by the target build. */
void host_shim_reset(void)
{
    pthread_mutex_lock(&g_lock);
    if (g_ahb) { g_ahb_api.release(g_ahb); g_ahb = NULL; }
    g_ahb_image = NULL;
    g_ahb_w = g_ahb_h = 0;
    free(g_frame);
    g_frame = NULL;
    g_frame_bytes = 0;
    g_frame_w = g_frame_h = 0;
    g_mode = MODE_UNSET;
    g_verbose_once = 0;
    g_direct_frames = g_ahb_frames = 0;
    g_error_logged = 0;
    t_direct_active = 0;
    pthread_mutex_unlock(&g_lock);
}
#endif
