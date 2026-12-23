#include <hardware/gralloc.h>
#include <hwc2onfbadapter/HWC2OnFbAdapter.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <unistd.h>

using android::HWC2OnFbAdapter;
static_assert(sizeof(HWC2OnFbAdapter) == 504, "Bliss ARM64 composer adapter ABI");
static int kmsg;

[[noreturn]] static void fail(int line, const char *what, int rc)
{
    dprintf(kmsg, "<3>DAND-HWC: FAIL line=%d rc=%d errno=%d %s\n", line, rc, errno, what);
    reboot(RB_POWER_OFF);
    _exit(2);
}

#define check(expr) do { if (!(expr)) fail(__LINE__, #expr, -1); } while (0)
#define ok(expr) do { int result = (expr); if (result) fail(__LINE__, #expr, result); } while (0)
#define fn(name) function<HWC2_PFN_##name>(dev, HWC2_FUNCTION_##name)

template<typename F> static F function(hwc2_device_t *device, int32_t name)
{
    auto f = device->getFunction(device, name);
    check(f);
    return reinterpret_cast<F>(f);
}

static void fill(gralloc_module_t *module, buffer_handle_t h, int stride, unsigned frame)
{
    void *buf = nullptr;
    ok(module->lock(module, h, GRALLOC_USAGE_SW_WRITE_OFTEN, 0, 0, 720, 1600, &buf));
    memset(buf, 0x21, stride * 1600 * 4);
    for (unsigned y = 0; y < 1600; ++y) {
        for (unsigned x = 0; x < 720; ++x) {
            auto *p = static_cast<uint8_t *>(buf) + (y * stride + x) * 4;
            p[0] = (x ^ y ^ 0xa7) + 1 - frame;
            p[1] = 5*x + y + 23;
            p[2] = x + 3*y + 17;
            p[3] = 255;
        }
    }
    ok(module->unlock(module, h));
}

static void verify(unsigned frame)
{
    int fd = open("/dev/graphics/fb0", O_RDONLY | O_CLOEXEC);
    check(fd >= 0);
    auto *fb = static_cast<volatile uint8_t *>(mmap(nullptr, 4710400, PROT_READ, MAP_SHARED, fd, 0));
    check(fb != MAP_FAILED);
    for (unsigned y = 0; y < 1600; ++y) {
        const auto *row = fb + y * 2944;
        for (unsigned x = 0; x < 720; ++x) {
            const auto *v = row + x * 4;
            check(v[0] == uint8_t(x + 3*y + 17) && v[1] == uint8_t(5*x + y + 23) &&
                  v[2] == uint8_t((x ^ y ^ 0xa7) + 1 - frame) && v[3] == 255);
        }
        for (unsigned x = 2880; x < 2944; ++x) check(row[x] == 0x5a);
    }
    ok(munmap(const_cast<uint8_t *>(fb), 4710400));
    ok(close(fd));
}

