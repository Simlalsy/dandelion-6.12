// SPDX-License-Identifier: GPL-2.0-only
#include <linux/backlight.h>
#include <linux/gpio/driver.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <drm/drm_connector.h>
#include <drm/drm_device.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>
#include <video/mipi_display.h>

#define ROOT "/t95-test/"
#define CHECK(c) do { if (!(c)) { pr_err("T95: check failed at %d\n", __LINE__); return -EINVAL; } } while (0)

enum fault { GOOD, POS, NEG, POS_VOLT, NEG_VOLT, BAD_ID, SHORT_ID, FAILED_ID,
             SHORT_WRITE, BAD_POWER, FAILED_POWER, BRIGHTNESS };
static struct {
    struct mipi_dsi_device *device;
    enum fault fault;
    int fail_packet, transfers, detach, count, resets, light, actions;
    unsigned int rails, reset_seq;
    bool pins[2], error;
} sim;

static int bias_on(struct regulator_dev *rdev)
{
    int id = rdev_get_id(rdev);
    if (sim.rails != (id ? 1 : 0) || sim.pins[1]) sim.error = true;
    sim.actions++;
    if (sim.fault == (id ? NEG : POS)) return -EIO;
    sim.rails |= BIT(id);
    return 0;
}

static int bias_off(struct regulator_dev *rdev)
{
    int id = rdev_get_id(rdev);
    if (sim.rails != (id ? 3 : 1) || sim.pins[1]) sim.error = true;
    sim.rails &= ~BIT(id);
    sim.actions++;
    return 0;
}

static int bias_enabled(struct regulator_dev *rdev)
{
    return !!(sim.rails & BIT(rdev_get_id(rdev)));
}

static int bias_voltage(struct regulator_dev *rdev)
{
    if (rdev_get_id(rdev)) return sim.fault == NEG_VOLT ? -EIO : 5900000;
    return sim.fault == POS_VOLT ? 5800000 : 5900000;
}

static const struct regulator_ops bias_ops = {
    .enable = bias_on, .disable = bias_off, .is_enabled = bias_enabled, .get_voltage = bias_voltage,
};
static const struct regulator_desc biases[] = {
    { .name = "t95-avdd", .type = REGULATOR_VOLTAGE, .id = 0, .ops = &bias_ops, .owner = THIS_MODULE },
    { .name = "t95-avee", .type = REGULATOR_VOLTAGE, .id = 1, .ops = &bias_ops, .owner = THIS_MODULE },
};

static void pin_set(struct gpio_chip *gc, unsigned int pin, int value)
{
    if (pin == 0) {
        if (sim.rails != 3 || sim.pins[1]) sim.error = true;
        sim.resets++;
        sim.reset_seq = sim.reset_seq * 2 + value;
    } else if (value && (sim.rails != 3 || sim.count < 17 || !sim.light)) {
        sim.error = true;
    }
    sim.pins[pin] = value;
    sim.actions++;
}

static int pin_out(struct gpio_chip *gc, unsigned int pin, int value)
{
    pin_set(gc, pin, value);
    return 0;
}

static int pin_get(struct gpio_chip *gc, unsigned int pin)
{
    return sim.pins[pin];
}

static struct gpio_chip gpio = {
    .label = "t95-virtual-gpio", .base = -1, .ngpio = 2, .owner = THIS_MODULE,
    .direction_output = pin_out, .set = pin_set, .get = pin_get,
};

static int attach(struct mipi_dsi_host *host, struct mipi_dsi_device *dev)
{
    CHECK(!sim.device && !dev->channel && dev->lanes == 4 && dev->format == MIPI_DSI_FMT_RGB888);
    CHECK(dev->mode_flags == (MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE | MIPI_DSI_MODE_LPM));
    sim.device = dev;
    return 0;
}

static int detach(struct mipi_dsi_host *host, struct mipi_dsi_device *dev)
{
    CHECK(dev == sim.device);
    sim.detach++;
    sim.device = NULL;
    return 0;
}

