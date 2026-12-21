// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BIT(n) (1UL << (n))
#define GENMASK(h, l) (((2UL << (h)) - 1) & ~(BIT(l) - 1))
#define ALIGN(v, a) (((v) + (a) - 1) & ~((a) - 1))
#define U16_MAX UINT16_MAX
#define U32_MAX UINT32_MAX
#define DRM_FORMAT_MOD_LINEAR 0
#define WARN_ON(x) (x)
#define WARN(...) assert(false)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define mul_u32_u32(a, b) ((u64)(a) * (b))
#define DIV_ROUND_UP(a, b) (((a) + (b) - 1) / (b))
#define DIV_ROUND_UP_ULL DIV_ROUND_UP
#define DIV_ROUND_DOWN_ULL(a, b) ((a) / (b))
#define __iomem

typedef uint32_t u32, __u32;
typedef uint64_t u64, dma_addr_t;
struct drm_format_info { u32 format; unsigned depth, num_planes, hsub, vsub; uint8_t cpp[3]; bool is_yuv, has_alpha; };
struct cmdq_client_reg { int id; };
struct cmdq_pkt;
#include <types.inc>

struct device { struct mtk_disp_ovl *ovl; };
struct drm_gem_object { size_t size; };
struct drm_gem_dma_object { struct drm_gem_object base; dma_addr_t dma_addr; };
struct drm_framebuffer {
    struct drm_gem_object *obj[1];
    const struct drm_format_info *format;
    u32 pitches[1], offsets[1], width, height;
    u64 modifier;
};
enum drm_color_encoding { BT601 };
struct drm_plane_state {
    struct drm_framebuffer *fb;
    struct drm_rect src, dst;
    bool visible;
    unsigned rotation, pixel_blend_mode;
    uint16_t alpha;
    enum drm_color_encoding color_encoding;
};
struct mtk_ddp_comp { struct device *dev; };
struct drm_plane { unsigned index; };
struct drm_crtc { int index; };
struct mtk_crtc {
    struct drm_crtc base;
    struct drm_plane planes[6];
    int ddp_comp_nr;
    struct mtk_ddp_comp *ddp_comp[2];
};
#define to_mtk_crtc(c) ((struct mtk_crtc *)(c))
#define mtk_ddp_comp_layer_nr(c) mtk_ovl_layer_nr((c)->dev)
#define dev_get_drvdata(dev) ((dev)->ovl)
#define to_drm_gem_dma_obj(gem) ((struct drm_gem_dma_object *)(gem))

struct write { u32 reg, val, mask; };
static struct write writes[16];
static unsigned count, accepted, rejected, hidden;
static void record(void *regs, u32 reg, u32 value, u32 mask)
{
    assert(regs == writes && count < ARRAY_SIZE(writes) && !(reg & 3) && reg < 4096);
    writes[count++] = (struct write){reg, value, mask};
}
#define mtk_ddp_write_mask(pkt, val, target, regs, reg, mask) record(regs, reg, val, mask)
#define mtk_ddp_write(pkt, val, target, regs, reg) record(regs, reg, val, U32_MAX)
#define mtk_ddp_write_relaxed mtk_ddp_write
#include <driver.inc>

static u32 value(u32 reg)
{
    for (unsigned i = 0; i < count; i++)
        if (writes[i].reg == reg) {
            if (reg != 0x2c) assert(writes[i].mask == U32_MAX);
            return writes[i].val;
        }
    assert(false);
}

