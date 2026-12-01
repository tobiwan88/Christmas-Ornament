/* SPDX-License-Identifier: Apache-2.0 */

#ifndef TREE_POWER_H_
#define TREE_POWER_H_

#include <stdbool.h>
#include <stdint.h>

#include "tree_settings.h"

#define TREE_VBAT_CUTOFF_MV    2000U /* Rule 4 (D22): 2.0 V pack = 1.0 V/cell */
#define TREE_VBAT_REARM_MV     2200U /* Hysteresis above cut-off & TPS UVLO */
#define TREE_VBAT_MIN_PERIOD_MS 1000LL /* Rule 5 (D26): >= 1 s between SAADC samples */

enum tree_power_state {
	TREE_PWR_BOOT = 0,
	TREE_PWR_ACTIVE = 1,
	TREE_PWR_SLEEP = 2,
	TREE_PWR_LOW_BAT_OFF = 3,
};

enum tree_btn_event {
	TREE_BTN_NONE = 0,
	TREE_BTN_SHORT_PRESS = 1,
	TREE_BTN_LONG_PRESS = 2,
};

struct tree_power_telemetry {
	enum tree_power_state state;
	uint16_t vbat_mv;
	uint8_t battery_pct;
	bool tps_sel;
	bool pairing_burst;
	bool adc_fault;
	uint32_t rail_ua;
	uint32_t cell_ua;
	uint32_t sleep_ua;
	uint16_t ble_adv_ms;
	uint16_t autonomy_days_x10;
};

/**
 * @brief Initialize power state machine, SW1 GPIO, and SAADC channel.
 */
int tree_power_init(void);

/**
 * @brief Sample battery pack voltage in mV (respects Rule 5 >= 1 s & Rule 14 scan pause).
 */
int tree_power_sample_vbat_mv(uint16_t *out_mv);

/**
 * @brief Set virtual battery voltage (mV) when running with CONFIG_TREE_SIM_BACKEND=y.
 */
void tree_power_sim_set_vbat_mv(uint16_t vbat_mv);

/**
 * @brief Step power state machine according to VBAT cut-off and active schedule.
 *
 * @param schedule_active Whether scheduler wants the lit window active.
 * @param do_sample_vbat True to sample VBAT (rate-limited to >= 1 s).
 * @return Current power state after transition.
 */
enum tree_power_state tree_power_step(bool schedule_active, bool do_sample_vbat);

/**
 * @brief Inject a button event (used by SW1 ISR and native_sim / shell).
 */
void tree_power_inject_button(bool long_press);

/**
 * @brief Consume next pending button event (returns TREE_BTN_NONE if empty).
 */
enum tree_btn_event tree_power_pop_button_event(void);

/**
 * @brief Return true while 3-minute fast BLE pairing burst is active.
 */
bool tree_power_is_pairing_burst(void);

/**
 * @brief Return desired BLE advertising interval (ms) for current power state & config.
 *
 * Returns 0 when radio should be OFF (e.g. LOW_BAT_OFF, or sleep_adv_ms == 0).
 */
uint16_t tree_power_desired_ble_adv_ms(const struct tree_config *cfg);

/**
 * @brief Return current power state.
 */
enum tree_power_state tree_power_get_state(void);

/**
 * @brief Return human-readable state name.
 */
const char *tree_power_state_name(enum tree_power_state state);

/**
 * @brief Compute live power & AAA autonomy telemetry snapshot.
 */
void tree_power_get_telemetry(const struct tree_config *cfg, struct tree_power_telemetry *out);

#endif /* TREE_POWER_H_ */
