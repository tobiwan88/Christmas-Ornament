/* SPDX-License-Identifier: Apache-2.0 */

#include "tree_settings.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#if IS_ENABLED(CONFIG_SETTINGS)
#include <zephyr/settings/settings.h>
#endif

LOG_MODULE_REGISTER(tree_settings, LOG_LEVEL_INF);

static struct tree_config g_cfg;
static K_MUTEX_DEFINE(g_cfg_mutex);
static bool g_initialized;

/* Jewel palette defaults matching render/build_scene.py */
static const struct tree_rgb default_custom_leds[16] = {
	{ 255, 194, 77 },  /* D1: Star warm champagne gold */
	{ 255, 20, 18 },   /* D2: Ruby red */
	{ 255, 122, 13 },  /* D3: Candlelight amber */
	{ 15, 224, 61 },   /* D4: Emerald green */
	{ 23, 117, 255 },  /* D5: Sapphire blue */
	{ 255, 31, 117 },  /* D6: Berry magenta */
	{ 255, 173, 36 },  /* D7: Warm festive gold */
	{ 15, 219, 168 },  /* D8: Ice turquoise */
	{ 255, 194, 77 },  /* D9 */
	{ 255, 20, 18 },   /* D10 */
	{ 255, 122, 13 },  /* D11 */
	{ 15, 224, 61 },   /* D12 */
	{ 23, 117, 255 },  /* D13 */
	{ 255, 31, 117 },  /* D14 */
	{ 255, 173, 36 },  /* D15 */
	{ 15, 219, 168 },  /* D16 */
};

void tree_settings_fill_defaults(struct tree_config *out)
{
	if (out == NULL) {
		return;
	}
	memset(out, 0, sizeof(*out));
	out->schema_version = TREE_CFG_SCHEMA_VERSION;
	out->effect_id = 0U; /* TREE_EFFECT_JEWEL_TWINKLE */
	out->speed = 128U;
	out->twinkle_rate = 128U;
	out->flags = TREE_CFG_FLAG_SYMMETRY;
	out->current_cap_ua = 1000U;
	out->star_color = (struct tree_rgb){ 255, 194, 77 };
	out->primary_color = (struct tree_rgb){ 255, 20, 18 };
	out->secondary_color = (struct tree_rgb){ 15, 224, 61 };
	memcpy(out->custom_leds, default_custom_leds, sizeof(out->custom_leds));
	out->tz_offset_min = 60;
	out->num_windows = 2U;
	out->windows[0] = (struct tree_window){ .start_min = 360U, .end_min = 540U };  /* 06:00-09:00 */
	out->windows[1] = (struct tree_window){ .start_min = 960U, .end_min = 1440U }; /* 16:00-24:00 */
	out->ble_sleep_adv_ms = 2000U;
	out->ble_active_adv_ms = 1000U;
	out->vbat_cal_gain_ppm = 1000000;
	out->vbat_cal_offset_mv = 0;
}

static void sanitize_config(struct tree_config *c)
{
	c->schema_version = TREE_CFG_SCHEMA_VERSION;
	if (c->effect_id > 6U) {
		c->effect_id = 0U;
	}
	if (c->current_cap_ua < 100U) {
		c->current_cap_ua = 100U;
	} else if (c->current_cap_ua > 2000U) {
		c->current_cap_ua = 2000U;
	}
	if (c->tz_offset_min < -720) {
		c->tz_offset_min = -720;
	} else if (c->tz_offset_min > 840) {
		c->tz_offset_min = 840;
	}
	if (c->num_windows > TREE_MAX_WINDOWS) {
		c->num_windows = TREE_MAX_WINDOWS;
	}
	for (uint8_t i = 0U; i < TREE_MAX_WINDOWS; i++) {
		if (c->windows[i].start_min >= 1440U) {
			c->windows[i].start_min = 0U;
		}
		if (c->windows[i].end_min > 1440U) {
			c->windows[i].end_min = 1440U;
		}
	}
	if (c->ble_sleep_adv_ms != 0U) {
		if (c->ble_sleep_adv_ms < 200U) {
			c->ble_sleep_adv_ms = 200U;
		} else if (c->ble_sleep_adv_ms > 10000U) {
			c->ble_sleep_adv_ms = 10000U;
		}
	}
	if (c->ble_active_adv_ms < 200U) {
		c->ble_active_adv_ms = 200U;
	} else if (c->ble_active_adv_ms > 10000U) {
		c->ble_active_adv_ms = 10000U;
	}
	if (c->vbat_cal_gain_ppm < TREE_VBAT_CAL_GAIN_MIN_PPM ||
	    c->vbat_cal_gain_ppm > TREE_VBAT_CAL_GAIN_MAX_PPM) {
		c->vbat_cal_gain_ppm = 1000000;
	}
	if (c->vbat_cal_offset_mv < TREE_VBAT_CAL_OFF_MIN_MV) {
		c->vbat_cal_offset_mv = TREE_VBAT_CAL_OFF_MIN_MV;
	} else if (c->vbat_cal_offset_mv > TREE_VBAT_CAL_OFF_MAX_MV) {
		c->vbat_cal_offset_mv = TREE_VBAT_CAL_OFF_MAX_MV;
	}
}