static void verify(struct device *dev, unsigned idx, struct drm_plane_state s, bool valid)
{
    struct mtk_plane_state state = {.base = s};
    const struct drm_framebuffer *fb = s.fb;
    const struct drm_format_info *f = fb->format;
    const struct drm_gem_dma_object *obj = to_drm_gem_dma_obj(fb->obj[0]);
    count = 0;
    assert(mtk_ovl_layer_check(dev, idx, &state) == (valid ? 0 : -EINVAL));
    assert(!count);
    if (!valid) { rejected++; return; }
    mtk_plane_update_new_state(&state.base, &state);
    assert(state.pending.enable == s.visible);
    mtk_ovl_layer_config(dev, idx, &state, NULL);
    unsigned step = idx * 0x20;
    if (!s.visible) {
        assert(count == 2 && !value(0x2c) && !value(0xc0 + step) && writes[0].mask == BIT(idx));
        hidden++;
        return;
    }
    unsigned x = s.src.x1 >> 16, y = s.src.y1 >> 16;
    unsigned end_x = s.src.x2 >> 16, end_y = s.src.y2 >> 16;
    unsigned left = f->is_yuv && x % 2, right = f->is_yuv && end_x % 2;
    unsigned cpp = f->cpp[0], pitch = fb->pitches[0];
    u64 base = obj->dma_addr + fb->offsets[0];
    u64 first = base + (u64)y * pitch + (x - left) * cpp;
    u64 last = base + (u64)(end_y - 1) * pitch + (end_x + right) * cpp - 1;
    bool turn = s.rotation & DRM_MODE_ROTATE_180;
    bool fx = !!(s.rotation & DRM_MODE_REFLECT_X) != turn;
    bool fy = !!(s.rotation & DRM_MODE_REFLECT_Y) != turn;
    assert(state.pending.addr == base + (u64)y * pitch + x * cpp);
    assert(last <= U32_MAX && last - obj->dma_addr < obj->base.size);
    assert(count == 12 && writes[11].mask == BIT(idx) && value(0x2c) == BIT(idx));
    assert(value(0xc0 + step) == 1 && value(0xc8 + step) == 0x03ff03ff);
    assert(value(0x25c + idx * 4) == 0xff000000 && !value(0x34 + step) && !value(0xfc0));
    assert(value(0x4c + step) == left + right * 256);
    assert(value(0x3c + step) == ((u32)s.dst.y1 << 16 | (u32)s.dst.x1));
    assert(value(0x44 + step) == (pitch | (f->has_alpha ? 0 : BIT(28))));
    u32 con = value(0x30 + step), size = value(0x38 + step);
    u32 format;
    switch (f->format) {
    case DRM_FORMAT_RGB565: format = 0; break;
    case DRM_FORMAT_RGB888: format = 0x1000; break;
    case DRM_FORMAT_BGR888: format = 0x1001000; break;
    case DRM_FORMAT_XRGB8888: case DRM_FORMAT_ARGB8888: format = 0x2000; break;
    case DRM_FORMAT_XBGR8888: case DRM_FORMAT_ABGR8888: format = 0x1002000; break;
    case DRM_FORMAT_BGRX8888: case DRM_FORMAT_BGRA8888: format = 0x1003000; break;
    case DRM_FORMAT_UYVY: format = 0x64000; break;
    case DRM_FORMAT_YUYV: format = 0x65000; break;
    default: assert(false);
    }
    assert(con == (format | 0x100U | (u32)s.alpha >> 8 | (u32)fx << 10 | (u32)fy << 9));
    unsigned w = size & 0xffff, h = size >> 16;
    assert(w == end_x + right - x + left && h == end_y - y);
    assert(w - left - right == (unsigned)drm_rect_width(&s.dst) && h == (unsigned)drm_rect_height(&s.dst));
    u64 addr = value(0xf40 + step);
    u64 row = (u64)(h - 1) * (value(0x44 + step) & 0xffff), span = w * cpp - 1;
    assert(addr == first + (fy ? row : 0) + (fx ? span : 0));
    assert(addr + (fy ? 0 : row) + (fx ? 0 : span) == last);
    accepted++;
}

static void crops(struct device *dev, unsigned idx, const struct drm_format_info *fmt)
{
    struct drm_gem_dma_object obj = {{128 + 32 * 320}, 0x100000};
    struct drm_framebuffer fb = {{&obj.base}, fmt, {320}, {128}, 64, 32, DRM_FORMAT_MOD_LINEAR};
    const struct drm_rect clip = {0, 0, 31, 16};
    const int positions[][2] = {{3, 2}, {-1, -2}, {28, 14}, {31, 1}};
    for (unsigned flags = 0; flags < 8; flags++) {
        unsigned rot = flags & 1 ? DRM_MODE_ROTATE_180 : DRM_MODE_ROTATE_0;
        if (flags & 2) rot |= DRM_MODE_REFLECT_X;
        if (flags & 4) rot |= DRM_MODE_REFLECT_Y;
        for (int x = 2; x <= 3; x++)
            for (int w = 4; w <= 5; w++)
                for (unsigned i = 0; i < ARRAY_SIZE(positions); i++) {
                    int dx = positions[i][0], dy = positions[i][1];
                    struct drm_plane_state s = {.fb = &fb, .rotation = rot, .alpha = 0xabcd,
                        .pixel_blend_mode = DRM_MODE_BLEND_COVERAGE,
                        .src = {x << 16, 3 << 16, (x + w) << 16, 7 << 16}, .dst = {dx, dy, dx + w, dy + 4}};
                    int unit = 1 << 16;
                    drm_rect_rotate(&s.src, fb.width * unit, fb.height * unit, rot);
                    assert(drm_rect_calc_hscale(&s.src, &s.dst, unit, unit) == unit);
                    assert(drm_rect_calc_vscale(&s.src, &s.dst, unit, unit) == unit);
                    s.visible = drm_rect_clip_scaled(&s.src, &s.dst, &clip);
                    drm_rect_rotate_inv(&s.src, fb.width * unit, fb.height * unit, rot);
                    assert(s.visible == (dx < clip.x2));
                    verify(dev, idx, s, !fmt->is_yuv || flags == 0);
                }
    }
}

