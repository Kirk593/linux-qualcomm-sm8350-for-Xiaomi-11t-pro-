// SPDX-License-Identifier: GPL-2.0-only
/*
 * Experimental Xiaomi 11T Pro (vili) K3S 42 02 0B AMOLED panel.
 * Target the K3S 0B selected in the supplied Android boot arguments.
 * Build and review only. Panel power and scanout need hardware validation.
 */
#include <linux/backlight.h>
#include <linux/crc32.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>
#include <linux/workqueue.h>

#include <drm/display/drm_dsc.h>
#include <drm/display/drm_dsc_helper.h>
#include <drm/drm_connector.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>
#include <video/mipi_display.h>

#define VILI_INIT_FW "xiaomi/vili-42-02-0b-60hz.bin"
#define VILI_INIT_SIZE 614
#define VILI_INIT_COUNT 45
#define VILI_HEADER_SIZE 7
#define VILI_INIT_CRC32 0xb66acc4bU
#define VILI_BL_DEFAULT 306
/* Stock HBM-off command uses 0x07ff. Keep HBM outside this range. */
#define VILI_BL_MAX 2047
#define VILI_BL_MIN 2
#define VILI_BL_DELAY_MS 34

struct vili_panel {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct gpio_desc *reset;
	struct regulator_bulk_data supplies[3];
	struct drm_dsc_config dsc;
	struct backlight_device *bl;
	struct delayed_work bl_work;
	struct mutex lock;
	int applied;
	bool powered;
	bool running;
	bool ready;
};

static inline struct vili_panel *to_vili(struct drm_panel *panel)
{
	return container_of(panel, struct vili_panel, panel);
}

/* Preserve the stock 0x39 packet type even for short payloads. */
static int vili_long_write(struct mipi_dsi_device *dsi,
			   const void *buf, size_t len)
{
	struct mipi_dsi_msg msg = {
		.channel = dsi->channel,
		.type = MIPI_DSI_DCS_LONG_WRITE,
		.flags = MIPI_DSI_MSG_USE_LPM,
		.tx_buf = buf,
		.tx_len = len,
	};
	ssize_t ret;

	if (!dsi->host || !dsi->host->ops || !dsi->host->ops->transfer)
		return -EOPNOTSUPP;

	ret = dsi->host->ops->transfer(dsi->host, &msg);
	return ret < 0 ? ret : 0;
}

/* Validate all records before the first transfer or regulator enable. */
static int vili_validate_init(const struct firmware *fw)
{
	size_t pos = 0;
	unsigned int count = 0;

	if (fw->size != VILI_INIT_SIZE ||
	    (crc32_le(~0U, fw->data, fw->size) ^ ~0U) != VILI_INIT_CRC32)
		return -EINVAL;

	while (pos < fw->size) {
		const u8 *p = fw->data + pos;
		size_t len;

		if (fw->size - pos < VILI_HEADER_SIZE)
			return -EINVAL;

		len = ((unsigned int)p[5] << 8) | p[6];
		if (p[0] != MIPI_DSI_DCS_LONG_WRITE || p[1] > 1 ||
		    p[2] || p[3] || p[4] > 120 ||
		    len < 2 || len > 128 ||
		    len > fw->size - pos - VILI_HEADER_SIZE)
			return -EINVAL;

		count++;
		if (count == 44 && (p[7] != MIPI_DCS_EXIT_SLEEP_MODE ||
				    p[4] != 120))
			return -EINVAL;
		if (count == 45 && (p[7] != MIPI_DCS_SET_DISPLAY_ON ||
				    p[4] != 0))
			return -EINVAL;
		pos += VILI_HEADER_SIZE + len;
	}

	return count == VILI_INIT_COUNT ? 0 : -EINVAL;
}

static int vili_send_init(struct vili_panel *ctx, const struct firmware *fw)
{
	size_t pos = 0;
	int ret;

	while (pos < fw->size) {
		const u8 *p = fw->data + pos;
		size_t len = ((unsigned int)p[5] << 8) | p[6];

		/*
		 * Qualcomm's downstream "last" flag describes command batches.
		 * This draft transmits each record separately; host behavior
		 * for grouped commands is an outstanding validation item.
		 */
		ret = vili_long_write(ctx->dsi, p + VILI_HEADER_SIZE, len);
		if (ret)
			return ret;
		if (p[4])
			msleep(p[4]);
		pos += VILI_HEADER_SIZE + len;
	}

	return 0;
}

/* Stock order and operating points for the 0B supply table. */
static const int vili_uv[] = { 1800000, 1080000, 3000000 };

