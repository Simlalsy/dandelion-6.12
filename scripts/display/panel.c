#define _GNU_SOURCE
#include "display.h"
#include "fbdev.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

struct panel {
    framebuffer_device_t device;
    int fd;
    pthread_mutex_t posting;
    uint8_t pixels[FB_VISIBLE_BYTES];
};

static int close_panel(hw_device_t *device)
{
    struct panel *p = (struct panel *)device;
    pthread_mutex_destroy(&p->posting);
    int rc = close(p->fd);
    free(p);
    return rc < 0 ? -errno : 0;
}

static int post(framebuffer_device_t *device, buffer_handle_t buffer)
{
    struct panel *p = (struct panel *)device;
    int stride, format;
    int rc = dand_target(buffer, &stride, &format);
    if (rc) return rc;
    gralloc_module_t *m = &HAL_MODULE_INFO_SYM;
    pthread_mutex_lock(&p->posting);
    void *address;
    rc = m->lock(m, buffer, GRALLOC_USAGE_SW_READ_OFTEN, 0, 0, FB_WIDTH, FB_HEIGHT, &address);
    if (!rc) {
        const unsigned r = format == HAL_PIXEL_FORMAT_BGRA_8888 ? 2 : 0;
        for (unsigned y = 0; y < FB_HEIGHT; y++) {
            const uint8_t *src = (const uint8_t *)address + (size_t)y * stride * 4;
            uint8_t *dst = p->pixels + y * FB_VISIBLE_ROW_BYTES;
            for (unsigned x = 0; x < FB_WIDTH; x++, src += 4, dst += 4) {
                dst[0] = src[2 - r];
                dst[1] = src[1];
                dst[2] = src[r];
                dst[3] = 255;
            }
        }
        rc = m->unlock(m, buffer);
        if (!rc && fbdev_write_frame_pwrite(p->fd, p->pixels)) rc = -errno;
    }
    pthread_mutex_unlock(&p->posting);
    return rc;
}

static int interval(framebuffer_device_t *device, int value)
{
    return device && value == 1 ? 0 : -EINVAL;
}

int dand_open_fb(const hw_module_t *module, hw_device_t **out)
{
    int fd = open("/dev/graphics/fb0", O_RDWR | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return -errno;
    struct stat st;
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    if (fstat(fd, &st) || !S_ISCHR(st.st_mode) || major(st.st_rdev) != 29 || minor(st.st_rdev) != 0 ||
        ioctl(fd, FBIOGET_FSCREENINFO, &fix) || ioctl(fd, FBIOGET_VSCREENINFO, &var) ||
        memcmp(fix.id, "simple", sizeof("simple")) || fix.mmio_len || fix.smem_len != FB_TOTAL_BYTES ||
        fb_geometry_validate(&fix, &var, NULL, 0)) {
        close(fd);
        return -ENODEV;
    }
    struct panel *p = malloc(sizeof(*p));
    if (!p) {
        close(fd);
        return -ENOMEM;
    }
    const framebuffer_device_t fb = {
        .common = { .tag = HARDWARE_DEVICE_TAG, .version = HARDWARE_DEVICE_API_VERSION(1, 0),
                    .module = (hw_module_t *)module, .close = close_panel },
        .width = FB_WIDTH, .height = FB_HEIGHT, .stride = FB_STRIDE / 4,
        .format = HAL_PIXEL_FORMAT_RGBA_8888, .xdpi = 320, .ydpi = 320, .fps = 60.89f,
        .minSwapInterval = 1, .maxSwapInterval = 1, .numFramebuffers = 1,
        .post = post, .setSwapInterval = interval,
    };
    memcpy(&p->device, &fb, sizeof(fb));
    p->fd = fd;
    int rc = pthread_mutex_init(&p->posting, NULL);
    if (rc) {
        close(fd);
        free(p);
        return -rc;
    }
    *out = &p->device.common;
    return 0;
}
