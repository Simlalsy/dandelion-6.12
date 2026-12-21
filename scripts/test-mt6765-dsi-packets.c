// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#define BIT(n) (1UL << (n))
#define GENMASK(h, l) ((BIT((h) + 1) - 1) & ~(BIT(l) - 1))
#define FIELD_PREP(m, v) (((u32)(v) << __builtin_ctzl(m)) & (m))
#define FIELD_MAX(m) ((m) >> __builtin_ctzl(m))
#define ALIGN(v, a) (((v) + (a) - 1) & ~((a) - 1))
#define DIV_ROUND_UP(v, d) (((v) + (d) - 1) / (d))
#define DIV_ROUND_UP_ULL(v, d) DIV_ROUND_UP(v, d)
#define min(x, y) ((x) < (y) ? (x) : (y))
#define min_t(t, x, y) min((t)(x), (t)(y))
#define get_unaligned_le16(p) ((p)[0] | (p)[1] << 8)
#define fallthrough __attribute__((fallthrough))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#include <types.inc>

struct mtk_dsi {
	void *regs;
	const struct mtk_dsi_driver_data *driver_data;
	unsigned long mode_flags;
	enum mipi_dsi_pixel_format format;
	unsigned int lanes;
	struct videomode vm;
};
static u32 regs[0x400 / 4];
static struct mtk_dsi dsi = { .regs = regs, .driver_data = &mt6765_dsi_driver_data };
static unsigned int writes, packets, replies, modes;
#define REG(addr) regs[(addr) / 4]
#define readl(p) (*(u32 *)(p))
#define mtk_dsi_config_vdo_timing_per_frame_lp(d) assert(false)
#define mtk_dsi_config_vdo_timing_per_line_lp(d) assert(false)

static void writel(u32 val, void *reg)
{
	uintptr_t offset = (uintptr_t)reg - (uintptr_t)regs;
	assert(!(offset % 4) && offset < sizeof(regs));
	REG(offset) = val;
	writes++;
}
#include <driver.inc>

struct mipi_dsi_device { unsigned int channel; };
static ssize_t mipi_dsi_device_transfer(struct mipi_dsi_device *dev, const struct mipi_dsi_msg *msg)
{
	assert(dev->channel == msg->channel);
	int ret = mt6765_dsi_validate_msg(msg);
	return ret ? ret : (ssize_t)msg->tx_len;
}
#include <dcs.inc>

static u8 tx[509], rx[16];

static void encode(struct mipi_dsi_msg msg, bool read, bool long_pkt)
{
	struct mipi_dsi_packet packet;
	u32 *queue = &REG(0x200);
	u32 id = msg.type | (msg.channel << 6);
	u32 hs = msg.flags & MIPI_DSI_MSG_USE_LPM ? 0 : 8;
	size_t words = long_pkt ? (msg.tx_len + 3) / 4 : 0;
	u32 args = msg.tx_len;

	if (!long_pkt)
		args = (msg.tx_len ? tx[0] : 0) | (msg.tx_len == 2 ? tx[1] << 8 : 0);

	assert(!mt6765_dsi_validate_msg(&msg));
	assert(!mipi_dsi_create_packet(&packet, &msg));
	assert(packet.size == 4 + (long_pkt ? msg.tx_len : 0));
	memset(regs, 0xa5, sizeof(regs));
	writes = 0;
	mt6765_dsi_cmdq(&dsi, &msg, &packet);
	assert(REG(0x60) == 1 + read + words && writes == 2 + read + words);
	if (read) {
		u32 limit = min_t(size_t, 10, msg.rx_len);
		assert(queue[0] == (hs | (0x37U | msg.channel << 6) << 8 | limit << 16));
	}
	assert(queue[read] == (hs | (read ? 4 : 0) | (long_pkt ? 2 : 0) | id << 8 | args << 16));
	for (size_t i = 0; i < 4 * words; i++) {
		u8 byte = queue[1 + i / 4] >> (8 * (i % 4));
		assert(byte == (i < msg.tx_len ? tx[i] : 0));
	}
	packets++;
}