static ssize_t transfer(struct mipi_dsi_host *host, const struct mipi_dsi_msg *msg)
{
    static const u32 init[] = { 0xff23, 0xfb01, 0x0068, 0x0700, 0x0801, 0x0900, 0xff10, 0xfb01,
                                0x3500, 0x510000, 0x532c, 0x5500, 0x680201, 0x29, 0x11 };
    const u8 *tx = msg->tx_buf;
    u8 *rx = msg->rx_buf;
    int n = sim.count++;
    unsigned int i, value = 0;
    sim.transfers++;
    CHECK(sim.device && sim.rails == 3 && sim.pins[0] && sim.resets == 4 && sim.reset_seq == 5);
    CHECK(!msg->channel && msg->flags == MIPI_DSI_MSG_USE_LPM && tx && msg->tx_len);
    if (n <= 16) CHECK(!sim.pins[1]);
    if (!n || n == 16) {
        CHECK(msg->type == MIPI_DSI_DCS_READ && msg->tx_len == 1 && rx);
        if (!n) {
            CHECK(tx[0] == 4 && msg->rx_len == 3);
            if (sim.fault == FAILED_ID) return -ETIMEDOUT;
            rx[0] = 0; rx[1] = sim.fault == BAD_ID ? 0x81 : 0x80; rx[2] = 0;
            return sim.fault == SHORT_ID ? 2 : 3;
        }
        CHECK(tx[0] == 0x0a && msg->rx_len == 1);
        if (sim.fault == FAILED_POWER) return -ETIMEDOUT;
        rx[0] = sim.fault == BAD_POWER ? 0 : 0x9c;
        return 1;
    }
    CHECK(!msg->rx_len && msg->tx_len <= 3);
    CHECK(msg->type == (msg->tx_len == 1 ? MIPI_DSI_DCS_SHORT_WRITE :
                        msg->tx_len == 2 ? MIPI_DSI_DCS_SHORT_WRITE_PARAM : MIPI_DSI_DCS_LONG_WRITE));
    for (i = 0; i < msg->tx_len; i++) value = (value << 8) | tx[i];
    if (n <= ARRAY_SIZE(init)) {
        CHECK(value == init[n - 1] && msg->tx_len == (n >= 14 ? 1 : (n == 10 || n == 13) ? 3 : 2));
        if (sim.fail_packet == n) return sim.fault == SHORT_WRITE ? (int)msg->tx_len - 1 : -ETIMEDOUT;
    } else if (tx[0] == 0x51) {
        CHECK(msg->tx_len == 3);
        if (sim.fault == BRIGHTNESS) return -ETIMEDOUT;
        sim.light = value & 0xffff;
    } else {
        CHECK(!sim.pins[1] && msg->tx_len == 1 && (value == 0x28 || value == 0x10));
        if (value == 0x28) sim.light = -1;
        if (value == 0x10) {
            CHECK(sim.light == -1);
            sim.light = -2;
        }
    }
    return msg->tx_len;
}

static const struct mipi_dsi_host_ops ops = { .attach = attach, .detach = detach, .transfer = transfer };
static struct mipi_dsi_host host = { .ops = &ops };
static struct drm_connector connector;
static struct drm_device drm;

static int check_mode(struct drm_panel *panel, u32 rate)
{
    struct drm_display_mode *m;
    int n;
    connector.dev = &drm;
    mutex_init(&drm.mode_config.mutex);
    INIT_LIST_HEAD(&connector.probed_modes);
    mutex_lock(&drm.mode_config.mutex);
    n = drm_panel_get_modes(panel, &connector);
    mutex_unlock(&drm.mode_config.mutex);
    CHECK(n == 1 && list_is_singular(&connector.probed_modes));
    m = list_first_entry(&connector.probed_modes, struct drm_display_mode, head);
    CHECK(m->hdisplay == 720 && m->hsync_start == 805 && m->hsync_end == 809 && m->htotal == 894);
    CHECK(m->vdisplay == 1600 && m->vsync_start == 1610 && m->vsync_end == 1612 && m->vtotal == 1620);
    CHECK(m->clock == (rate == 6070 ? 87911 : 88186));
    CHECK(connector.display_info.bpc == 8 && connector.display_info.width_mm == 68 &&
          connector.display_info.height_mm == 151);
    list_del(&m->head);
    drm_mode_destroy(&drm, m);
    return 0;
}

