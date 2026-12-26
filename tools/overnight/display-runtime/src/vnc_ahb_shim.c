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
#include <unistd.h>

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

    const size_t map_len = (size_t)d.offset + (size_t)d.pitch * d.height;
    void *map = mmap(NULL, map_len, PROT_READ, MAP_SHARED, d.fd, 0);
    if (map == MAP_FAILED) {
        LOG_ERROR_ONCE("mmap of vendor pixel fd failed errno=%d", errno);
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }
    const unsigned char *src = (const unsigned char *)map + d.offset;

    if (g_mode == MODE_AHB) {
        if ((d.width != g_ahb_w || d.height != g_ahb_h) || copy_to_ahb_locked(src, d.width, d.height, d.pitch) != 0) {
            if (d.width != g_ahb_w || d.height != g_ahb_h) LOGE("geometry changed after AHB cache creation: %ux%u", d.width, d.height);
            munmap(map, map_len);
            pthread_mutex_unlock(&g_lock);
            return NULL;
        }
        munmap(map, map_len);
        EGLImageKHR image = g_ahb_image;
        if (g_ahb_frames++ == 0) LOGI("first frame copied to cached AHB; returning real ANGLE EGLImage");
        pthread_mutex_unlock(&g_lock);
        return image;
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
        munmap(map, map_len);
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }
    const size_t row = (size_t)d.width * 4u;
    for (uint32_t y = 0; y < d.height; ++y) memcpy(g_frame + (size_t)y * row, src + (size_t)y * d.pitch, row);
    munmap(map, map_len);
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
        if (real) real(x, y, width, height, format, type, pixels);
        return;
    }
    t_direct_active = 0;
    if (!pixels || format != GL_RGBA || type != GL_UNSIGNED_BYTE || x < 0 || y < 0 || width <= 0 || height <= 0) {
        LOG_ERROR_ONCE("unexpected direct glReadPixels arguments format=%d type=%d", (int)format, (int)type);
        return;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_frame || x > (int)g_frame_w || y > (int)g_frame_h || width > (int)g_frame_w - x || height > (int)g_frame_h - y) {
        pthread_mutex_unlock(&g_lock);
        LOG_ERROR_ONCE("direct glReadPixels rectangle outside cached frame width=%d height=%d", width, height);
        return;
    }
    unsigned char *dst = (unsigned char *)pixels;
    for (int r = 0; r < height; ++r) {
        memcpy(dst + (size_t)r * width * 4u, g_frame + ((size_t)(y + r) * g_frame_w + x) * 4u, (size_t)width * 4u);
    }
    pthread_mutex_unlock(&g_lock);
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
