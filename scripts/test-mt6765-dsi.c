// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#define BIT(n) (1UL << (n))
#define GENMASK(h, l) ((BIT((h) + 1) - 1) & ~(BIT(l) - 1))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define DRM_MODE_ENCODER_DSI 6
#define DRM_BRIDGE_ATTACH_NO_CONNECTOR 1
#define IS_ERR(p) ((uintptr_t)(p) >= (uintptr_t)-4095)
#define PTR_ERR(p) ((int)(intptr_t)(p))
#define drm_err(...) ((void)0)
#define WARN_ON(x) (!!(x))
#define drm_WARN_ON(dev, x) assert(!(x))
#define drm_encoder_mask(e) BIT((e)->index)
#define hweight32(x) __builtin_popcount(x)

struct drm_device { int id; };
struct drm_encoder { u32 index, possible_crtcs; };
struct drm_connector { struct drm_encoder *encoder; u32 possible_encoders; };
struct mtk_dsi {
	struct drm_encoder encoder;
	struct drm_connector *connector;
	struct { void *dev; } host;
	int bridge;
};

enum fault { GOOD, ENCODER, CRTC, BRIDGE, CONNECTOR, ATTACH };
static struct {
	struct drm_device drm;
	struct mtk_dsi dsi;
	struct drm_connector connector;
	enum fault error;
	int stage, attaches, cleanups;
} m;

#define drm_connector_for_each_possible_encoder(c, e) \
	for ((e) = &m.dsi.encoder; (e); (e) = NULL) \
		if ((c)->possible_encoders & drm_encoder_mask(e))
#include <drm.inc>

static int drm_simple_encoder_init(struct drm_device *drm, struct drm_encoder *encoder, int type)
{
	assert(m.stage++ == 0 && drm == &m.drm && encoder == &m.dsi.encoder);
	assert(type == DRM_MODE_ENCODER_DSI);
	encoder->index = 5;
	return m.error == ENCODER ? -ENOMEM : 0;
}

static int mtk_find_possible_crtcs(struct drm_device *drm, void *dev)
{
	assert(m.stage++ == 1 && drm == &m.drm && dev == &m.dsi);
	return m.error == CRTC ? -ENODEV : BIT(0);
}

static int drm_bridge_attach(struct drm_encoder *encoder, int *bridge, void *prev, int flags)
{
	assert(m.stage++ == 2 && encoder == &m.dsi.encoder && encoder->possible_crtcs == BIT(0));
	assert(bridge == &m.dsi.bridge && !prev && flags == DRM_BRIDGE_ATTACH_NO_CONNECTOR);
	return m.error == BRIDGE ? -EIO : 0;
}

static struct drm_connector *drm_bridge_connector_init(struct drm_device *drm, struct drm_encoder *encoder)
{
	assert(m.stage++ == 3 && drm == &m.drm && encoder == &m.dsi.encoder);
	if (m.error == CONNECTOR)
		return (void *)(intptr_t)-ENOSPC;
	/* ACK 6.12 leaves possible_encoders empty; a preassigned encoder triggers -EINVAL. */
	if (m.error == ATTACH)
		m.connector.encoder = encoder;
	return &m.connector;
}

static void drm_encoder_cleanup(struct drm_encoder *encoder)
{
	assert(encoder == &m.dsi.encoder && m.cleanups++ == 0);
}

#define drm_connector_attach_encoder(c, e) (m.attaches++, drm_connector_attach_encoder((c), (e)))
#include <dsi.inc>

