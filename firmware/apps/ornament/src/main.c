/* SPDX-License-Identifier: Apache-2.0 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>

#if IS_ENABLED(CONFIG_WATCHDOG)
#include <zephyr/drivers/watchdog.h>
#endif

#include "tree_ble.h"
#include "tree_effects.h"
#include "tree_matrix.h"
#include "tree_power.h"
#include "tree_proto.h"
#include "tree_schedule.h"
#include "tree_settings.h"

#if IS_ENABLED(CONFIG_TREE_SIM_BRIDGE)
#include "sim_bridge.h"
#endif

LOG_MODULE_REGISTER(tree_app, LOG_LEVEL_INF);

/* Variant B (Rules 7 & 9), DCDC (Rule 13), and LFRC fallback (Rule 15) are gated off
 * until bench bring-up; fail the build if flipped on accidentally before implementation.
 */
BUILD_ASSERT(!IS_ENABLED(CONFIG_TREE_HW_VARIANT_B),
	     "Variant B charger sensing (Rules 7 & 9) is not implemented yet");
BUILD_ASSERT(!IS_ENABLED(CONFIG_TREE_ENABLE_DCDC),
	     "Enable DCDC via conf/dcdc.overlay only after Rule 13 bench measurement");
BUILD_ASSERT(!IS_ENABLED(CONFIG_TREE_LFCLK_RC_FALLBACK),
	     "LFRC fallback (Rule 15) is not wired until bench LFCLK drift check");

#if IS_ENABLED(CONFIG_WATCHDOG) && DT_HAS_ALIAS(watchdog0)
static const struct device *const wdt_dev = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static int wdt_channel_id = -1;

static void init_watchdog(void)
{
	if (!device_is_ready(wdt_dev)) {
		return;
	}
	struct wdt_timeout_cfg wdt_cfg = {
		.window = { .min = 0U, .max = 15000U },
		.callback = NULL,
		.flags = WDT_FLAG_RESET_SOC,
	};

	wdt_channel_id = wdt_install_timeout(wdt_dev, &wdt_cfg);
	if (wdt_channel_id >= 0) {
		(void)wdt_setup(wdt_dev, WDT_OPT_PAUSE_HALTED_BY_DBG);
	}
}

static void feed_watchdog(void)
{
	if (wdt_channel_id >= 0) {
		(void)wdt_feed(wdt_dev, wdt_channel_id);
	}
}
#else
static inline void init_watchdog(void) {}
static inline void feed_watchdog(void) {}
#endif

static void configure_variant_inputs(void)
{
#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && DT_NODE_EXISTS(DT_PATH(zephyr_user))
#if IS_ENABLED(CONFIG_TREE_HW_VARIANT_A)
	/* Rule 8 (DS-B5): plain input, no pull, no SENSE wake on variant A */
	static const struct gpio_dt_spec vbus_det =
		GPIO_DT_SPEC_GET_OR(DT_PATH(zephyr_user), vbus_det_gpios, {0});
	static const struct gpio_dt_spec chg_stat =
		GPIO_DT_SPEC_GET_OR(DT_PATH(zephyr_user), chg_stat_gpios, {0});

	if (vbus_det.port != NULL && gpio_is_ready_dt(&vbus_det)) {
		(void)gpio_pin_configure_dt(&vbus_det, GPIO_INPUT);
	}
	if (chg_stat.port != NULL && gpio_is_ready_dt(&chg_stat)) {
		(void)gpio_pin_configure_dt(&chg_stat, GPIO_INPUT);
	}
#endif
#endif
}