static void test_messages(void)
{
	static const struct { u8 type, len; bool read; } short_pkts[] = {
		{0x03, 0, false}, {0x13, 1, false}, {0x23, 2, false},
		{0x04, 0, true}, {0x14, 1, true}, {0x24, 2, true},
		{0x05, 1, false}, {0x15, 2, false}, {0x06, 1, true}, {0x37, 2, false},
	};
	for (size_t i = 0; i < sizeof(tx); i++)
		tx[i] = 0x83 + i * 37;
	for (size_t i = 0; i < ARRAY_SIZE(short_pkts); i++) {
		struct mipi_dsi_msg msg = { .type = short_pkts[i].type, .tx_buf = tx };
		if (short_pkts[i].read) {
			msg.rx_buf = rx;
			msg.rx_len = sizeof(rx);
		}
		for (msg.tx_len = 0; msg.tx_len <= 3; msg.tx_len++) {
			if (msg.tx_len != short_pkts[i].len) {
				assert(mt6765_dsi_validate_msg(&msg) == -EINVAL);
				continue;
			}
			for (msg.channel = 0; msg.channel <= 3; msg.channel++) {
				msg.flags = msg.channel & 1 ? MIPI_DSI_MSG_USE_LPM : 0;
				if (short_pkts[i].read)
					msg.rx_len = msg.channel ? 9 + msg.channel : 1;
				encode(msg, short_pkts[i].read, false);
			}
			msg.channel = 0;
		}
	}
	struct mipi_dsi_msg msg = { .tx_buf = tx, .channel = 3 };
	for (int i = 0; i < 2; i++) {
		msg.type = i ? MIPI_DSI_DCS_LONG_WRITE : MIPI_DSI_GENERIC_LONG_WRITE;
		for (msg.tx_len = 1; msg.tx_len <= 508; msg.tx_len++) {
			msg.flags = msg.tx_len & 1 ? MIPI_DSI_MSG_USE_LPM : 0;
			encode(msg, false, true);
		}
		assert(mt6765_dsi_validate_msg(&msg) == -EMSGSIZE);
	}
	msg = (struct mipi_dsi_msg){ .type = MIPI_DSI_DCS_READ, .tx_len = 1, .tx_buf = tx };
	assert(mt6765_dsi_validate_msg(&msg) == -EINVAL);
	msg.rx_len = 1;
	assert(mt6765_dsi_validate_msg(&msg) == -EINVAL);
	msg.rx_buf = rx;
	msg.type = MIPI_DSI_DCS_SHORT_WRITE;
	assert(mt6765_dsi_validate_msg(&msg) == -EINVAL);
	msg.rx_len = 0;
	msg.channel = 4;
	assert(mt6765_dsi_validate_msg(&msg) == -EINVAL);
	msg.channel = 0;
	msg.tx_buf = NULL;
	assert(mt6765_dsi_validate_msg(&msg) == -EINVAL);
	msg.tx_buf = tx;
	msg.flags = MIPI_DSI_MSG_REQ_ACK;
	assert(mt6765_dsi_validate_msg(&msg) == -EOPNOTSUPP);
	msg.flags = 0;
	msg.type = 0x3f;
	assert(mt6765_dsi_validate_msg(&msg) == -EOPNOTSUPP);
}

static void test_rx(void)
{
	static const struct { u8 kind, len; } kinds[] = {
		{0x11, 1}, {0x12, 2}, {0x1a, 10}, {0x21, 1}, {0x22, 2}, {0x1c, 10},
	};
	u8 data[16] = {0, 10, 0, 0xa5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0xcc, 0xdd};
	struct mipi_dsi_msg msg = { .channel = 2, .tx_buf = tx, .rx_buf = rx };
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++) {
		msg.type = i < 3 ? MIPI_DSI_GENERIC_READ_REQUEST_0_PARAM : MIPI_DSI_DCS_READ;
		msg.tx_len = i < 3 ? 0 : 1;
		data[0] = 0x80 | kinds[i].kind;
		for (msg.rx_len = 1; msg.rx_len <= sizeof(rx); msg.rx_len++) {
			assert(!mt6765_dsi_validate_msg(&msg));
			ssize_t wanted = min_t(size_t, msg.rx_len, kinds[i].len);
			memset(rx, 0xee, sizeof(rx));
			assert(mt6765_dsi_read_response(&msg, data) == wanted);
			assert(!memcmp(rx, data + (kinds[i].len == 10 ? 4 : 1), wanted));
			assert(rx[wanted] == 0xee);
			replies++;
		}
	}
	msg.rx_len = sizeof(rx);
	const u8 errors[] = { 0x1c, 0x82, 0x88, 0xbf };
	for (size_t i = 0; i < ARRAY_SIZE(errors); i++) {
		data[0] = errors[i];
		memset(rx, 0xee, sizeof(rx));
		assert(mt6765_dsi_read_response(&msg, data) == -EPROTO && rx[0] == 0xee);
	}
	data[0] = 0x9c;
	data[1] = 3;
	assert(mt6765_dsi_read_response(&msg, data) == 3 && !memcmp(rx, data + 4, 3));
	data[1] = 0;
	data[2] = 1;
	memset(rx, 0xee, sizeof(rx));
	ssize_t oversize = mt6765_dsi_read_response(&msg, data);
	assert(oversize <= 10 && rx[10] == 0xee);
	data[0] = 0x91;
	ssize_t cross = mt6765_dsi_read_response(&msg, data);
	printf("OBS DCS read: declared 256 bytes returned %zd, generic short reply returned %zd\n", oversize, cross);
}