static void vili_release_rails(struct vili_panel *ctx, int count)
{
	int i, ret;

	for (i = count - 1; i >= 0; i--) {
		if (i == 0)
			msleep(4);
		ret = regulator_disable(ctx->supplies[i].consumer);
		if (ret)
			dev_warn(&ctx->dsi->dev, "cannot disable %s (%d)\n",
				 ctx->supplies[i].supply, ret);
	}
}

static int vili_power_on(struct vili_panel *ctx)
{
	int i, ret;

	/* Logical 1 asserts the active-low reset. */
	ret = gpiod_direction_output(ctx->reset, 1);
	if (ret)
		return ret;

	for (i = 0; i < ARRAY_SIZE(ctx->supplies); i++) {
		ret = regulator_set_voltage(ctx->supplies[i].consumer,
					    vili_uv[i], vili_uv[i]);
		if (ret)
			goto rollback;
		ret = regulator_enable(ctx->supplies[i].consumer);
		if (ret)
			goto rollback;
		msleep(10);
	}

	/* Physical low/high/low/high, with the rails now settled. */
	msleep(10);
	gpiod_set_value_cansleep(ctx->reset, 0);
	msleep(10);
	gpiod_set_value_cansleep(ctx->reset, 1);
	usleep_range(1000, 1500);
	gpiod_set_value_cansleep(ctx->reset, 0);
	msleep(10);
	return 0;

rollback:
	vili_release_rails(ctx, i);
	return ret;
}

static void vili_power_off(struct vili_panel *ctx)
{
	gpiod_set_value_cansleep(ctx->reset, 1);
	vili_release_rails(ctx, ARRAY_SIZE(ctx->supplies));
	ctx->powered = false;
	ctx->applied = 0;
}

/* Caller holds lock. Zero blanks the panel, level 1 maps to the stock floor. */
static int vili_write_level(struct vili_panel *ctx, int level)
{
	int ret;

	if (level < 0 || level > VILI_BL_MAX)
		return -EINVAL;
	if (level && level < VILI_BL_MIN)
		level = VILI_BL_MIN;

	/* DCS 0x51, high byte first. The vendor DBV flag swaps bytes. */
	ret = mipi_dsi_dcs_set_display_brightness_large(ctx->dsi, level);
	if (!ret)
		ctx->applied = level;
	return ret;
}

static int vili_bl_update(struct backlight_device *bl)
{
	struct vili_panel *ctx = bl_get_data(bl);
	int ret = 0;

	mutex_lock(&ctx->lock);
	if (ctx->powered && ctx->running && ctx->ready)
		ret = vili_write_level(ctx, backlight_get_brightness(bl));
	mutex_unlock(&ctx->lock);

	return ret;
}

static int vili_bl_get(struct backlight_device *bl)
{
	struct vili_panel *ctx = bl_get_data(bl);
	int level;

	mutex_lock(&ctx->lock);
	level = ctx->applied;
	mutex_unlock(&ctx->lock);
	return level;
}

static const struct backlight_ops vili_bl_ops = {
	.options = BL_CORE_SUSPENDRESUME,
	.update_status = vili_bl_update,
	.get_brightness = vili_bl_get,
};

static void vili_bl_work(struct work_struct *work)
{
	struct vili_panel *ctx = container_of(to_delayed_work(work),
					      struct vili_panel, bl_work);
	bool update;
	int ret;

	mutex_lock(&ctx->lock);
	update = ctx->powered && ctx->running;
	ctx->ready = update;
	mutex_unlock(&ctx->lock);

	/* Avoid inverting the backlight core's update_lock and ctx->lock. */
	if (update) {
		ret = backlight_update_status(ctx->bl);
		if (ret)
			dev_warn(&ctx->dsi->dev, "brightness write failed (%d)\n", ret);
	}
}

/*
 * The compact stock 0x91 record agrees with these calculated fields.
 * A host that substitutes a first-line BPG offset of 12 can replace
 * the panel parameters after attach. Stop before sending a mismatched init.
 */
static bool vili_dsc_matches(const struct drm_dsc_config *dsc)
{
	return dsc->dsc_version_major == 1 && dsc->dsc_version_minor == 2 &&
	       dsc->pic_width == 1080 && dsc->pic_height == 2400 &&
	       dsc->slice_count == 1 && dsc->slice_width == 1080 &&
	       dsc->slice_height == 12 && dsc->bits_per_component == 10 &&
	       dsc->bits_per_pixel == (8 << 4) && dsc->line_buf_depth == 11 &&
	       dsc->first_line_bpg_offset == 13 && dsc->initial_xmit_delay == 512 &&
	       dsc->initial_dec_delay == 841 && dsc->scale_increment_interval == 361 &&
	       dsc->scale_decrement_interval == 15 && dsc->nfl_bpg_offset == 2421 &&
	       dsc->slice_bpg_offset == 1085 && dsc->final_offset == 4336;
}