static void reset_case(enum fault fault, int fail_packet)
{
    sim.fault = fault;
    sim.fail_packet = fail_packet;
    sim.count = sim.resets = sim.reset_seq = sim.light = 0;
}

static int check_lifecycle(struct drm_panel *panel, struct backlight_device *bl, u32 rate)
{
    static const struct { enum fault fault; int error, sent; } failures[] = {
        { POS, -EIO, 0 }, { NEG, -EIO, 0 }, { POS_VOLT, -ERANGE, 0 }, { NEG_VOLT, -EIO, 0 },
        { BAD_ID, -ENODEV, 1 }, { SHORT_ID, -ENODEV, 1 }, { FAILED_ID, -ETIMEDOUT, 1 },
        { BAD_POWER, -EIO, 17 }, { FAILED_POWER, -ETIMEDOUT, 17 },
    };
    unsigned int i;
    int before;
    CHECK(panel->prepare_prev_first && panel->connector_type == DRM_MODE_CONNECTOR_DSI);
    CHECK(!check_mode(panel, rate) && !sim.actions && !sim.transfers);
    CHECK(bl->props.max_brightness == 2047 && bl->props.brightness == 256);
    CHECK(!backlight_device_set_brightness(bl, 1) && !sim.actions && !sim.transfers);
    for (i = 0; i < ARRAY_SIZE(failures); i++) {
        reset_case(failures[i].fault, 0);
        CHECK(drm_panel_prepare(panel) == failures[i].error && !panel->prepared);
        CHECK(drm_panel_enable(panel) == -EHOSTDOWN && !panel->enabled);
        CHECK(sim.count == failures[i].sent && !sim.rails && !sim.pins[1] && !sim.error);
    }
    for (i = 1; i <= 15; i++) {
        reset_case(GOOD, i);
        CHECK(drm_panel_prepare(panel) == -ETIMEDOUT && !panel->prepared);
        CHECK(sim.count == i + 1 && !sim.rails && !sim.pins[0] && !sim.pins[1] && !sim.error);
        reset_case(SHORT_WRITE, i);
        CHECK(drm_panel_prepare(panel) == -EIO && !panel->prepared);
        CHECK(sim.count == i + 1 && !sim.rails && !sim.pins[0] && !sim.pins[1] && !sim.error);
    }
    pr_info("T95: 39 prepare failures; dark, bias balanced\n");
    reset_case(GOOD, 0);
    CHECK(!drm_panel_prepare(panel) && sim.count == 17 && !sim.pins[1]);
    sim.fault = BRIGHTNESS;
    CHECK(drm_panel_enable(panel) == -ETIMEDOUT && !panel->enabled && !sim.pins[1]);
    sim.fault = GOOD;
    CHECK(!drm_panel_enable(panel) && sim.pins[1] && sim.light == 10);
    CHECK(!backlight_device_set_brightness(bl, 0) && !sim.pins[1] && !sim.light);
    CHECK(!backlight_device_set_brightness(bl, 2047) && sim.pins[1] && sim.light == 0x5c1);
    CHECK(backlight_device_set_brightness(bl, 2048) == -EINVAL && sim.light == 0x5c1);
    sim.fault = BRIGHTNESS;
    CHECK(backlight_device_set_brightness(bl, 1000) == -ETIMEDOUT && !sim.pins[1]);
    sim.fault = GOOD;
    CHECK(!backlight_device_set_brightness(bl, 256) && sim.pins[1] && sim.light == 0xb8);
    CHECK(!drm_panel_disable(panel) && !sim.pins[1] && !sim.light);
    before = sim.transfers;
    CHECK(!backlight_device_set_brightness(bl, 1000) && before == sim.transfers);
    CHECK(!drm_panel_unprepare(panel) && sim.light == -2 && !sim.rails && !sim.pins[0] && !sim.error);
    reset_case(GOOD, 0);
    CHECK(!drm_panel_prepare(panel) && !drm_panel_enable(panel));
    CHECK(sim.light == 720 && sim.pins[1] && !sim.error);
    pr_info("T95: %u mode, DCS, gate, blank, sleep and resume verified\n", rate);
    return 0;
}

