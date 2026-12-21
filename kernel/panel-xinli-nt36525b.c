// SPDX-License-Identifier: GPL-2.0-only
// BOE/Xinli timing and command order: MT6765 4.19 nt36525b_vdo_hdp_boe_xinli.
#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>
#include <video/mipi_display.h>
#include <drm/drm_connector.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

struct xinli {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct gpio_desc *reset, *gate;
	struct regulator *avdd, *avee;
	struct mutex lock;
	u32 clock_khz;
	unsigned int brightness;
	bool positive, negative, ready, enabled;
};

static inline struct xinli *to_xinli(struct drm_panel *panel)
{
	return container_of(panel, struct xinli, panel);
}

static int xinli_clock(u32 fps_x100)
{
	if (fps_x100 != 6070 && fps_x100 != 6089)
		return -ENODEV;
	return DIV_ROUND_CLOSEST_ULL(894ULL * 1620 * fps_x100, 100000);
}

static int xinli_write(struct xinli *ctx, const u8 *data, size_t len)
{
	ssize_t ret = mipi_dsi_dcs_write_buffer(ctx->dsi, data, len);

	if (ret < 0)
		return ret;
	return ret == len ? 0 : -EIO;
}

static int xinli_start(struct xinli *ctx)
{
	static const struct {
		u8 len, data[3], delay_ms;
	} sequence[] = {
		{ 2, { 0xff, 0x23 }, 1 }, { 2, { 0xfb, 0x01 } },
		{ 2, { 0x00, 0x68 } }, { 2, { 0x07, 0x00 } },
		{ 2, { 0x08, 0x01 } }, { 2, { 0x09, 0x00 } },
		{ 2, { 0xff, 0x10 } }, { 2, { 0xfb, 0x01 } },
		{ 2, { 0x35, 0x00 } }, { 3, { 0x51, 0x00, 0x00 } },
		{ 2, { 0x53, 0x2c } }, { 2, { 0x55, 0x00 } },
		{ 3, { 0x68, 0x02, 0x01 } },
		/* This variant sends display-on before sleep-out. */
		{ 1, { 0x29 } }, { 1, { 0x11 }, 100 },
	};
	u8 id[3], mode;
	unsigned int i;
	int ret;

	ret = mipi_dsi_dcs_read(ctx->dsi, MIPI_DCS_GET_DISPLAY_ID, id, sizeof(id));
	if (ret < 0)
		return ret;
	if (ret != sizeof(id) || id[0] || id[1] != 0x80 || id[2])
		return -ENODEV;
	for (i = 0; i < ARRAY_SIZE(sequence); i++) {
		ret = xinli_write(ctx, sequence[i].data, sequence[i].len);
		if (ret)
			return ret;
		if (sequence[i].delay_ms)
			msleep(sequence[i].delay_ms);
	}
	ret = mipi_dsi_dcs_get_power_mode(ctx->dsi, &mode);
	if (ret)
		return ret;
	return mode == 0x9c ? 0 : -EIO;
}

static int xinli_level(struct xinli *ctx, unsigned int value)
{
	unsigned int level = value ? max(value, 14U) * 72 / 100 : 0;
	u8 data[] = { MIPI_DCS_SET_DISPLAY_BRIGHTNESS, level >> 8, level & 0xff };
	int ret;

	if (!level)
		gpiod_set_value_cansleep(ctx->gate, 0);
	ret = xinli_write(ctx, data, sizeof(data));
	if (level)
		gpiod_set_value_cansleep(ctx->gate, !ret);
	return ret;
}

static int xinli_update(struct backlight_device *bl)
{
	struct xinli *ctx = bl_get_data(bl);
	int ret = 0;

	mutex_lock(&ctx->lock);
	ctx->brightness = backlight_get_brightness(bl);
	if (ctx->enabled)
		ret = xinli_level(ctx, ctx->brightness);
	mutex_unlock(&ctx->lock);
	return ret;
}

static const struct backlight_ops xinli_bl_ops = {
	.update_status = xinli_update,
};

static int xinli_power_down(struct xinli *ctx)
{
	int ret;

	if (ctx->negative) {
		ret = regulator_disable(ctx->avee);
		if (ret)
			return ret;
		ctx->negative = false;
		usleep_range(2000, 2500);
	}
	if (ctx->positive) {
		ret = regulator_disable(ctx->avdd);
		if (ret)
			return ret;
		ctx->positive = false;
		usleep_range(5000, 5500);
	}
	return 0;
}