static void mode(unsigned int width, unsigned int front, unsigned int sync, unsigned int back,
		 unsigned int height, unsigned int vfront, unsigned int vsync, unsigned int vback,
		 int clock, enum drm_mode_status expected)
{
	struct drm_display_mode m = {
		.clock = clock, .hdisplay = width, .hsync_start = width + front,
		.hsync_end = width + front + sync, .htotal = width + front + sync + back,
		.vdisplay = height, .vsync_start = height + vfront, .vsync_end = height + vfront + vsync,
		.vtotal = height + vfront + vsync + vback,
	};
	assert(mt6765_dsi_mode_valid(&dsi, &m) == expected);
	modes++;
	if (expected != MODE_OK)
		return;
	memset(regs, 0, sizeof(regs));
	drm_display_mode_to_videomode(&m, &dsi.vm);
	mtk_dsi_set_mode(&dsi);
	mtk_dsi_rxtx_control(&dsi);
	mtk_dsi_ps_control(&dsi, true);
	mtk_dsi_config_vdo_timing(&dsi);
	assert(REG(0x20) == vsync && REG(0x24) == vback && REG(0x28) == vfront);
	assert(REG(0x2c) == height && REG(0x38) == ((height << 16) | width));
	assert((REG(0x18) & 0x3c) == (BIT(dsi.lanes) - 1) << 2);
	for (int r = 0x50; r <= 0x58; r += 4)
		assert(REG(r) <= 0xfff && REG(r) % 4 == 0);
	assert(REG(0x5c) == 0);
}