static void limits(struct device *dev, unsigned idx, const struct drm_format_info *fmt)
{
    const unsigned cpp = fmt->cpp[0];
    unsigned pitch = 8 * cpp, used = 64 + 2 * pitch + (fmt->is_yuv ? 8 : 7) * cpp;
    struct drm_gem_dma_object obj = {{used}, (1ULL << 32) - used};
    struct drm_framebuffer fb = {{&obj.base}, fmt, {pitch}, {64}, 8, 3, DRM_FORMAT_MOD_LINEAR};
    struct drm_plane_state s = {.fb = &fb, .rotation = fmt->is_yuv ? DRM_MODE_ROTATE_0 : DRM_MODE_ROTATE_180,
        .src = {3 << 16, 1 << 16, 7 << 16, 3 << 16}, .dst = {4091, 4093, 4095, 4095},
        .pixel_blend_mode = DRM_MODE_BLEND_COVERAGE, .visible = true, .alpha = 0xffff};
    verify(dev, idx, s, true);
    obj.dma_addr++; verify(dev, idx, s, false);
    obj.dma_addr = 1ULL << 32; verify(dev, idx, s, false);
    obj.dma_addr = 0; obj.base.size--; verify(dev, idx, s, false);
    obj.base.size++; verify(dev, idx, s, true);
    verify(dev, mtk_ovl_layer_nr(dev), s, false);
    s.dst.x1++; s.dst.x2++; verify(dev, idx, s, false);
    s.dst = (struct drm_rect){0, 0, 4, 2};
    s.src.x1++; s.src.x2++; verify(dev, idx, s, false);
    s.src.x1--; s.src.x2--; s.rotation = DRM_MODE_ROTATE_90; verify(dev, idx, s, false);
    s.rotation = DRM_MODE_ROTATE_0; fb.modifier = 1; verify(dev, idx, s, false);
    fb.modifier = DRM_FORMAT_MOD_LINEAR; fb.pitches[0] = (fmt->is_yuv ? 8 : 7) * cpp - 1;
    verify(dev, idx, s, false);
    fb.pitches[0] = 0; verify(dev, idx, s, false);
    obj.base.size = 4 * 65536; fb.pitches[0] = 65535; verify(dev, idx, s, true);
    fb.pitches[0]++; verify(dev, idx, s, false);
    fb.width = 4096; fb.pitches[0] = 4096 * cpp;
    s.src = (struct drm_rect){0, 0, 4095 << 16, 1 << 16}; s.dst = (struct drm_rect){0, 0, 4095, 1};
    verify(dev, idx, s, !fmt->is_yuv);
    s.src.x2 = 4094 << 16; s.dst.x2 = 4094; verify(dev, idx, s, true);
    s.src.x2 = 4096 << 16; s.dst.x2 = 4096; verify(dev, idx, s, false);
    fb.width = 2; fb.height = 4096; fb.pitches[0] = 2 * cpp; fb.offsets[0] = 0;
    s.src = (struct drm_rect){0, 0, 1 << 16, 1 << 16}; s.dst = (struct drm_rect){0, 0, 1, 1};
    verify(dev, idx, s, true);
    s.src.y2 = 4095 << 16; s.dst.y2 = 4095; verify(dev, idx, s, true);
    s.src.y2 = 4096 << 16; s.dst.y2 = 4096; verify(dev, idx, s, false);
}

int main(void)
{
    struct mtk_disp_ovl full = {.data = &mt6765_ovl_driver_data, .regs = writes};
    struct mtk_disp_ovl small = {.data = &mt6765_ovl_2l_driver_data, .regs = writes};
    struct device devices[] = {{&full}, {&small}};
    struct mtk_ddp_comp comps[] = {{&devices[0]}, {&devices[1]}};
    struct mtk_crtc c = {.ddp_comp_nr = 2, .ddp_comp = {comps, comps + 1}};
    assert(mtk_ovl_layer_nr(devices) == 4 && mtk_ovl_layer_nr(devices + 1) == 2);
    for (unsigned plane = 0; plane < ARRAY_SIZE(c.planes); plane++) {
        unsigned idx;
        struct mtk_ddp_comp *comp = mtk_ddp_comp_for_plane(&c.base, &c.planes[plane], &idx);
        assert(comp == &comps[plane >= 4] && idx == plane % 4);
        const struct mtk_disp_ovl_data *data = comp->dev->ovl->data;
        assert(data->num_formats == ARRAY_SIZE(formats) && data->mt6765);
        for (unsigned i = 0; i < data->num_formats; i++) {
            unsigned f = 0;
            while (f < ARRAY_SIZE(formats) && formats[f].format != data->formats[i]) f++;
            assert(f < ARRAY_SIZE(formats));
            crops(comp->dev, idx, &formats[f]);
            limits(comp->dev, idx, &formats[f]);
        }
    }
    printf("PASS MT6765 OVL: 4+2 layers, %zu formats, %u configured, %u disabled, %u rejected\n",
           ARRAY_SIZE(formats), accepted, hidden, rejected);
    return 0;
}
