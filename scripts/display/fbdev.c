#define _GNU_SOURCE
#include "fbdev.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

const char *fb_write_mode_name(fb_write_mode_t mode)
{
    switch (mode) {
    case FB_WRITE_MODE_PWRITE:
        return "pwrite";
    case FB_WRITE_MODE_MMAP:
        return "mmap";
    default:
        return "invalid";
    }
}

static void set_error(char *err, size_t err_size, const char *message)
{
    if (err != NULL && err_size > 0u) {
        (void)snprintf(err, err_size, "%s", message);
    }
}

static int field_error(char *err, size_t err_size, const char *message)
{
    set_error(err, err_size, message);
    return -1;
}

int fb_geometry_validate(const struct fb_fix_screeninfo *fix,
                         const struct fb_var_screeninfo *var,
                         char *err, size_t err_size)
{
    if (fix == NULL || var == NULL) {
        return field_error(err, err_size, "null geometry pointer");
    }
    if (fix->type != FB_TYPE_PACKED_PIXELS) {
        return field_error(err, err_size, "fixed.type is not FB_TYPE_PACKED_PIXELS");
    }
    if (fix->visual != FB_VISUAL_TRUECOLOR) {
        return field_error(err, err_size, "fixed.visual is not FB_VISUAL_TRUECOLOR");
    }
    if (fix->line_length != FB_STRIDE) {
        return field_error(err, err_size, "fixed.line_length is not 2944");
    }
    if (fix->smem_len < FB_TOTAL_BYTES) {
        return field_error(err, err_size, "fixed.smem_len is smaller than 4710400");
    }
    if (var->xres != FB_WIDTH || var->yres != FB_HEIGHT) {
        return field_error(err, err_size, "var active geometry is not 720x1600");
    }
    if (var->xres_virtual != FB_WIDTH || var->yres_virtual != FB_HEIGHT) {
        return field_error(err, err_size, "var virtual geometry is not 720x1600");
    }
    if (var->xoffset != 0u || var->yoffset != 0u) {
        return field_error(err, err_size, "var xoffset/yoffset are not zero");
    }
    if (var->bits_per_pixel != 32u) {
        return field_error(err, err_size, "var.bits_per_pixel is not 32");
    }
    if (var->grayscale != 0u || var->nonstd != 0u || var->rotate != 0u) {
        return field_error(err, err_size, "var grayscale/nonstd/rotate is not zero");
    }
    if (var->red.offset != 16u || var->red.length != 8u || var->red.msb_right != 0u ||
        var->green.offset != 8u || var->green.length != 8u || var->green.msb_right != 0u ||
        var->blue.offset != 0u || var->blue.length != 8u || var->blue.msb_right != 0u ||
        var->transp.offset != 24u || var->transp.length != 8u || var->transp.msb_right != 0u) {
        return field_error(err, err_size, "var bitfields are not r8@16 g8@8 b8@0 a8@24");
    }
    return 0;
}

int fbdev_open(const char *path, fb_write_mode_t write_mode, fbdev_t *out,
               char *err, size_t err_size)
{
    if (path == NULL || out == NULL) {
        set_error(err, err_size, "null fbdev argument");
        return -1;
    }
    memset(out, 0, sizeof(*out));
    out->fd = -1;
    if (write_mode != FB_WRITE_MODE_PWRITE && write_mode != FB_WRITE_MODE_MMAP) {
        set_error(err, err_size, "invalid fb write mode");
        return -1;
    }

    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        if (err != NULL && err_size > 0u) {
            (void)snprintf(err, err_size, "open(%s,O_RDWR) failed: %s", path, strerror(errno));
        }
        return -1;
    }

    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    memset(&fix, 0, sizeof(fix));
    memset(&var, 0, sizeof(var));
    if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0) {
        if (err != NULL && err_size > 0u) {
            (void)snprintf(err, err_size, "FBIOGET_FSCREENINFO failed: %s", strerror(errno));
        }
        (void)close(fd);
        return -1;
    }
    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) != 0) {
        if (err != NULL && err_size > 0u) {
            (void)snprintf(err, err_size, "FBIOGET_VSCREENINFO failed: %s", strerror(errno));
        }
        (void)close(fd);
        return -1;
    }
    if (fb_geometry_validate(&fix, &var, err, err_size) != 0) {
        (void)close(fd);
        return -1;
    }

    int prot = (write_mode == FB_WRITE_MODE_MMAP) ? (PROT_READ | PROT_WRITE) : PROT_READ;
    void *mapped = mmap(NULL, FB_TOTAL_BYTES, prot, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        if (err != NULL && err_size > 0u) {
            (void)snprintf(err, err_size, "mmap(%zu bytes, %s) failed: %s", FB_TOTAL_BYTES,
                           write_mode == FB_WRITE_MODE_MMAP ? "PROT_READ|PROT_WRITE" : "PROT_READ",
                           strerror(errno));
        }
        (void)close(fd);
        return -1;
    }

    out->fd = fd;
    out->map = (uint8_t *)mapped;
    out->map_len = FB_TOTAL_BYTES;
    out->write_mode = write_mode;
    out->opened = 1;
    return 0;
}