#if IS_ENABLED(CONFIG_SETTINGS)
static int tree_cfg_set_cb(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	if (strcmp(name, "cfg") != 0) {
		return -ENOENT;
	}
	if (len != sizeof(struct tree_config)) {
		return -EINVAL;
	}

	struct tree_config tmp;
	ssize_t rc = read_cb(cb_arg, &tmp, sizeof(tmp));

	if (rc != (ssize_t)sizeof(tmp)) {
		return -EIO;
	}
	if (tmp.schema_version != TREE_CFG_SCHEMA_VERSION) {
		return -EINVAL;
	}

	sanitize_config(&tmp);
	k_mutex_lock(&g_cfg_mutex, K_FOREVER);
	g_cfg = tmp;
	k_mutex_unlock(&g_cfg_mutex);
	return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(tree_cfg, "tree", NULL, tree_cfg_set_cb, NULL, NULL);

static void save_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	(void)tree_settings_save_now();
}

static K_WORK_DELAYABLE_DEFINE(g_save_work, save_work_handler);

int tree_settings_save_now(void)
{
	struct tree_config snap;

	tree_settings_get(&snap);
	int rc = settings_save_one("tree/cfg", &snap, sizeof(snap));

	if (rc < 0) {
		LOG_WRN("settings_save_one failed: %d", rc);
	}
	return rc;
}
#else
int tree_settings_save_now(void)
{
	return 0;
}
#endif

int tree_settings_init(void)
{
	k_mutex_lock(&g_cfg_mutex, K_FOREVER);
	if (!g_initialized) {
		tree_settings_fill_defaults(&g_cfg);
		g_initialized = true;
	}
	k_mutex_unlock(&g_cfg_mutex);

#if IS_ENABLED(CONFIG_SETTINGS)
	int rc = settings_subsys_init();

	if (rc == 0) {
		rc = settings_load();
		if (rc < 0) {
			LOG_WRN("settings_load failed: %d", rc);
		}
	} else {
		LOG_WRN("settings_subsys_init failed: %d", rc);
	}
#endif
	return 0;
}

void tree_settings_get(struct tree_config *out)
{
	if (out == NULL) {
		return;
	}
	k_mutex_lock(&g_cfg_mutex, K_FOREVER);
	if (!g_initialized) {
		tree_settings_fill_defaults(&g_cfg);
		g_initialized = true;
	}
	*out = g_cfg;
	k_mutex_unlock(&g_cfg_mutex);
}

int tree_settings_set(const struct tree_config *in, bool persist)
{
	if (in == NULL) {
		return -EINVAL;
	}

	struct tree_config next = *in;

	sanitize_config(&next);

	k_mutex_lock(&g_cfg_mutex, K_FOREVER);
	g_cfg = next;
	g_initialized = true;
	k_mutex_unlock(&g_cfg_mutex);

#if IS_ENABLED(CONFIG_SETTINGS)
	if (persist) {
		(void)k_work_reschedule(&g_save_work, K_SECONDS(2));
	}
#else
	ARG_UNUSED(persist);
#endif
	return 0;
}

int tree_settings_reset_defaults(bool persist)
{
	struct tree_config def;

	tree_settings_fill_defaults(&def);
	int rc = tree_settings_set(&def, false);

	if (rc == 0 && persist) {
		rc = tree_settings_save_now();
	}
	return rc;
}