static int exercise(struct device_node *node)
{
    struct drm_panel *panel = of_drm_find_panel(node);
    struct backlight_device *bl;
    u32 rate = 0;
    int ret;
    of_property_read_u32(of_chosen, "xiaomi,xinli-fps-x100", &rate);
    if (of_property_read_bool(of_root, "t95-reject")) {
        CHECK(IS_ERR(panel) && !sim.device && !sim.actions && !sim.transfers);
        pr_info("T95: probe refused before power or transfers\n");
        return 0;
    }
    CHECK(!IS_ERR(panel) && sim.device && sim.device->attached && (rate == 6070 || rate == 6089));
    bl = backlight_device_get_by_name(dev_name(panel->dev));
    CHECK(bl);
    ret = check_lifecycle(panel, bl, rate);
    put_device(&bl->dev);
    return ret;
}

static int supplies_probe(struct platform_device *pdev)
{
    struct regulator_init_data init = { .constraints.valid_ops_mask = REGULATOR_CHANGE_STATUS };
    unsigned int i;
    int ret;

    gpio.parent = &pdev->dev;
    gpio.fwnode = dev_fwnode(&pdev->dev);
    ret = devm_gpiochip_add_data(&pdev->dev, &gpio, NULL);
    if (ret) return ret;
    for (i = 0; i < ARRAY_SIZE(biases); i++) {
        struct regulator_config cfg = {
            .dev = &pdev->dev, .init_data = &init,
            .of_node = of_get_child_by_name(pdev->dev.of_node, i ? "avee" : "avdd"),
        };
        struct regulator_dev *rdev;
        if (!cfg.of_node) return -ENOENT;
        rdev = devm_regulator_register(&pdev->dev, &biases[i], &cfg);
        of_node_put(cfg.of_node);
        if (IS_ERR(rdev)) return PTR_ERR(rdev);
    }
    return 0;
}

static struct platform_driver supplies = {
    .driver.name = "t95-supplies", .probe = supplies_probe,
};

static struct platform_device *new_bus(const char *name, const char *path)
{
    struct platform_device *bus = platform_device_alloc(name, PLATFORM_DEVID_NONE);
    int ret;
    if (!bus) return ERR_PTR(-ENOMEM);
    device_set_node(&bus->dev, of_fwnode_handle(of_find_node_by_path(path)));
    ret = bus->dev.of_node ? platform_device_add(bus) : -ENOENT;
    if (!ret) return bus;
    platform_device_put(bus);
    return ERR_PTR(ret);
}

static int __init test_init(void)
{
    struct platform_device *io, *bus;
    struct device_node *panel;
    int ret;

    if (!of_machine_is_compatible("linux,dummy-virt") || !of_property_read_bool(of_root, "t95-panel-fixture"))
        return -ENODEV;
    ret = platform_driver_register(&supplies);
    if (ret) return ret;
    io = new_bus("t95-supplies", ROOT "pins");
    if (IS_ERR(io)) {
        ret = PTR_ERR(io);
        goto out;
    }
    if (!device_is_bound(&io->dev)) {
        ret = -ENXIO;
        goto releases;
    }
    bus = new_bus("t95-dsi", ROOT "dsi");
    if (IS_ERR(bus)) {
        ret = PTR_ERR(bus);
        goto releases;
    }
    host.dev = &bus->dev;
    ret = mipi_dsi_host_register(&host);
    if (!ret) {
        panel = of_find_node_by_path(ROOT "dsi/panel@0");
        ret = panel ? exercise(panel) : -ENOENT;
        mipi_dsi_host_unregister(&host);
        if (!ret && (!IS_ERR(of_drm_find_panel(panel)) || sim.device || sim.error || sim.rails ||
            sim.pins[1] || sim.detach != !of_property_read_bool(of_root, "t95-reject"))) ret = -EINVAL;
        of_node_put(panel);
    }
    platform_device_unregister(bus);
releases:
    platform_device_unregister(io);
out:
    platform_driver_unregister(&supplies);
    if (ret) pr_err("T95: fixture error %d\n", ret);
    else pr_info("T95: host removed, rails off\n");
    return ret;
}

static void __exit test_exit(void) { }
module_init(test_init);
module_exit(test_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Diskless virt only: synthetic DSI, GPIO and regulator providers");
