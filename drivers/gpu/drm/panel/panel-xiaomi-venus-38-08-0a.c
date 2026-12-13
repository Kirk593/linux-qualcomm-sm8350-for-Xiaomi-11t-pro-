// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2026 Omnipha
 *
 * Xiaomi Mi 11 (M2011K2G, venus) 38_08_0a 1440x3200 120 Hz DSC command-mode
 * AMOLED DSI panel driver.
 */

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>
#include <linux/sysfs.h>

#include <drm/display/drm_dsc.h>
#include <drm/display/drm_dsc_helper.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>
#include <drm/drm_probe_helper.h>

#include <video/mipi_display.h>

#define VENUS_38_08_0A_DEFAULT_BRIGHTNESS	276
#define VENUS_38_08_0A_MAX_BRIGHTNESS		2047

struct xiaomi_venus_38_08_0a {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct drm_dsc_config dsc;
	struct regulator_bulk_data *supplies;
	struct gpio_desc *reset_gpio;
	/* Serializes panel power, enable, and DCS backlight state */
	struct mutex lock;
	bool prepared;
	bool enabled;
	u16 saved_brightness;
};

static const struct regulator_bulk_data xiaomi_venus_38_08_0a_supplies[] = {
	{ .supply = "vddio" },
	{ .supply = "vdd" },
	{ .supply = "vddd" },
	{ .supply = "avdd" },
};

static inline struct xiaomi_venus_38_08_0a *
to_xiaomi_venus_38_08_0a(struct drm_panel *panel)
{
	return container_of(panel, struct xiaomi_venus_38_08_0a, panel);
}

static void xiaomi_venus_38_08_0a_reset(struct xiaomi_venus_38_08_0a *ctx)
{
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	usleep_range(5000, 6000);
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	usleep_range(10000, 11000);
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	usleep_range(10000, 11000);
}

static int xiaomi_venus_38_08_0a_on(struct xiaomi_venus_38_08_0a *ctx)
{
	struct mipi_dsi_device *dsi = ctx->dsi;
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = dsi };
	struct drm_dsc_picture_parameter_set pps;
	u8 pps_cmd[1 + sizeof(pps)];

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	drm_dsc_pps_payload_pack(&pps, &ctx->dsc);
	pps_cmd[0] = 0x9e;
	memcpy(&pps_cmd[1], &pps, sizeof(pps));

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9d, 0x01);
	mipi_dsi_dcs_write_buffer_multi(&dsi_ctx, pps_cmd, sizeof(pps_cmd));
	mipi_dsi_dcs_exit_sleep_mode_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 10);

	mipi_dsi_dcs_set_tear_on_multi(&dsi_ctx, MIPI_DSI_DCS_TEAR_MODE_VBLANK);
	mipi_dsi_dcs_set_column_address_multi(&dsi_ctx, 0, 1440 - 1);
	mipi_dsi_dcs_set_page_address_multi(&dsi_ctx, 0, 3200 - 1);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb4, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf7, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x02);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf4, 0x00, 0xc0, 0x7f, 0x3d);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x09);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf4, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x11);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf4, 0x19);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x04);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xee, 0x80);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0xc0);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xd6, 0x40);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb3,
				     0x00, 0x00, 0xd8, 0xd8, 0xff, 0xff, 0x40);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xe7, 0x81);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x09);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xe7, 0x03);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x0f);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xe1, 0x10);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xcf, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x76);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xd1, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x22);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xe2, 0x01, 0x02, 0x25);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf7, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);
	mipi_dsi_msleep(&dsi_ctx, 90);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x0d);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb4, 0x20);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x0c);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb4, 0x20);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, MIPI_DCS_WRITE_CONTROL_DISPLAY,
				     0x20);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, MIPI_DCS_SET_DISPLAY_BRIGHTNESS,
				     0x00, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf7, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xeb, 0x03, 0x88, 0xf8);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	return dsi_ctx.accum_err;
}