static void handle_button_events(struct tree_config *cfg)
{
	enum tree_btn_event ev = tree_power_pop_button_event();

	if (ev == TREE_BTN_NONE) {
		return;
	}
	if (ev == TREE_BTN_LONG_PRESS) {
		LOG_INF("SW1 long press -> 3-min fast BLE pairing + preview");
		if (tree_power_get_state() == TREE_PWR_SLEEP) {
			tree_schedule_set_override(TREE_SCHED_OVERRIDE_PREVIEW_ON, 180U);
		}
		return;
	}

	/* Short press: wake preview if sleeping, otherwise cycle festive effects */
	if (tree_power_get_state() == TREE_PWR_SLEEP) {
		LOG_INF("SW1 short press -> 5-min preview");
		tree_schedule_set_override(TREE_SCHED_OVERRIDE_PREVIEW_ON, 300U);
	} else {
		cfg->effect_id = (cfg->effect_id + 1U) % (TREE_EFFECT_COUNT - 1U);
		(void)tree_settings_set(cfg, true);
		LOG_INF("SW1 short press -> effect %u (%s)", cfg->effect_id,
			tree_effects_name(cfg->effect_id));
	}
}

#if IS_ENABLED(CONFIG_SHELL)
static int cmd_tree_info(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	struct tree_config cfg;
	struct tree_power_telemetry tel;

	tree_settings_get(&cfg);
	tree_power_get_telemetry(&cfg, &tel);

	shell_print(sh, "TREE-01 firmware");
	shell_print(sh, "  Board        : %s", CONFIG_BOARD_TARGET);
	shell_print(sh, "  HW variant   : %s", IS_ENABLED(CONFIG_TREE_HW_VARIANT_A) ? "A (2xAAA)" : "B (Li-ion)");
	shell_print(sh, "  State        : %s (TPS_SEL=%d, adc_fault=%d)",
		    tree_power_state_name(tel.state), tel.tps_sel ? 1 : 0, tel.adc_fault ? 1 : 0);
	shell_print(sh, "  VBAT         : %u mV (%u%%)", tel.vbat_mv, tel.battery_pct);
	shell_print(sh, "  Rail / Cell  : %u uA / %u uA (cap %u uA)", tel.rail_ua, tel.cell_ua, cfg.current_cap_ua);
	shell_print(sh, "  Sleep / Adv  : %u uA / %u ms (sleep_adv=%u ms)",
		    tel.sleep_ua, tel.ble_adv_ms, cfg.ble_sleep_adv_ms);
	shell_print(sh, "  Autonomy est : %u.%u days", tel.autonomy_days_x10 / 10U, tel.autonomy_days_x10 % 10U);
	shell_print(sh, "  Effect       : %u (%s)", cfg.effect_id, tree_effects_name(cfg.effect_id));
	return 0;
}

static int cmd_tree_matrix(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);

	shell_print(sh, "LED lines L1..L8 on P1: %u,%u,%u,%u,%u,%u,%u,%u",
		    tree_line_p1_pins[0], tree_line_p1_pins[1], tree_line_p1_pins[2],
		    tree_line_p1_pins[3], tree_line_p1_pins[4], tree_line_p1_pins[5],
		    tree_line_p1_pins[6], tree_line_p1_pins[7]);
	shell_print(sh, "Slots (%u total, showing first 6):", TREE_SLOT_COUNT);
	for (uint8_t i = 0; i < 6U; i++) {
		const struct tree_slot_def *s = tree_matrix_get_slot(i);

		shell_print(sh, "  [%2u] D%u-%s : L%u -> L%u", i, s->led + 1U,
			    tree_matrix_color_name(s->color), s->anode_line + 1U,
			    s->cathode_line + 1U);
	}
	return 0;
}

static int cmd_tree_effect(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		shell_error(sh, "Usage: tree effect <0..%d>", TREE_EFFECT_COUNT - 1);
		return -EINVAL;
	}
	long id = strtol(argv[1], NULL, 10);

	if (id < 0 || id >= TREE_EFFECT_COUNT) {
		shell_error(sh, "Invalid effect");
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.effect_id = (uint8_t)id;
	(void)tree_settings_set(&cfg, true);
	shell_print(sh, "Effect -> %u (%s)", cfg.effect_id, tree_effects_name(cfg.effect_id));
	return 0;
}