static int xinli_prepare(struct drm_panel *panel)
{
	struct xinli *ctx = to_xinli(panel);
	int ret;

	mutex_lock(&ctx->lock);
	if (ctx->positive || ctx->negative) {
		ret = -EBUSY;
		goto out;
	}
	ret = gpiod_direction_output(ctx->gate, 0);
	if (ret)
		goto out;
	ret = regulator_enable(ctx->avdd);
	if (ret)
		goto out;
	ctx->positive = true;
	usleep_range(2000, 2500);
	ret = regulator_enable(ctx->avee);
	if (ret)
		goto power_down;
	ctx->negative = true;
	usleep_range(4000, 4500);
	/* Require the existing TPS65132 selector 0x13; never guess or raise a voltage. */
	ret = regulator_get_voltage(ctx->avdd);
	if (ret == 5900000)
		ret = regulator_get_voltage(ctx->avee);
	if (ret != 5900000) {
		if (ret >= 0)
			ret = -ERANGE;
		goto power_down;
	}
	ret = gpiod_direction_output(ctx->reset, 1);
	if (ret)
		goto power_down;
	usleep_range(4000, 4500);
	gpiod_set_value_cansleep(ctx->reset, 0);
	usleep_range(4000, 4500);
	gpiod_set_value_cansleep(ctx->reset, 1);
	usleep_range(4000, 4500);
	gpiod_set_value_cansleep(ctx->reset, 0);
	msleep(20);
	ret = xinli_start(ctx);
	if (ret) {
		gpiod_set_value_cansleep(ctx->reset, 1);
		goto power_down;
	}
	ctx->ready = true;
	goto out;

power_down:
	if (xinli_power_down(ctx))
		dev_err(panel->dev, "bias rollback failed\n");
out:
	mutex_unlock(&ctx->lock);
	return ret;
}

static int xinli_enable(struct drm_panel *panel)
{
	struct xinli *ctx = to_xinli(panel);
	int ret;

	mutex_lock(&ctx->lock);
	ret = ctx->ready ? xinli_level(ctx, ctx->brightness) : -EHOSTDOWN;
	ctx->enabled = !ret;
	mutex_unlock(&ctx->lock);
	return ret;
}

static int xinli_disable(struct drm_panel *panel)
{
	struct xinli *ctx = to_xinli(panel);

	mutex_lock(&ctx->lock);
	ctx->enabled = false;
	if (ctx->ready && xinli_level(ctx, 0))
		dev_warn(panel->dev, "brightness write failed with backlight gated off\n");
	mutex_unlock(&ctx->lock);
	return 0;
}

static int xinli_unprepare(struct drm_panel *panel)
{
	struct xinli *ctx = to_xinli(panel);
	int ret;

	mutex_lock(&ctx->lock);
	ctx->enabled = false;
	if (ctx->ready) {
		ctx->ready = false;
		gpiod_set_value_cansleep(ctx->gate, 0);
		if (mipi_dsi_dcs_set_display_off(ctx->dsi))
			dev_warn(panel->dev, "display-off failed\n");
		usleep_range(2000, 2500);
		if (mipi_dsi_dcs_enter_sleep_mode(ctx->dsi))
			dev_warn(panel->dev, "sleep-in failed\n");
		msleep(145);
		gpiod_set_value_cansleep(ctx->reset, 1);
	}
	ret = xinli_power_down(ctx);
	mutex_unlock(&ctx->lock);
	return ret;
}

static int xinli_get_modes(struct drm_panel *panel, struct drm_connector *connector)
{
	struct xinli *ctx = to_xinli(panel);
	const struct drm_display_mode timing = {
		.clock = ctx->clock_khz,
		.hdisplay = 720, .hsync_start = 805, .hsync_end = 809, .htotal = 894,
		.vdisplay = 1600, .vsync_start = 1610, .vsync_end = 1612, .vtotal = 1620,
		.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
	};
	struct drm_display_mode *mode = drm_mode_duplicate(connector->dev, &timing);

	if (!mode)
		return -ENOMEM;
	drm_mode_set_name(mode);
	drm_mode_probed_add(connector, mode);
	connector->display_info.width_mm = 68;
	connector->display_info.height_mm = 151;
	connector->display_info.bpc = 8;
	return 1;
}