static int xiaomi_venus_38_08_0a_prepare(struct drm_panel *panel)
{
	struct xiaomi_venus_38_08_0a *ctx = to_xiaomi_venus_38_08_0a(panel);
	int ret;

	mutex_lock(&ctx->lock);

	ret = regulator_bulk_enable(ARRAY_SIZE(xiaomi_venus_38_08_0a_supplies),
				    ctx->supplies);
	if (ret < 0)
		goto out_unlock;

	xiaomi_venus_38_08_0a_reset(ctx);

	ret = xiaomi_venus_38_08_0a_on(ctx);
	if (ret < 0) {
		gpiod_set_value_cansleep(ctx->reset_gpio, 1);
		regulator_bulk_disable(ARRAY_SIZE(xiaomi_venus_38_08_0a_supplies),
				       ctx->supplies);
		goto out_unlock;
	}

	ctx->prepared = true;

out_unlock:
	mutex_unlock(&ctx->lock);
	return ret;
}

static int xiaomi_venus_38_08_0a_unprepare(struct drm_panel *panel)
{
	struct xiaomi_venus_38_08_0a *ctx = to_xiaomi_venus_38_08_0a(panel);

	mutex_lock(&ctx->lock);
	ctx->enabled = false;
	ctx->prepared = false;
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	usleep_range(10000, 11000);
	regulator_bulk_disable(ARRAY_SIZE(xiaomi_venus_38_08_0a_supplies),
			       ctx->supplies);
	mutex_unlock(&ctx->lock);

	return 0;
}

static int xiaomi_venus_38_08_0a_enable(struct drm_panel *panel)
{
	struct xiaomi_venus_38_08_0a *ctx = to_xiaomi_venus_38_08_0a(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	mutex_lock(&ctx->lock);
	ctx->dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	mipi_dsi_dcs_set_display_on_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 17);

	/* Select 120 Hz frame rate and post-enable panel parameters */
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x60, 0x08);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x55);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xd1, 0x0e);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf7, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	if (!dsi_ctx.accum_err)
		ctx->enabled = true;

	mutex_unlock(&ctx->lock);

	return dsi_ctx.accum_err;
}

static int xiaomi_venus_38_08_0a_disable(struct drm_panel *panel)
{
	struct xiaomi_venus_38_08_0a *ctx = to_xiaomi_venus_38_08_0a(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	mutex_lock(&ctx->lock);
	ctx->enabled = false;
	ctx->dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x60, 0x08);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x55);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xd1, 0x0e);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, MIPI_DCS_WRITE_CONTROL_DISPLAY,
				     0x28);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf7, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);
	mipi_dsi_dcs_set_display_off_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 34);
	mipi_dsi_dcs_enter_sleep_mode_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 120);

	mutex_unlock(&ctx->lock);

	return dsi_ctx.accum_err;
}

static const struct drm_display_mode xiaomi_venus_38_08_0a_mode = {
	.clock = (1440 + 32 + 32 + 32) * (3200 + 24 + 24 + 32) * 120 / 1000,
	.hdisplay = 1440,
	.hsync_start = 1440 + 32,
	.hsync_end = 1440 + 32 + 32,
	.htotal = 1440 + 32 + 32 + 32,
	.vdisplay = 3200,
	.vsync_start = 3200 + 24,
	.vsync_end = 3200 + 24 + 24,
	.vtotal = 3200 + 24 + 24 + 32,
	.width_mm = 71,
	.height_mm = 158,
	.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
};

static int xiaomi_venus_38_08_0a_get_modes(struct drm_panel *panel,
					   struct drm_connector *connector)
{
	return drm_connector_helper_get_modes_fixed(connector,
						    &xiaomi_venus_38_08_0a_mode);
}

static const struct drm_panel_funcs xiaomi_venus_38_08_0a_funcs = {
	.prepare = xiaomi_venus_38_08_0a_prepare,
	.unprepare = xiaomi_venus_38_08_0a_unprepare,
	.enable = xiaomi_venus_38_08_0a_enable,
	.disable = xiaomi_venus_38_08_0a_disable,
	.get_modes = xiaomi_venus_38_08_0a_get_modes,
};

static int xiaomi_venus_38_08_0a_bl_update_status(struct backlight_device *bl)
{
	struct mipi_dsi_device *dsi = bl_get_data(bl);
	struct xiaomi_venus_38_08_0a *ctx = mipi_dsi_get_drvdata(dsi);
	u16 brightness = backlight_get_brightness(bl);
	bool is_blank = backlight_is_blank(bl);
	int ret = 0;

	mutex_lock(&ctx->lock);

	if (!is_blank)
		ctx->saved_brightness = brightness;

	if (!ctx->enabled)
		goto out_unlock;

	/* Panel expects big-endian 11-bit DBV (qcom,mdss-dsi-bl-inverted-dbv). */
	dsi->mode_flags |= MIPI_DSI_MODE_LPM;
	ret = mipi_dsi_dcs_set_display_brightness_large(dsi,
							is_blank ? 0 : brightness);

out_unlock:
	mutex_unlock(&ctx->lock);
	return ret;
}

