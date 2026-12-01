/* SPDX-License-Identifier: Apache-2.0 */

#include "tree_power.h"
#include "tree_matrix.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && IS_ENABLED(CONFIG_ADC)
#include <zephyr/drivers/adc.h>
#endif

#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && IS_ENABLED(CONFIG_POWEROFF)
#include <zephyr/sys/poweroff.h>
#endif

LOG_MODULE_REGISTER(tree_power, LOG_LEVEL_INF);

#define PAIRING_BURST_MS    (3LL * 60LL * 1000LL)
#define BTN_LONG_PRESS_MS   1500LL
#define BTN_DEBOUNCE_MS     40LL
#define SIM_DEFAULT_VBAT_MV 2950U
#define ADC_FAULT_STREAK_MAX 3U
#define LOW_BAT_STREAK_MAX   3U
#define POWEROFF_GRACE_MS    5000LL

static enum tree_power_state g_state = TREE_PWR_BOOT;
static uint16_t g_vbat_mv = IS_ENABLED(CONFIG_TREE_SIM_BACKEND) ? SIM_DEFAULT_VBAT_MV : 0U;
static int64_t g_last_sample_ms = -TREE_VBAT_MIN_PERIOD_MS;
static int64_t g_pairing_until_ms;
static uint8_t g_adc_fail_streak;
static uint8_t g_low_bat_streak;
static bool g_adc_fault;
static atomic_t g_pending_btn = ATOMIC_INIT(TREE_BTN_NONE);

#if IS_ENABLED(CONFIG_TREE_SIM_BACKEND)
static uint16_t g_sim_vbat_mv = SIM_DEFAULT_VBAT_MV;
#endif

#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && IS_ENABLED(CONFIG_ADC) && \
	DT_NODE_EXISTS(DT_PATH(zephyr_user)) && DT_NODE_HAS_PROP(DT_PATH(zephyr_user), io_channels)
static const struct adc_dt_spec vbat_adc = ADC_DT_SPEC_GET_BY_IDX(DT_PATH(zephyr_user), 0);
static int16_t g_adc_sample_buf;
#endif

#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && DT_NODE_EXISTS(DT_ALIAS(sw0))
static const struct gpio_dt_spec sw1_gpio = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios);
static struct gpio_callback sw1_cb_data;
static int64_t g_press_start_ms;
static bool g_pressing;

static void sw1_long_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	if (g_pressing) {
		g_pressing = false;
		tree_power_inject_button(true);
	}
}

static K_WORK_DELAYABLE_DEFINE(g_sw1_long_work, sw1_long_work_handler);

static void sw1_debounce_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	int level = gpio_pin_get_dt(&sw1_gpio);

	if (level < 0) {
		return;
	}
	bool pressed = (level > 0);

	if (pressed && !g_pressing) {
		g_pressing = true;
		g_press_start_ms = k_uptime_get();
		(void)k_work_reschedule(&g_sw1_long_work, K_MSEC(BTN_LONG_PRESS_MS));
	} else if (!pressed && g_pressing) {
		g_pressing = false;
		(void)k_work_cancel_delayable(&g_sw1_long_work);
		int64_t held = k_uptime_get() - g_press_start_ms;

		tree_power_inject_button(held >= BTN_LONG_PRESS_MS);
	}
}

static K_WORK_DELAYABLE_DEFINE(g_sw1_debounce_work, sw1_debounce_work_handler);

static void sw1_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	(void)k_work_reschedule(&g_sw1_debounce_work, K_MSEC(BTN_DEBOUNCE_MS));
}
#endif

int tree_power_init(void)
{
	g_state = TREE_PWR_BOOT;
	g_last_sample_ms = -TREE_VBAT_MIN_PERIOD_MS;
	g_pairing_until_ms = 0;
	g_adc_fail_streak = 0U;
	g_low_bat_streak = 0U;
	g_adc_fault = false;

#if IS_ENABLED(CONFIG_TREE_SIM_BACKEND)
	g_vbat_mv = g_sim_vbat_mv;
#else
	g_vbat_mv = 0U;
#endif

#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && IS_ENABLED(CONFIG_ADC) && \
	DT_NODE_EXISTS(DT_PATH(zephyr_user)) && DT_NODE_HAS_PROP(DT_PATH(zephyr_user), io_channels)
	if (!adc_is_ready_dt(&vbat_adc)) {
		LOG_ERR("VBAT ADC device not ready");
		g_adc_fault = true;
	} else {
		int rc = adc_channel_setup_dt(&vbat_adc);

		if (rc < 0) {
			LOG_ERR("adc_channel_setup_dt failed: %d", rc);
			g_adc_fault = true;
		}
	}
#endif

#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && DT_NODE_EXISTS(DT_ALIAS(sw0))
	if (gpio_is_ready_dt(&sw1_gpio)) {
		int rc = gpio_pin_configure_dt(&sw1_gpio, GPIO_INPUT);

		if (rc == 0) {
			rc = gpio_pin_interrupt_configure_dt(&sw1_gpio, GPIO_INT_EDGE_BOTH);
		}
		if (rc == 0) {
			gpio_init_callback(&sw1_cb_data, sw1_isr, BIT(sw1_gpio.pin));
			(void)gpio_add_callback(sw1_gpio.port, &sw1_cb_data);
		}
	}
#endif

	return 0;
}

