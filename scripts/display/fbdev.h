#ifndef T157_FBDEV_H
#define T157_FBDEV_H

#include <linux/fb.h>
#include <stddef.h>
#include <stdint.h>

#include "fb_format.h"

typedef enum {
    FB_WRITE_MODE_PWRITE = 1,
    FB_WRITE_MODE_MMAP = 2,
} fb_write_mode_t;

typedef struct {
    int fd;
    uint8_t *map;
    size_t map_len;
    fb_write_mode_t write_mode;
    int opened;
} fbdev_t;

const char *fb_write_mode_name(fb_write_mode_t mode);

/* Strict whitelist of the observed LKFB geometry. Read-only validation. */
int fb_geometry_validate(const struct fb_fix_screeninfo *fix,
                         const struct fb_var_screeninfo *var,
                         char *err, size_t err_size);

/* Opens O_RDWR, validates via ioctl, then maps only the bounded frame window.
 * For pwrite mode the mapping is PROT_READ and used only for verification. */
int fbdev_open(const char *path, fb_write_mode_t write_mode, fbdev_t *out,
               char *err, size_t err_size);

/* FNV-1a64 over the 1600 read-only padding slices, 64 bytes each. */
int fbdev_padding_hash(const fbdev_t *dev, uint64_t *hash_out);

/* Low-level frame writers: only the visible 2880 bytes of each 2944 row. */
int fbdev_write_frame_pwrite(int fd, const uint8_t *visible);
int fbdev_write_frame_mmap(uint8_t *map, const uint8_t *visible);
int fbdev_write_frame(fbdev_t *dev, const uint8_t *visible);

int fbdev_verify_visible(const fbdev_t *dev, const uint8_t *expected_visible,
                         uint8_t *readback_visible, uint32_t *bad_row);

void fbdev_close(fbdev_t *dev);

#endif
