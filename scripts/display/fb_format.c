#include "fb_format.h"

#include <string.h>

uint64_t fb_fnv1a64(const void *data, size_t length)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < length; ++i) {
        hash ^= (uint64_t)bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

void fb_convert_readback_to_visible(const uint8_t *rgba_readback,
                                    uint8_t *visible_xrgb)
{
    for (uint32_t y = 0; y < FB_HEIGHT; ++y) {
        const uint8_t *src = rgba_readback +
            (size_t)(FB_HEIGHT - 1u - y) * (size_t)FB_VISIBLE_ROW_BYTES;
        uint8_t *dst = visible_xrgb + (size_t)y * (size_t)FB_VISIBLE_ROW_BYTES;
        for (uint32_t x = 0; x < FB_WIDTH; ++x) {
            const size_t s = (size_t)x * 4u;
            const size_t d = (size_t)x * 4u;
            dst[d + 0u] = src[s + 2u];
            dst[d + 1u] = src[s + 1u];
            dst[d + 2u] = src[s + 0u];
            dst[d + 3u] = 0x00u;
        }
    }
}

void fb_pack_visible_from_stride(const uint8_t *full_stride, uint8_t *packed_visible)
{
    for (uint32_t y = 0; y < FB_HEIGHT; ++y) {
        memcpy(packed_visible + (size_t)y * (size_t)FB_VISIBLE_ROW_BYTES,
               full_stride + (size_t)y * (size_t)FB_STRIDE,
               (size_t)FB_VISIBLE_ROW_BYTES);
    }
}

void fb_unpack_visible_to_stride(const uint8_t *packed_visible, uint8_t *full_stride)
{
    for (uint32_t y = 0; y < FB_HEIGHT; ++y) {
        memcpy(full_stride + (size_t)y * (size_t)FB_STRIDE,
               packed_visible + (size_t)y * (size_t)FB_VISIBLE_ROW_BYTES,
               (size_t)FB_VISIBLE_ROW_BYTES);
    }
}

uint32_t fb_xrgb_word_from_rgb(uint8_t red, uint8_t green, uint8_t blue)
{
    return ((uint32_t)red << 16) | ((uint32_t)green << 8) | (uint32_t)blue;
}