static int vili_prepare(struct drm_panel *panel)
{
	struct vili_panel *ctx = to_vili(panel);
	const struct firmware *fw;
	int ret = 0;

	mutex_lock(&ctx->lock);
	if (ctx->powered)
		goto unlock;
	if (!vili_dsc_matches(&ctx->dsc)) {
		dev_err(&ctx->dsi->dev, "host DSC settings mismatch for K3S 0B\n");
		ret = -EINVAL;
		goto unlock;
	}
	ret = request_firmware(&fw, VILI_INIT_FW, &ctx->dsi->dev);
	if (ret)
		goto unlock;
	ret = vili_validate_init(fw);
	if (ret) {
		dev_err(&ctx->dsi->dev, "unexpected 0B init firmware\n");
		goto release;
	}

	ret = vili_power_on(ctx);
	if (ret)
		goto release;
	ret = vili_send_init(ctx, fw);
	if (ret)
		vili_power_off(ctx);
	else
		ctx->powered = true;

release:
	release_firmware(fw);
unlock:
	mutex_unlock(&ctx->lock);
	return ret;
}

static int vili_enable(struct drm_panel *panel)
{
	struct vili_panel *ctx = to_vili(panel);
	int ret = 0;

	mutex_lock(&ctx->lock);
	if (!ctx->powered) {
		ret = -EIO;
	} else if (!ctx->running) {
		ctx->running = true;
		ctx->ready = false;
		/*
		 * The stock kernel uses a first-frame notification. Allow two
		 * nominal 60 Hz periods here. This does not observe a vblank.
		 */
		schedule_delayed_work(&ctx->bl_work,
				 msecs_to_jiffies(VILI_BL_DELAY_MS));
	}
	mutex_unlock(&ctx->lock);
	return ret;
}

static int vili_disable(struct drm_panel *panel)
{
	struct vili_panel *ctx = to_vili(panel);
	int ret = 0;

	mutex_lock(&ctx->lock);
	if (ctx->powered && ctx->running && ctx->ready)
		ret = vili_write_level(ctx, 0);
	ctx->running = false;
	ctx->ready = false;
	mutex_unlock(&ctx->lock);
	cancel_delayed_work_sync(&ctx->bl_work);
	if (ret)
		dev_warn(&ctx->dsi->dev, "blanking failed (%d)\n", ret);
	/* Still allow display-off, sleep and regulator shutdown. */
	return 0;
}

static int vili_unprepare(struct drm_panel *panel)
{
	struct vili_panel *ctx = to_vili(panel);
	const u8 display_off[] = { MIPI_DCS_SET_DISPLAY_OFF, 0 };
	const u8 sleep_in[] = { MIPI_DCS_ENTER_SLEEP_MODE, 0 };
	int ret, err;

	vili_disable(panel);
	mutex_lock(&ctx->lock);
	if (ctx->powered) {
		ret = vili_long_write(ctx->dsi, display_off, sizeof(display_off));
		err = vili_long_write(ctx->dsi, sleep_in, sizeof(sleep_in));
		if (ret || err)
			dev_warn(&ctx->dsi->dev, "sleep sequence failed (%d, %d)\n",
				 ret, err);
		msleep(100);
		vili_power_off(ctx);
	}
	mutex_unlock(&ctx->lock);
	return 0;
}

static const struct drm_display_mode vili_mode = {
	.clock = 289826,
	.hdisplay = 1080,
	.hsync_start = 1528,
	.hsync_end = 1530,
	.htotal = 1970,
	.vdisplay = 2400,
	.vsync_start = 2428,
	.vsync_end = 2432,
	.vtotal = 2452,
	.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
};

static int vili_get_modes(struct drm_panel *panel,
			  struct drm_connector *connector)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, &vili_mode);
	if (!mode)
		return -ENOMEM;

	drm_mode_set_name(mode);
	drm_mode_probed_add(connector, mode);
	return 1;
}

static const struct drm_panel_funcs vili_panel_funcs = {
	.prepare = vili_prepare,
	.enable = vili_enable,
	.disable = vili_disable,
	.unprepare = vili_unprepare,
	.get_modes = vili_get_modes,
};