static int xiaomi_venus_38_08_0a_bl_get_brightness(struct backlight_device *bl)
{
	struct mipi_dsi_device *dsi = bl_get_data(bl);
	struct xiaomi_venus_38_08_0a *ctx = mipi_dsi_get_drvdata(dsi);
	int brightness;

	mutex_lock(&ctx->lock);
	brightness = ctx->enabled ? bl->props.brightness : 0;
	mutex_unlock(&ctx->lock);

	return brightness;
}

static const struct backlight_ops xiaomi_venus_38_08_0a_bl_ops = {
	.update_status = xiaomi_venus_38_08_0a_bl_update_status,
	.get_brightness = xiaomi_venus_38_08_0a_bl_get_brightness,
};

static ssize_t panel_state_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct xiaomi_venus_38_08_0a *ctx = dev_get_drvdata(dev);
	struct mipi_dsi_device *dsi = ctx->dsi;
	unsigned long old_flags;
	u8 rddpm = 0, rdctrld = 0, rddisbv[2] = { 0, 0 };
	int r_pm = -ENODEV, r_ctrl = -ENODEV, r_dbv = -ENODEV;
	bool prepared, enabled;
	u16 saved_bl;

	mutex_lock(&ctx->lock);
	prepared = ctx->prepared;
	enabled = ctx->enabled;
	saved_bl = ctx->saved_brightness;

	if (enabled) {
		old_flags = dsi->mode_flags;
		dsi->mode_flags |= MIPI_DSI_MODE_LPM;
		r_pm = mipi_dsi_dcs_read(dsi, MIPI_DCS_GET_POWER_MODE, &rddpm, 1);
		r_ctrl = mipi_dsi_dcs_read(dsi, MIPI_DCS_GET_CONTROL_DISPLAY,
					   &rdctrld, 1);
		r_dbv = mipi_dsi_dcs_read(dsi, MIPI_DCS_GET_DISPLAY_BRIGHTNESS,
					  rddisbv, 2);
		dsi->mode_flags = old_flags;
	}
	mutex_unlock(&ctx->lock);

	if (!enabled)
		return sysfs_emit(buf, "prepared=%u enabled=0 saved_bl=%u\n",
				  prepared ? 1 : 0, saved_bl);

	return sysfs_emit(buf,
			  "prepared=%u enabled=1 saved_bl=%u rddpm=0x%02x(%d) rdctrld=0x%02x(%d) rddisbv=0x%04x(%u,%d)\n",
			  prepared ? 1 : 0, saved_bl,
			  rddpm, r_pm, rdctrld, r_ctrl,
			  ((u16)rddisbv[0] << 8) | rddisbv[1],
			  ((u16)rddisbv[0] << 8) | rddisbv[1], r_dbv);
}
static DEVICE_ATTR_RO(panel_state);

static struct attribute *xiaomi_venus_38_08_0a_attrs[] = {
	&dev_attr_panel_state.attr,
	NULL,
};
ATTRIBUTE_GROUPS(xiaomi_venus_38_08_0a);

static struct backlight_device *
xiaomi_venus_38_08_0a_create_backlight(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	const struct backlight_properties props = {
		.type = BACKLIGHT_RAW,
		.brightness = VENUS_38_08_0A_DEFAULT_BRIGHTNESS,
		.max_brightness = VENUS_38_08_0A_MAX_BRIGHTNESS,
	};

	return devm_backlight_device_register(dev, dev_name(dev), dev, dsi,
					      &xiaomi_venus_38_08_0a_bl_ops,
					      &props);
}

