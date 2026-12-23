#ifndef T157_FB_FORMAT_H
#define T157_FB_FORMAT_H

#include <stddef.h>
#include <stdint.h>

#define FB_WIDTH 720u
#define FB_HEIGHT 1600u
#define FB_STRIDE 2944u
#define FB_VISIBLE_ROW_BYTES (FB_WIDTH * 4u)
#define FB_PADDING_BYTES (FB_STRIDE - FB_VISIBLE_ROW_BYTES)
#define FB_VISIBLE_BYTES ((size_t)FB_VISIBLE_ROW_BYTES * (size_t)FB_HEIGHT)
#define FB_TOTAL_BYTES ((size_t)FB_STRIDE * (size_t)FB_HEIGHT)
#define FB_MAX_FRAMES 16u
#define FB_DEFAULT_FRAMES 8u

_Static_assert(FB_WIDTH == 720u, "observed LKFB width");
_Static_assert(FB_HEIGHT == 1600u, "observed LKFB height");
_Static_assert(FB_STRIDE == 2944u, "observed LKFB line length");
_Static_assert(FB_VISIBLE_ROW_BYTES == 2880u, "tight visible row bytes");
_Static_assert(FB_PADDING_BYTES == 64u, "observed per-row padding");
_Static_assert(FB_VISIBLE_BYTES == 4608000u, "packed visible frame bytes");
_Static_assert(FB_TOTAL_BYTES == 4710400u, "full stride frame bytes");
_Static_assert(FB_TOTAL_BYTES % 4096u == 0u, "mapping window is page aligned");
_Static_assert(FB_VISIBLE_ROW_BYTES % 4u == 0u, "four-byte pixels");

uint64_t fb_fnv1a64(const void *data, size_t length);

/* glReadPixels returns bottom-up RGBA8. LKFB is top-down packed XRGB8888:
 * native little-endian u32 0x00RRGGBB, memory bytes B,G,R,0x00. */
void fb_convert_readback_to_visible(const uint8_t *rgba_readback,
                                    uint8_t *visible_xrgb);

/* Copy only the visible 2880-byte row portions. */
void fb_pack_visible_from_stride(const uint8_t *full_stride, uint8_t *packed_visible);
void fb_unpack_visible_to_stride(const uint8_t *packed_visible, uint8_t *full_stride);

uint32_t fb_xrgb_word_from_rgb(uint8_t red, uint8_t green, uint8_t blue);

#endif