static const struct drm_panel_funcs xinli_funcs = {
	.prepare = xinli_prepare,
	.enable = xinli_enable,
	.disable = xinli_disable,
	.unprepare = xinli_unprepare,
	.get_modes = xinli_get_modes,
};

static int xinli_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	const struct backlight_properties props = {
		.type = BACKLIGHT_RAW, .max_brightness = 2047, .brightness = 256,
	};
	struct backlight_device *bl;
	struct xinli *ctx;
	u32 fps;
	int ret;

	if (IS_ENABLED(CONFIG_DRM_FBDEV_EMULATION) ||
	    !of_machine_is_compatible("xiaomi,dandelion") || !of_chosen ||
	    !of_device_is_available(dev->of_node) || dsi->channel ||
	    of_property_count_u32_elems(of_chosen, "xiaomi,xinli-fps-x100") != 1 ||
	    of_property_read_u32(of_chosen, "xiaomi,xinli-fps-x100", &fps))
		return -ENODEV;
	ret = xinli_clock(fps);
	if (ret < 0)
		return ret;
	ctx = devm_kzalloc(dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;
	ctx->clock_khz = ret;
	ctx->dsi = dsi;
	mutex_init(&ctx->lock);
	mipi_dsi_set_drvdata(dsi, ctx);
	ctx->avdd = devm_regulator_get_optional(dev, "avdd");
	if (IS_ERR(ctx->avdd))
		return dev_err_probe(dev, PTR_ERR(ctx->avdd), "missing positive bias\n");
	ctx->avee = devm_regulator_get_optional(dev, "avee");
	if (IS_ERR(ctx->avee))
		return dev_err_probe(dev, PTR_ERR(ctx->avee), "missing negative bias\n");
	ctx->reset = devm_gpiod_get(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(ctx->reset))
		return dev_err_probe(dev, PTR_ERR(ctx->reset), "missing reset\n");
	ctx->gate = devm_gpiod_get(dev, "backlight", GPIOD_ASIS);
	if (IS_ERR(ctx->gate))
		return dev_err_probe(dev, PTR_ERR(ctx->gate), "missing backlight gate\n");
	if (!gpiod_is_active_low(ctx->reset) || gpiod_is_active_low(ctx->gate))
		return -EINVAL;
	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE |
			  MIPI_DSI_MODE_LPM;
	drm_panel_init(&ctx->panel, dev, &xinli_funcs, DRM_MODE_CONNECTOR_DSI);
	ctx->panel.prepare_prev_first = true;
	ctx->brightness = props.brightness;
	bl = devm_backlight_device_register(dev, dev_name(dev), dev, ctx, &xinli_bl_ops, &props);
	if (IS_ERR(bl))
		return dev_err_probe(dev, PTR_ERR(bl), "cannot register backlight\n");
	drm_panel_add(&ctx->panel);
	ret = mipi_dsi_attach(dsi);
	if (ret)
		drm_panel_remove(&ctx->panel);
	return ret;
}

static void xinli_remove(struct mipi_dsi_device *dsi)
{
	struct xinli *ctx = mipi_dsi_get_drvdata(dsi);

	if (dsi->attached)
		mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);
	mutex_lock(&ctx->lock);
	ctx->enabled = false;
	if (ctx->ready) {
		gpiod_set_value_cansleep(ctx->gate, 0);
		gpiod_set_value_cansleep(ctx->reset, 1);
		ctx->ready = false;
	}
	if (xinli_power_down(ctx))
		dev_err(&dsi->dev, "bias release failed\n");
	mutex_unlock(&ctx->lock);
}

static const struct of_device_id xinli_of_match[] = {
	{ .compatible = "xinli,nt36525b-boe-dandelion" },
	{ }
};
MODULE_DEVICE_TABLE(of, xinli_of_match);

static struct mipi_dsi_driver xinli_driver = {
	.probe = xinli_probe,
	.remove = xinli_remove,
	.driver = {
		.name = "panel-xinli-nt36525b",
		.of_match_table = xinli_of_match,
	},
};
module_mipi_dsi_driver(xinli_driver);

MODULE_DESCRIPTION("Dandelion BOE Xinli NT36525B DSI panel");
MODULE_LICENSE("GPL v2");