static uint16_t apply_vbat_calibration(int32_t raw_mv)
{
	struct tree_config cfg;

	tree_settings_get(&cfg);
	int64_t scaled = ((int64_t)raw_mv * (int64_t)cfg.vbat_cal_gain_ppm) / 1000000LL;

	scaled += (int64_t)cfg.vbat_cal_offset_mv;
	if (scaled < 0) {
		return 0U;
	}
	if (scaled > 6000) {
		return 6000U;
	}
	return (uint16_t)scaled;
}

int tree_power_sample_vbat_mv(uint16_t *out_mv)
{
	int64_t now = k_uptime_get();

	/* Rule 5 (D26): never sample faster than once per second (tau = 110 ms, 7*tau = 0.77 s) */
	if (g_last_sample_ms >= 0 && (now - g_last_sample_ms) < TREE_VBAT_MIN_PERIOD_MS) {
		if (out_mv != NULL) {
			*out_mv = g_vbat_mv;
		}
		return g_adc_fault ? -EIO : 0;
	}

	/* Rule 14: stop LED scan (all lines Hi-Z) around SAADC sampling */
	tree_matrix_pause_for_adc();

	int32_t pack_mv = 0;
	int rc = 0;

#if IS_ENABLED(CONFIG_TREE_SIM_BACKEND)
	pack_mv = (int32_t)g_sim_vbat_mv;
#elif IS_ENABLED(CONFIG_ADC) && DT_NODE_EXISTS(DT_PATH(zephyr_user)) && \
	DT_NODE_HAS_PROP(DT_PATH(zephyr_user), io_channels)
	if (!adc_is_ready_dt(&vbat_adc)) {
		rc = -ENODEV;
	} else {
		struct adc_sequence seq = {
			.buffer = &g_adc_sample_buf,
			.buffer_size = sizeof(g_adc_sample_buf),
		};

		rc = adc_sequence_init_dt(&vbat_adc, &seq);
		if (rc == 0) {
			rc = adc_read_dt(&vbat_adc, &seq);
		}
		if (rc == 0) {
			int32_t mv = (int32_t)g_adc_sample_buf;

			rc = adc_raw_to_millivolts_dt(&vbat_adc, &mv);
			if (rc == 0) {
				/* 2 x 2.2 M divider halves battery voltage */
				pack_mv = mv * 2;
			}
		}
	}
#else
	/* Hardware target without ADC configured (e.g., nrf54l15dk bringup) */
	pack_mv = SIM_DEFAULT_VBAT_MV;
#endif

	tree_matrix_resume_after_adc();

	if (rc == 0) {
		g_vbat_mv = apply_vbat_calibration(pack_mv);
		g_last_sample_ms = now;
		g_adc_fail_streak = 0U;
		g_adc_fault = false;
	} else {
		if (g_adc_fail_streak < UINT8_MAX) {
			g_adc_fail_streak++;
		}
		if (g_adc_fail_streak >= ADC_FAULT_STREAK_MAX) {
			g_adc_fault = true;
		}
	}

	if (out_mv != NULL) {
		*out_mv = g_vbat_mv;
	}
	return rc;
}

void tree_power_sim_set_vbat_mv(uint16_t vbat_mv)
{
#if IS_ENABLED(CONFIG_TREE_SIM_BACKEND)
	if (vbat_mv < 1000U) {
		vbat_mv = 1000U;
	} else if (vbat_mv > 4500U) {
		vbat_mv = 4500U;
	}
	g_sim_vbat_mv = vbat_mv;
	g_vbat_mv = apply_vbat_calibration((int32_t)vbat_mv);
	g_last_sample_ms = k_uptime_get();
	g_adc_fail_streak = 0U;
	g_adc_fault = false;
#else
	ARG_UNUSED(vbat_mv);
#endif
}

static void enter_sleep_common(void)
{
	(void)tree_matrix_stop_scan();
	(void)tree_matrix_set_tps_sel(false);
}