static uint64_t padding_hash(const uint8_t *map)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (uint32_t y = 0; y < FB_HEIGHT; ++y) {
        const uint8_t *pad = map + (size_t)y * (size_t)FB_STRIDE + (size_t)FB_VISIBLE_ROW_BYTES;
        for (size_t i = 0; i < (size_t)FB_PADDING_BYTES; ++i) {
            hash ^= (uint64_t)pad[i];
            hash *= UINT64_C(1099511628211);
        }
    }
    return hash;
}

int fbdev_padding_hash(const fbdev_t *dev, uint64_t *hash_out)
{
    if (dev == NULL || hash_out == NULL || !dev->opened || dev->map == NULL) {
        return -1;
    }
    *hash_out = padding_hash(dev->map);
    return 0;
}

int fbdev_write_frame_pwrite(int fd, const uint8_t *visible)
{
    if (fd < 0 || visible == NULL) {
        errno = EINVAL;
        return -1;
    }
    for (uint32_t y = 0; y < FB_HEIGHT; ++y) {
        const uint8_t *src = visible + (size_t)y * (size_t)FB_VISIBLE_ROW_BYTES;
        const off_t row_offset = (off_t)y * (off_t)FB_STRIDE;
        size_t done = 0;
        while (done < (size_t)FB_VISIBLE_ROW_BYTES) {
            ssize_t n = pwrite(fd, src + done, (size_t)FB_VISIBLE_ROW_BYTES - done,
                               row_offset + (off_t)done);
            if (n < 0) {
                if (errno == EINTR) {
                    continue;
                }
                return -1;
            }
            if (n == 0) {
                errno = EIO;
                return -1;
            }
            done += (size_t)n;
        }
    }
    return 0;
}

int fbdev_write_frame_mmap(uint8_t *map, const uint8_t *visible)
{
    if (map == NULL || visible == NULL) {
        errno = EINVAL;
        return -1;
    }
    for (uint32_t y = 0; y < FB_HEIGHT; ++y) {
        memcpy(map + (size_t)y * (size_t)FB_STRIDE,
               visible + (size_t)y * (size_t)FB_VISIBLE_ROW_BYTES,
               (size_t)FB_VISIBLE_ROW_BYTES);
    }
    __sync_synchronize();
    return 0;
}

int fbdev_write_frame(fbdev_t *dev, const uint8_t *visible)
{
    if (dev == NULL || !dev->opened || visible == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (dev->write_mode == FB_WRITE_MODE_PWRITE) {
        return fbdev_write_frame_pwrite(dev->fd, visible);
    }
    if (dev->write_mode == FB_WRITE_MODE_MMAP) {
        return fbdev_write_frame_mmap(dev->map, visible);
    }
    errno = EINVAL;
    return -1;
}

int fbdev_verify_visible(const fbdev_t *dev, const uint8_t *expected_visible,
                         uint8_t *readback_visible, uint32_t *bad_row)
{
    if (dev == NULL || !dev->opened || dev->map == NULL || expected_visible == NULL) {
        errno = EINVAL;
        return -1;
    }
    for (uint32_t y = 0; y < FB_HEIGHT; ++y) {
        const uint8_t *mapped = dev->map + (size_t)y * (size_t)FB_STRIDE;
        const uint8_t *expected = expected_visible + (size_t)y * (size_t)FB_VISIBLE_ROW_BYTES;
        if (memcmp(mapped, expected, (size_t)FB_VISIBLE_ROW_BYTES) != 0) {
            if (bad_row != NULL) {
                *bad_row = y;
            }
            return -1;
        }
    }
    if (bad_row != NULL) {
        *bad_row = UINT32_MAX;
    }
    if (readback_visible != NULL) {
        fb_pack_visible_from_stride(dev->map, readback_visible);
    }
    return 0;
}

void fbdev_close(fbdev_t *dev)
{
    if (dev == NULL) {
        return;
    }
    if (dev->map != NULL && dev->map != MAP_FAILED) {
        (void)munmap(dev->map, dev->map_len);
    }
    if (dev->fd >= 0) {
        (void)close(dev->fd);
    }
    memset(dev, 0, sizeof(*dev));
    dev->fd = -1;
}