static int xiaomi_venus_38_08_0a_init_dsc(struct xiaomi_venus_38_08_0a *ctx)
{
	int ret;

	ctx->dsc.dsc_version_major = 1;
	ctx->dsc.dsc_version_minor = 1;
	ctx->dsc.slice_height = 50;
	ctx->dsc.slice_width = 720;
	ctx->dsc.slice_count = 1440 / ctx->dsc.slice_width;
	ctx->dsc.bits_per_pixel = 8 << 4;
	ctx->dsc.block_pred_enable = true;
	ctx->dsc.convert_rgb = true;
	ctx->dsc.pic_width = 1440;
	ctx->dsc.pic_height = 3200;

	/*
	 * Panel 0x9e PPS uses 10 bpc with line_buf_depth=9 and the DSC 1.1
	 * pre-SCR 8-bpc/8-bpp RC range table. Setup RC params at 8 bpc first,
	 * then restore 10 bpc + line_buf_depth=9 and recompute offsets so DPU
	 * and panel PPS match bit-for-bit.
	 */
	ctx->dsc.bits_per_component = 8;
	ret = drm_dsc_setup_rc_params(&ctx->dsc, DRM_DSC_1_1_PRE_SCR);
	if (ret < 0)
		return ret;

	ctx->dsc.bits_per_component = 10;
	ctx->dsc.line_buf_depth = 9;
	drm_dsc_set_const_params(&ctx->dsc);
	drm_dsc_set_rc_buf_thresh(&ctx->dsc);
	ctx->dsc.initial_scale_value = drm_dsc_initial_scale_value(&ctx->dsc);

	return drm_dsc_compute_rc_parameters(&ctx->dsc);
}

static int xiaomi_venus_38_08_0a_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct xiaomi_venus_38_08_0a *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct xiaomi_venus_38_08_0a, panel,
				   &xiaomi_venus_38_08_0a_funcs,
				   DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	ret = devm_regulator_bulk_get_const(dev,
					    ARRAY_SIZE(xiaomi_venus_38_08_0a_supplies),
					    xiaomi_venus_38_08_0a_supplies,
					    &ctx->supplies);
	if (ret < 0)
		return dev_err_probe(dev, ret, "Failed to get regulators\n");

	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio),
				     "Failed to get reset-gpios\n");

	ctx->dsi = dsi;
	mutex_init(&ctx->lock);
	ctx->saved_brightness = VENUS_38_08_0A_DEFAULT_BRIGHTNESS;
	mipi_dsi_set_drvdata(dsi, ctx);

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_LPM | MIPI_DSI_CLOCK_NON_CONTINUOUS |
			  MIPI_DSI_MODE_DSC_ALL_SLICES_IN_PKT;

	ret = xiaomi_venus_38_08_0a_init_dsc(ctx);
	if (ret < 0)
		return dev_err_probe(dev, ret, "Failed to init DSC config\n");
	dsi->dsc = &ctx->dsc;

	ctx->panel.prepare_prev_first = true;
	ctx->panel.backlight = xiaomi_venus_38_08_0a_create_backlight(dsi);
	if (IS_ERR(ctx->panel.backlight))
		return dev_err_probe(dev, PTR_ERR(ctx->panel.backlight),
				     "Failed to create backlight\n");

	drm_panel_add(&ctx->panel);

	ret = devm_mipi_dsi_attach(dev, dsi);
	if (ret < 0) {
		drm_panel_remove(&ctx->panel);
		return dev_err_probe(dev, ret, "Failed to attach to DSI host\n");
	}

	return 0;
}

static void xiaomi_venus_38_08_0a_remove(struct mipi_dsi_device *dsi)
{
	struct xiaomi_venus_38_08_0a *ctx = mipi_dsi_get_drvdata(dsi);

	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id xiaomi_venus_38_08_0a_of_match[] = {
	{ .compatible = "xiaomi,venus-38-08-0a" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, xiaomi_venus_38_08_0a_of_match);

static struct mipi_dsi_driver xiaomi_venus_38_08_0a_driver = {
	.probe = xiaomi_venus_38_08_0a_probe,
	.remove = xiaomi_venus_38_08_0a_remove,
	.driver = {
		.name = "panel-xiaomi-venus-38-08-0a",
		.of_match_table = xiaomi_venus_38_08_0a_of_match,
		.dev_groups = xiaomi_venus_38_08_0a_groups,
	},
};
module_mipi_dsi_driver(xiaomi_venus_38_08_0a_driver);

MODULE_DESCRIPTION("DRM driver for Xiaomi Mi 11 (venus) 38_08_0a DSI command mode panel");
MODULE_LICENSE("GPL");