static int cmd_tree_cap(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		shell_error(sh, "Usage: tree cap <ua>");
		return -EINVAL;
	}
	long ua = strtol(argv[1], NULL, 10);
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.current_cap_ua = (uint16_t)CLAMP(ua, 100, 2000);
	tree_matrix_set_cap_ua(cfg.current_cap_ua);
	(void)tree_settings_set(&cfg, true);
	shell_print(sh, "Current cap -> %u uA", cfg.current_cap_ua);
	return 0;
}

static int cmd_tree_adv(const struct shell *sh, size_t argc, char **argv)
{
	if (argc < 2 || argc > 3) {
		shell_error(sh, "Usage: tree adv <sleep_ms (0 or 200..10000)> [active_ms (200..10000)]");
		return -EINVAL;
	}
	long sleep_ms = strtol(argv[1], NULL, 10);

	if (sleep_ms != 0 && (sleep_ms < 200 || sleep_ms > 10000)) {
		shell_error(sh, "sleep_ms must be 0 or 200..10000");
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	if (argc == 3) {
		long active_ms = strtol(argv[2], NULL, 10);

		if (active_ms < 200 || active_ms > 10000) {
			shell_error(sh, "active_ms must be 200..10000");
			return -EINVAL;
		}
		cfg.ble_active_adv_ms = (uint16_t)active_ms;
	}
	cfg.ble_sleep_adv_ms = (uint16_t)sleep_ms;
	(void)tree_settings_set(&cfg, true);
	shell_print(sh, "BLE adv sleep=%u ms active=%u ms",
		    cfg.ble_sleep_adv_ms, cfg.ble_active_adv_ms);
	return 0;
}

static int cmd_tree_vbat(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	uint16_t mv = 0U;
	int rc = tree_power_sample_vbat_mv(&mv);

	shell_print(sh, "VBAT=%u mV (rc=%d)", mv, rc);
	return rc;
}

static int cmd_tree_btn(const struct shell *sh, size_t argc, char **argv)
{
	bool is_long = (argc >= 2 && strcmp(argv[1], "long") == 0);

	tree_power_inject_button(is_long);
	shell_print(sh, "Injected SW1 %s press", is_long ? "long" : "short");
	return 0;
}

static int cmd_tree_save(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	int rc = tree_settings_save_now();

	shell_print(sh, "Settings save rc=%d", rc);
	return rc;
}

static int cmd_tree_reset(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	int rc = tree_settings_reset_defaults(true);

	tree_schedule_clear_override();
	shell_print(sh, "Factory defaults restored (rc=%d)", rc);
	return rc;
}

SHELL_STATIC_SUBCMD_SET_CREATE(
	sub_tree,
	SHELL_CMD(info, NULL, "Print firmware & telemetry summary", cmd_tree_info),
	SHELL_CMD(matrix, NULL, "Print LED pin map and sample slots", cmd_tree_matrix),
	SHELL_CMD(effect, NULL, "Set effect <0..6>", cmd_tree_effect),
	SHELL_CMD(cap, NULL, "Set LED rail cap <ua>", cmd_tree_cap),
	SHELL_CMD(adv, NULL, "Set BLE adv <sleep_ms> [active_ms]", cmd_tree_adv),
	SHELL_CMD(vbat, NULL, "Sample VBAT (Rule 5 & 14)", cmd_tree_vbat),
	SHELL_CMD(btn, NULL, "Simulate SW1 <short|long>", cmd_tree_btn),
	SHELL_CMD(save, NULL, "Persist settings now", cmd_tree_save),
	SHELL_CMD(reset, NULL, "Restore defaults", cmd_tree_reset),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(tree, &sub_tree, "TREE-01 bring-up commands", NULL);
#endif /* CONFIG_SHELL */

int main(void)
{
	/* Rule 12: TPS_SEL low and all 8 LED lines Hi-Z before anything else */
	int rc = tree_matrix_init_safe();

	if (rc < 0) {
		LOG_ERR("Safe boot failed: %d", rc);
		return rc;
	}

	configure_variant_inputs();
	init_watchdog();
	(void)tree_settings_init();
	tree_schedule_init();
	(void)tree_power_init();

	struct tree_config cfg;

	tree_settings_get(&cfg);
	if (CONFIG_TREE_BLE_SLEEP_ADV_INTERVAL_MS != 2000 && cfg.ble_sleep_adv_ms == 2000U) {
		cfg.ble_sleep_adv_ms = (uint16_t)CONFIG_TREE_BLE_SLEEP_ADV_INTERVAL_MS;
		(void)tree_settings_set(&cfg, false);
	}
	tree_matrix_set_cap_ua(cfg.current_cap_ua);

#if IS_ENABLED(CONFIG_BT)
	rc = tree_ble_init();
	if (rc < 0) {
		LOG_WRN("BLE init failed: %d", rc);
	}
#endif

	LOG_INF("TREE-01 booted (%s)", CONFIG_BOARD_TARGET);

	int64_t last_vbat_poll_ms = -60000LL;
	int64_t last_ble_notify_ms = 0;
	int64_t last_sim_emit_ms = 0;
	uint16_t last_adv_ms = 0xFFFFU;
	enum tree_power_state prev_pstate = TREE_PWR_BOOT;
	struct tree_rgb frame[TREE_LED_COUNT];

	while (true) {
		int64_t now_ms = k_uptime_get();

		feed_watchdog();
		tree_settings_get(&cfg);
		handle_button_events(&cfg);
		tree_settings_get(&cfg);
		tree_matrix_set_cap_ua(cfg.current_cap_ua);

		bool want_active = tree_schedule_should_be_active(&cfg);
		int64_t vbat_period = IS_ENABLED(CONFIG_TREE_SIM_BACKEND) ? 1000LL : 60000LL;
		bool sample_now = (now_ms - last_vbat_poll_ms) >= vbat_period;

		enum tree_power_state pstate = tree_power_step(want_active, sample_now);

		if (sample_now) {
			last_vbat_poll_ms = now_ms;
		}

		if (pstate == TREE_PWR_ACTIVE) {
			tree_effects_render(now_ms, &cfg, frame);
			tree_matrix_submit_frame(frame);
		} else if (prev_pstate == TREE_PWR_ACTIVE || prev_pstate == TREE_PWR_BOOT) {
			tree_matrix_clear();
		}
		prev_pstate = pstate;

#if IS_ENABLED(CONFIG_BT)
		uint16_t want_adv_ms = tree_power_desired_ble_adv_ms(&cfg);

		if (want_adv_ms != last_adv_ms) {
			if (tree_ble_set_adv_interval(want_adv_ms) == 0) {
				last_adv_ms = want_adv_ms;
			}
		}
		int64_t notify_period = tree_ble_is_connected() ? 1000LL : 60000LL;

		if ((now_ms - last_ble_notify_ms) >= notify_period) {
			tree_ble_notify_state();
			last_ble_notify_ms = now_ms;
		}
#else
		ARG_UNUSED(last_ble_notify_ms);
		ARG_UNUSED(last_adv_ms);
#endif

#if IS_ENABLED(CONFIG_TREE_SIM_BRIDGE)
		if ((now_ms - last_sim_emit_ms) >= 40LL) {
			struct tree_power_telemetry tel;

			tree_power_get_telemetry(&cfg, &tel);
			sim_bridge_emit(&cfg, &tel);
			last_sim_emit_ms = now_ms;
		}
#else
		ARG_UNUSED(last_sim_emit_ms);
#endif

		if (pstate == TREE_PWR_ACTIVE) {
			k_msleep(20);
		} else if (IS_ENABLED(CONFIG_TREE_SIM_BACKEND)) {
			k_msleep(40);
		} else {
			/* Sleep up to 5 s so WDT stays fed and PM enters low-power System ON */
			k_msleep(5000);
		}
	}

	return 0;
}