static int enter_active_common(void)
{
	int rc = tree_matrix_set_tps_sel(true);

	if (rc < 0) {
		enter_sleep_common();
		return rc;
	}
	/* Rule 3: wait >= 1 ms after SEL high (0.79 ms TPS63900 DVS step) */
	k_msleep(2);
	rc = tree_matrix_start_scan();
	if (rc < 0) {
		enter_sleep_common();
		return rc;
	}
	return 0;
}

#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && IS_ENABLED(CONFIG_POWEROFF)
static void arm_sw1_system_off_wake(void)
{
#if DT_NODE_EXISTS(DT_ALIAS(sw0))
	if (gpio_is_ready_dt(&sw1_gpio)) {
		(void)gpio_pin_interrupt_configure_dt(&sw1_gpio, GPIO_INT_LEVEL_ACTIVE);
	}
#endif
}
#endif

enum tree_power_state tree_power_step(bool schedule_active, bool do_sample_vbat)
{
	if (do_sample_vbat || g_state == TREE_PWR_BOOT) {
		uint16_t mv = g_vbat_mv;
		int rc = tree_power_sample_vbat_mv(&mv);

		if (rc < 0 && (g_adc_fault || g_vbat_mv == 0U)) {
			/* H1 fail-safe: ADC failure keeps rail at 3.0 V and LEDs off */
			enter_sleep_common();
			g_state = TREE_PWR_SLEEP;
			return g_state;
		}
	}

	if (g_adc_fault) {
		enter_sleep_common();
		g_state = TREE_PWR_SLEEP;
		return g_state;
	}

	/* Rule 4: Pack cut-off at 2.0 V, re-arm at 2.2 V hysteresis */
	if (g_vbat_mv < TREE_VBAT_CUTOFF_MV) {
		if (g_low_bat_streak < UINT8_MAX) {
			g_low_bat_streak++;
		}
		if (g_state != TREE_PWR_LOW_BAT_OFF) {
			enter_sleep_common();
			g_state = TREE_PWR_LOW_BAT_OFF;
			LOG_WRN("Battery cut-off (%u mV < %u mV) -> LOW_BAT_OFF",
				g_vbat_mv, TREE_VBAT_CUTOFF_MV);
		}
#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && IS_ENABLED(CONFIG_POWEROFF)
		if (g_low_bat_streak >= LOW_BAT_STREAK_MAX &&
		    k_uptime_get() >= POWEROFF_GRACE_MS) {
			arm_sw1_system_off_wake();
			sys_poweroff();
		}
#endif
		return g_state;
	}

	g_low_bat_streak = 0U;

	if (g_state == TREE_PWR_LOW_BAT_OFF && g_vbat_mv < TREE_VBAT_REARM_MV) {
		return g_state;
	}

	enum tree_power_state target = schedule_active ? TREE_PWR_ACTIVE : TREE_PWR_SLEEP;

	if (target != g_state) {
		if (target == TREE_PWR_ACTIVE) {
			if (enter_active_common() == 0) {
				g_state = TREE_PWR_ACTIVE;
				LOG_INF("Power -> ACTIVE (3.5 V, VBAT=%u mV)", g_vbat_mv);
			} else {
				g_state = TREE_PWR_SLEEP;
				LOG_ERR("Failed entering ACTIVE -> fallback SLEEP");
			}
		} else {
			enter_sleep_common();
			g_state = TREE_PWR_SLEEP;
			LOG_INF("Power -> SLEEP (3.0 V, VBAT=%u mV)", g_vbat_mv);
		}
	}

	return g_state;
}

void tree_power_inject_button(bool long_press)
{
	if (long_press) {
		g_pairing_until_ms = k_uptime_get() + PAIRING_BURST_MS;
		atomic_set(&g_pending_btn, TREE_BTN_LONG_PRESS);
	} else {
		atomic_set(&g_pending_btn, TREE_BTN_SHORT_PRESS);
	}
}

enum tree_btn_event tree_power_pop_button_event(void)
{
	return (enum tree_btn_event)atomic_set(&g_pending_btn, TREE_BTN_NONE);
}

bool tree_power_is_pairing_burst(void)
{
	return g_pairing_until_ms > 0 && k_uptime_get() < g_pairing_until_ms;
}

uint16_t tree_power_desired_ble_adv_ms(const struct tree_config *cfg)
{
	if (g_state == TREE_PWR_LOW_BAT_OFF) {
		return 0U;
	}
	if (tree_power_is_pairing_burst()) {
		return 150U;
	}
	if (cfg == NULL) {
		return 1000U;
	}
	if (g_state == TREE_PWR_ACTIVE) {
		return cfg->ble_active_adv_ms;
	}
	return cfg->ble_sleep_adv_ms;
}