static int test_encoder(void)
{
	const int expected[] = { 0, -ENOMEM, -ENODEV, -EIO, -ENOSPC, -EINVAL };
	int failures = 0;

	for (enum fault f = GOOD; f <= ATTACH; f++) {
		memset(&m, 0, sizeof(m));
		m.dsi.host.dev = &m.dsi;
		m.error = f;
		int ret = mtk_dsi_encoder_init(&m.drm, &m.dsi);
		struct drm_encoder *chosen = drm_connector_get_single_encoder(&m.connector);
		if (ret != expected[f] || m.stage != (f == GOOD || f == ATTACH ? 4 : (int)f) ||
		    m.attaches != (f == GOOD || f == ATTACH) || m.cleanups != (f > ENCODER) ||
		    m.connector.possible_encoders != (f == GOOD ? BIT(5) : 0) ||
		    chosen != (f == GOOD ? &m.dsi.encoder : NULL) ||
		    (f == GOOD && (m.dsi.connector != &m.connector || m.connector.encoder))) {
			fprintf(stderr, "FAIL DSI case=%d ret=%d mask=%#x attaches=%d cleanups=%d\n",
				f, ret, m.connector.possible_encoders, m.attaches, m.cleanups);
			failures++;
		}
	}
	return failures;
}

#include <tables.inc>
struct mtk_mmsys { const struct mtk_mmsys_driver_data *data; };
struct device { struct mtk_mmsys *sys; };
struct mtk_mutex_ctx {
	void *regs;
	struct mtk_mutex mutex[1];
	const struct mtk_mutex_data *data;
};
#define dev_get_drvdata(d) ((d)->sys)
#define container_of(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))
#define readl_relaxed(p) (*(u32 *)(p))
#define writel_relaxed(v, p) (*(u32 *)(p) = (v))
#define fallthrough __attribute__((fallthrough))
#undef WARN_ON
#define WARN_ON(x) assert(!(x))

static const struct { u32 addr, mask, val; } writes[] = {
	{0xf3c, 2, 2}, {0xf40, 1, 1}, {0xf54, 3, 1}, {0xf48, 1, 0}, {0xf60, 1, 0},
	{0xf4c, 3, 1}, {0xf30, 1, 0}, {0xf64, 1, 0}, {0xf50, 1, 1}, {0xf68, 1, 1},
};
static size_t nwrite;
static bool disconnect;

static void mtk_mmsys_update_bits(struct mtk_mmsys *sys, u32 addr, u32 mask, u32 val, void *packet)
{
	assert(sys->data == &mt6765_mmsys_driver_data && !packet && nwrite < ARRAY_SIZE(writes));
	assert(addr == writes[nwrite].addr && mask == writes[nwrite].mask);
	assert(val == (disconnect ? 0 : writes[nwrite].val));
	nwrite++;
}
#include <routes.inc>

static void test_path(void)
{
	u32 regs[0x40 / 4] = { [0x30 / 4] = BIT(31) };
	struct mtk_mutex_ctx ctx = { .regs = regs, .data = &mt6765_mutex_driver_data };
	struct mtk_mmsys mm = { .data = &mt6765_mmsys_driver_data };
	struct device dev = { .sys = &mm };
	const unsigned int *path = mt8183_mtk_ddp_main;
	size_t count = ARRAY_SIZE(mt8183_mtk_ddp_main);

	assert(count == 9 && path[count - 1] == DDP_COMPONENT_DSI0);
	for (size_t i = 0; i < count; i++) {
		if (i + 1 < count)
			mtk_mmsys_ddp_connect(&dev, path[i], path[i + 1]);
		mtk_mutex_add_comp(&ctx.mutex[0], path[i]);
	}
	assert(nwrite == ARRAY_SIZE(writes));
	assert(regs[0x30 / 4] == (BIT(31) | 0x1fb80) && regs[0x2c / 4] == 0x41);
	disconnect = true;
	nwrite = 0;
	for (size_t i = 0; i < count; i++) {
		mtk_mutex_remove_comp(&ctx.mutex[0], path[i]);
		if (i + 1 < count)
			mtk_mmsys_ddp_disconnect(&dev, path[i], path[i + 1]);
	}
	assert(nwrite == ARRAY_SIZE(writes));
	assert(regs[0x30 / 4] == BIT(31) && regs[0x2c / 4] == 0);
	puts("PASS MT6765: 9 components, 10 connect/disconnect writes, MOD=0x1fb80 SOF=0x41");
}

int main(void)
{
	test_path();
	if (test_encoder())
		return 1;
	puts("PASS ACK DSI: single encoder, 5 failure paths, cleanup counts");
	return 0;
}