static void exercise(gralloc_module_t *module, framebuffer_device_t *fb)
{
    alignas(HWC2OnFbAdapter) unsigned char storage[sizeof(HWC2OnFbAdapter)];
    hwc2_device_t *dev = new (storage) HWC2OnFbAdapter(fb);
    const hwc2_display_t id = 0;
    uint32_t n = 1;
    hwc2_config_t cfg = 42;
    ok(fn(GET_DISPLAY_CONFIGS)(dev, id, &n, &cfg));
    check(n == 1 && cfg == 0);
    int32_t w, h, period;
    ok(fn(GET_DISPLAY_ATTRIBUTE)(dev, id, cfg, HWC2_ATTRIBUTE_WIDTH, &w));
    ok(fn(GET_DISPLAY_ATTRIBUTE)(dev, id, cfg, HWC2_ATTRIBUTE_HEIGHT, &h));
    ok(fn(GET_DISPLAY_ATTRIBUTE)(dev, id, cfg, HWC2_ATTRIBUTE_VSYNC_PERIOD, &period));
    check(w == 720 && h == 1600 && period > 16000000 && period < 17000000);
    dprintf(kmsg, "<5>DAND-HWC: config=%u width=%d height=%d period_ns=%d\n", cfg, w, h, period);
    auto supports = fn(GET_CLIENT_TARGET_SUPPORT);
    ok(supports(dev, id, w, h, HAL_PIXEL_FORMAT_RGBA_8888, HAL_DATASPACE_UNKNOWN));
    check(supports(dev, id, w - 1, h, HAL_PIXEL_FORMAT_RGBA_8888, HAL_DATASPACE_UNKNOWN) == HWC2_ERROR_UNSUPPORTED);
    check(supports(dev, id, w, h, HAL_PIXEL_FORMAT_BGRA_8888, HAL_DATASPACE_UNKNOWN) == HWC2_ERROR_UNSUPPORTED);
    check(supports(dev, id, w, h, HAL_PIXEL_FORMAT_RGBA_8888, HAL_DATASPACE_V0_SRGB) == HWC2_ERROR_UNSUPPORTED);
    hwc2_layer_t layer;
    ok(fn(CREATE_LAYER)(dev, id, &layer));
    ok(fn(SET_LAYER_COMPOSITION_TYPE)(dev, id, layer, HWC2_COMPOSITION_DEVICE));
    int32_t fence = -2;
    auto present = fn(PRESENT_DISPLAY);
    check(present(dev, id, &fence) == HWC2_ERROR_NOT_VALIDATED);
    uint32_t changes = 0, requests = 0;
    auto validate = fn(VALIDATE_DISPLAY);
    check(validate(dev, id, &changes, &requests) == HWC2_ERROR_HAS_CHANGES);
    check(changes == 1 && requests == 0);
    int32_t type = -1;
    hwc2_layer_t changed;
    ok(fn(GET_CHANGED_COMPOSITION_TYPES)(dev, id, &changes, &changed, &type));
    check(changed == layer && type == HWC2_COMPOSITION_CLIENT);
    ok(fn(ACCEPT_DISPLAY_CHANGES)(dev, id));
    dprintf(kmsg, "<5>DAND-HWC: DEVICE requested, CLIENT required and accepted\n");
    alloc_device_t *gpu = nullptr;
    ok(gralloc_open(&module->common, &gpu));
    const int usage = GRALLOC_USAGE_HW_FB | GRALLOC_USAGE_HW_RENDER | GRALLOC_USAGE_HW_COMPOSER;
    const hwc_region_t damage{0, nullptr};
    for (unsigned frame = 0; frame < 2; ++frame) {
        if (frame) {
            ok(validate(dev, id, &changes, &requests));
            check(!changes && !requests);
        }
        int stride = 0;
        buffer_handle_t target = nullptr;
        ok(gpu->alloc(gpu, w, h, HAL_PIXEL_FORMAT_RGBA_8888, usage, &target, &stride));
        check(stride == 768);
        fill(module, target, stride, frame);
        ok(fn(SET_CLIENT_TARGET)(dev, id, target, -1, HAL_DATASPACE_UNKNOWN, damage));
        fence = -2;
        ok(present(dev, id, &fence));
        check(fence == -1);
        verify(frame);
        ok(gpu->free(gpu, target));
        dprintf(kmsg, "<5>DAND-HWC: present=%u screen_exact=1 release=%d\n", frame, fence);
    }
    ok(fn(DESTROY_LAYER)(dev, id, layer));
    ok(gralloc_close(gpu));
    ok(dev->common.close(&dev->common));
}

int main(int argc, char **argv)
{
    if (argc != 2 || getpid() != 1 || access("/sys/firmware/devicetree/base/t96-virt-only", F_OK) ||
        (strcmp(argv[1], "pixels") && strcmp(argv[1], "missing"))) return 94;
    kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    check(kmsg >= 0);
    void *so = dlopen("/vendor/lib64/hw/gralloc.dandelion.so", RTLD_NOW | RTLD_LOCAL);
    if (!so) fail(__LINE__, dlerror(), -1);
    auto *m = static_cast<gralloc_module_t *>(dlsym(so, HAL_MODULE_INFO_SYM_AS_STR));
    check(m && m->common.tag == HARDWARE_MODULE_TAG && !strcmp(m->common.id, "gralloc"));
    dprintf(kmsg, "<5>DAND-HWC: dynamic gralloc HMI %s\n", m->common.name);
    framebuffer_device_t *fb = nullptr;
    int rc = framebuffer_open(&m->common, &fb);
    if (!strcmp(argv[1], "pixels")) {
        ok(rc);
        exercise(m,fb);
    } else check(rc == -ENOENT && !fb);
    ok(dlclose(so));
    dprintf(kmsg, "<5>DAND-HWC: PASS %s\n", argv[1]);
    reboot(RB_POWER_OFF);
    return 93;
}
