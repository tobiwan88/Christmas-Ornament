/* SPDX-License-Identifier: Apache-2.0 */

#ifndef TREE_SETTINGS_H_
#define TREE_SETTINGS_H_

#include <stdbool.h>
#include <stdint.h>

#define TREE_MAX_WINDOWS 4U
#define TREE_CFG_SCHEMA_VERSION 1U
#define TREE_CFG_FLAG_SYMMETRY   BIT(0)
#define TREE_CFG_FLAG_CUSTOM_LED BIT(1)

#define TREE_VBAT_CAL_GAIN_MIN_PPM 900000
#define TREE_VBAT_CAL_GAIN_MAX_PPM 1100000
#define TREE_VBAT_CAL_OFF_MIN_MV   (-300)
#define TREE_VBAT_CAL_OFF_MAX_MV   300

struct tree_rgb {
	uint8_t r;
	uint8_t g;
	uint8_t b;
};

struct tree_window {
	uint16_t start_min; /* Minutes since local midnight: 0..1439 */
	uint16_t end_min;   /* Minutes since local midnight: 1..1440 (or < start_min for wrap) */
};

struct tree_config {
	uint16_t schema_version;
	uint8_t effect_id;
	uint8_t speed;
	uint8_t twinkle_rate;
	uint8_t flags;
	uint16_t current_cap_ua;
	struct tree_rgb star_color;
	struct tree_rgb primary_color;
	struct tree_rgb secondary_color;
	struct tree_rgb custom_leds[16];
	int16_t tz_offset_min;
	uint8_t num_windows;
	struct tree_window windows[TREE_MAX_WINDOWS];
	uint16_t ble_sleep_adv_ms;  /* 0 = OFF in sleep (SW1 wake), else 200..10000 ms */
	uint16_t ble_active_adv_ms; /* 200..10000 ms */
	int32_t vbat_cal_gain_ppm;  /* 1000000 = unity */
	int16_t vbat_cal_offset_mv;
};

/**
 * @brief Initialize configuration defaults and load persisted settings if enabled.
 */
int tree_settings_init(void);

/**
 * @brief Copy current configuration atomically into *out.
 */
void tree_settings_get(struct tree_config *out);

/**
 * @brief Validate, clamp, and apply *in; schedules debounced persistence if persist=true.
 */
int tree_settings_set(const struct tree_config *in, bool persist);

/**
 * @brief Force immediate save to NVS/ZMS if CONFIG_SETTINGS is enabled.
 */
int tree_settings_save_now(void);

/**
 * @brief Restore factory defaults and save if persist=true.
 */
int tree_settings_reset_defaults(bool persist);

/**
 * @brief Fill *out with compile-time defaults.
 */
void tree_settings_fill_defaults(struct tree_config *out);

#endif /* TREE_SETTINGS_H_ */