static void test_timing(void)
{
	dsi.lanes = 4;
	dsi.format = MIPI_DSI_FMT_RGB565;
	dsi.mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE;
	mode(64, 6, 5, 5, 48, 1, 1, 1, 31249, MODE_CLOCK_LOW);
	mode(64, 6, 5, 5, 48, 1, 1, 1, 31250, MODE_OK);
	assert(REG(0x14) == 1 && REG(0x1c) == 128 && !(REG(0x50) | REG(0x54) | REG(0x58)));
	mode(8191, 2052, 2051, 2051, 32767, 4095, 4095, 4095, 375000, MODE_OK);
	assert(REG(0x50) == 4092 && REG(0x54) == 4092 && REG(0x58) == 4092);
	mode(64, 6, 5, 5, 48, 1, 1, 1, 375001, MODE_CLOCK_HIGH);
	mode(8192, 6, 5, 5, 48, 1, 1, 1, 50000, MODE_BAD_HVALUE);
	mode(64, 6, 5, 5, 32768, 1, 1, 1, 50000, MODE_BAD_VVALUE);
	mode(64, 6, 5, 5, 48, 1, 0, 1, 50000, MODE_BAD_VVALUE);
	for (int i = 0; i < 3; i++) {
		mode(64, i == 0 ? 5 : 6, i == 1 ? 4 : 5, i == 2 ? 4 : 5, 48, 1, 1, 1, 50000, MODE_BAD_HVALUE);
		mode(64, 2052 + (i == 0), 2051 + (i == 1), 2051 + (i == 2), 48, 1, 1, 1, 50000, MODE_BAD_HVALUE);
		mode(64, 6, 5, 5, 48, 4095 + (i == 0), 4095 + (i == 1), 4095 + (i == 2), 50000, MODE_BAD_VVALUE);
	}
	dsi.mode_flags |= MIPI_DSI_MODE_VIDEO_BURST;
	mode(64, 6, 2, 3, 48, 1, 1, 1, 50000, MODE_OK);
	assert(REG(0x14) == 3 && !REG(0x50) && !REG(0x54));
	mode(64, 6, 1, 4, 48, 1, 1, 1, 50000, MODE_BAD_HVALUE);
	mode(64, 6, 2, 2, 48, 1, 1, 1, 50000, MODE_BAD_HVALUE);
	dsi.mode_flags = MIPI_DSI_MODE_VIDEO;
	dsi.format = MIPI_DSI_FMT_RGB888;
	mode(5461, 5, 3, 5, 48, 1, 1, 1, 50000, MODE_OK);
	assert(REG(0x14) == 2 && REG(0x1c) == 0x33fff);
	assert(REG(0x50) == 8 && REG(0x54) == 16 && REG(0x58) == 4);
	mode(5462, 5, 3, 5, 48, 1, 1, 1, 50000, MODE_BAD_HVALUE);
	dsi.format = MIPI_DSI_FMT_RGB666;
	mode(64, 5, 3, 5, 48, 1, 1, 1, 50000, MODE_OK);
	assert(REG(0x1c) == 0x100c0);
	dsi.format = MIPI_DSI_FMT_RGB666_PACKED;
	mode(64, 5, 3, 5, 48, 1, 1, 1, 50000, MODE_OK);
	assert((REG(0x1c) >> 16) == 2);
	printf("OBS RGB666_PACKED 64 pixels: core bytes=%d PS_WC=%u\n",
	       64 * mipi_dsi_pixel_format_to_bpp(dsi.format) / 8, REG(0x1c) & 0x3fff);
	for (dsi.lanes = 0; dsi.lanes <= 5; dsi.lanes++)
		mode(64, 5, 3, 5, 48, 1, 1, 1, 50000, dsi.lanes && dsi.lanes <= 4 ? MODE_OK : MODE_ERROR);
	dsi.lanes = 4;
	dsi.format = 99;
	mode(64, 5, 3, 5, 48, 1, 1, 1, 50000, MODE_ERROR);
}

static void test_boe_xinli(void)
{
	const unsigned int fps_x100[] = {6070, 6089};

	dsi.lanes = 4;
	dsi.format = MIPI_DSI_FMT_RGB888;
	dsi.mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE;
	for (size_t i = 0; i < ARRAY_SIZE(fps_x100); i++) {
		/* Model the LK frame rates, not the vendor PLL setting. */
		int khz = (894ULL * 1620 * fps_x100[i] + 50000) / 100000;
		mode(720, 85, 4, 85, 1600, 10, 2, 8, khz, MODE_OK);
		assert(dsi.vm.pixelclock == (unsigned long)khz * 1000);
		assert(REG(0x14) == 1 && REG(0x1c) == ((3U << 16) | 2160));
		assert(REG(0x50) == 4 && REG(0x54) == 248 && REG(0x58) == 244);
	}
	mode(720, 85, 3, 85, 1600, 10, 2, 8, 88000, MODE_BAD_HVALUE);
	mode(720, 85, 4, 85, 1600, 10, 2, 8, 277000, MODE_CLOCK_HIGH);
	puts("PASS BOE Xinli: 720x1600 four-lane RGB888 sync pulse, LK timing models only");
}

int main(void)
{
	test_messages();
	test_rx();
	test_timing();
	test_boe_xinli();
	struct mipi_dsi_device dev = {0};
	struct mipi_dsi_msg empty = { .type = MIPI_DSI_DCS_LONG_WRITE };
	assert(mipi_dsi_dcs_write_buffer(&dev, tx, 3) == 3);
	printf("OBS empty DCS: core=%zd host validation=%d\n",
	       mipi_dsi_dcs_write_buffer(&dev, NULL, 0), mt6765_dsi_validate_msg(&empty));
	printf("PASS MT6765 DSI: %u encoded packets, %u bounded replies, %u modes\n", packets, replies, modes);
	return 0;
}