static int vili_configure_dsc(struct vili_panel *ctx)
{
	struct drm_dsc_config *dsc = &ctx->dsc;
	int ret;

	dsc->dsc_version_major = 1;
	dsc->dsc_version_minor = 2;
	dsc->pic_width = 1080;
	dsc->pic_height = 2400;
	dsc->slice_width = 1080;
	dsc->slice_height = 12;
	dsc->slice_count = 1;
	dsc->bits_per_component = 10;
	dsc->bits_per_pixel = 8 << 4;
	dsc->block_pred_enable = true;
	dsc->convert_rgb = true;
	/* Interpret the low nibble of the first 0x91 parameter as depth. */
	dsc->line_buf_depth = 11;

	drm_dsc_set_const_params(dsc);
	drm_dsc_set_rc_buf_thresh(dsc);
	ret = drm_dsc_setup_rc_params(dsc, DRM_DSC_1_2_444);
	if (ret)
		return ret;

	/* 13 reproduces the 0B stream, while the generic value 12 does not. */
	dsc->first_line_bpg_offset = 13;
	dsc->initial_scale_value = drm_dsc_initial_scale_value(dsc);
	ret = drm_dsc_compute_rc_parameters(dsc);
	if (ret)
		return ret;

	if (!vili_dsc_matches(dsc))
		return -EINVAL;
	ctx->dsi->dsc = dsc;

	/*
	 * The stock stream carries panel-specific DSC commands. Do not
	 * blindly send a standard PPS before auditing the SM8350 host and
	 * comparing the computed RC parameters with the panel's data.
	 */
	return 0;
}

static int vili_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	const struct backlight_properties props = {
		.type = BACKLIGHT_RAW,
		.power = BACKLIGHT_POWER_ON,
		.max_brightness = VILI_BL_MAX,
		.brightness = VILI_BL_DEFAULT,
	};
	struct vili_panel *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct vili_panel, panel,
				   &vili_panel_funcs, DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	ctx->dsi = dsi;
	ctx->panel.prepare_prev_first = true;
	mutex_init(&ctx->lock);
	INIT_DELAYED_WORK(&ctx->bl_work, vili_bl_work);
	ctx->supplies[0].supply = "vddio";
	ctx->supplies[1].supply = "dvdd";
	ctx->supplies[2].supply = "vdd";

	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ctx->supplies),
				     ctx->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "panel regulators unavailable\n");

	/* Do not assert reset until prepare; keep probe free of power-on. */
	ctx->reset = devm_gpiod_get(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(ctx->reset))
		return dev_err_probe(dev, PTR_ERR(ctx->reset), "reset unavailable\n");

	dsi->lanes = 4;
	/* RGB888 is a host-side candidate; stock panel reports 30-bit input. */
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_LPM | MIPI_DSI_CLOCK_NON_CONTINUOUS;
#ifdef MIPI_DSI_MODE_DSC_ALL_SLICES_IN_PKT
	dsi->mode_flags |= MIPI_DSI_MODE_DSC_ALL_SLICES_IN_PKT;
#endif

	ret = vili_configure_dsc(ctx);
	if (ret)
		return dev_err_probe(dev, ret, "DSC configuration rejected\n");

	ctx->bl = devm_backlight_device_register(dev, "vili-amoled", dev, ctx,
						 &vili_bl_ops, &props);
	if (IS_ERR(ctx->bl))
		return dev_err_probe(dev, PTR_ERR(ctx->bl), "backlight unavailable\n");

	mipi_dsi_set_drvdata(dsi, ctx);
	drm_panel_add(&ctx->panel);

	ret = devm_mipi_dsi_attach(dev, dsi);
	if (ret) {
		drm_panel_remove(&ctx->panel);
		return dev_err_probe(dev, ret, "DSI attach failed\n");
	}

	return 0;
}

static void vili_remove(struct mipi_dsi_device *dsi)
{
	struct vili_panel *ctx = mipi_dsi_get_drvdata(dsi);

	drm_panel_remove(&ctx->panel);
	vili_unprepare(&ctx->panel);
}

static void vili_shutdown(struct mipi_dsi_device *dsi)
{
	struct vili_panel *ctx = mipi_dsi_get_drvdata(dsi);

	vili_unprepare(&ctx->panel);
}

static const struct of_device_id vili_of_match[] = {
	{ .compatible = "xiaomi,vili-42-02-0b" },
	{ }
};
MODULE_DEVICE_TABLE(of, vili_of_match);

static struct mipi_dsi_driver vili_driver = {
	.probe = vili_probe,
	.remove = vili_remove,
	.shutdown = vili_shutdown,
	.driver = {
		.name = "panel-xiaomi-vili-42-02-0b",
		.of_match_table = vili_of_match,
	},
};
module_mipi_dsi_driver(vili_driver);

MODULE_DESCRIPTION("Experimental Xiaomi Vili K3S AMOLED panel");
MODULE_LICENSE("GPL");
MODULE_FIRMWARE(VILI_INIT_FW);