enum tree_power_state tree_power_get_state(void)
{
	return g_state;
}

const char *tree_power_state_name(enum tree_power_state state)
{
	switch (state) {
	case TREE_PWR_BOOT:
		return "BOOT";
	case TREE_PWR_ACTIVE:
		return "ACTIVE";
	case TREE_PWR_SLEEP:
		return "SLEEP";
	case TREE_PWR_LOW_BAT_OFF:
		return "LOW_BAT_OFF";
	default:
		return "UNKNOWN";
	}
}

static uint8_t estimate_aaa_pct(uint16_t vbat_mv)
{
	if (vbat_mv <= 2000U) {
		return 0U;
	}
	if (vbat_mv >= 3100U) {
		return 100U;
	}
	return (uint8_t)(((uint32_t)(vbat_mv - 2000U) * 100U) / 1100U);
}

static uint32_t total_active_minutes(const struct tree_config *cfg)
{
	if (cfg == NULL || cfg->num_windows == 0U) {
		return 660U; /* 11 h default */
	}
	uint32_t total = 0U;

	for (uint8_t i = 0U; i < cfg->num_windows && i < TREE_MAX_WINDOWS; i++) {
		uint16_t s = cfg->windows[i].start_min;
		uint16_t e = cfg->windows[i].end_min;

		if (s == e) {
			continue;
		}
		if (s < e) {
			total += (uint32_t)(e - s);
		} else {
			total += (uint32_t)((1440U - s) + e);
		}
	}
	if (total > 1440U) {
		total = 1440U;
	}
	return total;
}

void tree_power_get_telemetry(const struct tree_config *cfg, struct tree_power_telemetry *out)
{
	if (out == NULL) {
		return;
	}

	struct tree_matrix_stats mstats;

	tree_matrix_get_stats(&mstats);

	uint16_t sleep_adv_ms = (cfg != NULL) ? cfg->ble_sleep_adv_ms : 2000U;
	uint32_t sleep_ble_ua = (sleep_adv_ms == 0U) ? 0U : (25000U / (uint32_t)sleep_adv_ms);
	/* 3.72 uA base sleep (GRTC 2.14 + TPS 0.075 + divider 0.68 + leak) converted at cell */
	uint32_t sleep_ua = 4U + sleep_ble_ua;
	uint32_t rail_ua = (g_state == TREE_PWR_ACTIVE) ? mstats.est_rail_ua : 0U;
	uint32_t vbat = (g_vbat_mv > 1200U) ? g_vbat_mv : 2000U;

	/* Cell current = (I_led + I_nrf_active 580 uA) * 3.5 V / (V_cell * 0.85) */
	uint32_t active_total_rail_ua = mstats.est_rail_ua + 580U;
	uint32_t est_active_cell_ua =
		(uint32_t)(((uint64_t)active_total_rail_ua * 3500ULL) / ((uint64_t)vbat * 85ULL / 100ULL));

	uint32_t live_cell_ua = (g_state == TREE_PWR_ACTIVE) ? est_active_cell_ua : sleep_ua;
	uint32_t active_min = total_active_minutes(cfg);
	uint32_t sleep_min = 1440U - active_min;

	/* Daily average cell current using active window ratio */
	uint64_t daily_avg_ua = ((uint64_t)est_active_cell_ua * (uint64_t)active_min +
				 (uint64_t)sleep_ua * (uint64_t)sleep_min) /
				1440ULL;

	if (daily_avg_ua < 1ULL) {
		daily_avg_ua = 1ULL;
	}

	/* 1250 mAh * 80% usable = 1,000,000 uAh */
	uint64_t hours_x10 = (1000000ULL * 10ULL) / daily_avg_ua;
	uint32_t days_x10 = (uint32_t)(hours_x10 / 24ULL);

	if (days_x10 > 9999U) {
		days_x10 = 9999U;
	}

	out->state = g_state;
	out->vbat_mv = g_vbat_mv;
	out->battery_pct = estimate_aaa_pct(g_vbat_mv);
	out->tps_sel = mstats.tps_sel;
	out->pairing_burst = tree_power_is_pairing_burst();
	out->adc_fault = g_adc_fault;
	out->rail_ua = rail_ua;
	out->cell_ua = live_cell_ua;
	out->sleep_ua = sleep_ua;
	out->ble_adv_ms = tree_power_desired_ble_adv_ms(cfg);
	out->autonomy_days_x10 = (uint16_t)days_x10;
}
