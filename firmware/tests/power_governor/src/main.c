/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include "tree_matrix.h"
#include "tree_power.h"
#include "tree_settings.h"

ZTEST(power_governor, test_rule3_scan_requires_tps_sel)
{
	zassert_ok(tree_matrix_init_safe());
	zassert_equal(tree_matrix_start_scan(), -EPERM,
		      "Scan must be rejected while TPS_SEL is low");

	zassert_ok(tree_matrix_set_tps_sel(true));
	zassert_ok(tree_matrix_start_scan());

	struct tree_matrix_stats st;

	tree_matrix_get_stats(&st);
	zassert_true(st.tps_sel);
	zassert_true(st.scanning);

	/* Lowering TPS_SEL must stop scan cleanly */
	zassert_ok(tree_matrix_set_tps_sel(false));
	tree_matrix_get_stats(&st);
	zassert_false(st.tps_sel);
	zassert_false(st.scanning);
}

ZTEST(power_governor, test_rule10_hard_current_cap_scaling)
{
	zassert_ok(tree_matrix_init_safe());
	tree_matrix_set_cap_ua(1000U);

	struct tree_rgb all_white[TREE_LED_COUNT];

	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		all_white[i] = (struct tree_rgb){ 255, 255, 255 };
	}

	tree_matrix_submit_frame(all_white);

	struct tree_matrix_stats st;

	tree_matrix_get_stats(&st);
	zassert_true(st.est_rail_ua <= 1000U, "Estimated %u uA > 1000 uA cap", st.est_rail_ua);
	zassert_true(st.est_rail_ua > 850U, "Governor over-throttled to %u uA", st.est_rail_ua);
	zassert_true(st.scale_q15 < 32768U, "Expected throttling on full white frame");
	zassert_equal(st.active_slots, 48U);

	/* Hard ceiling clamp at 2000 uA even if caller asks for more */
	tree_matrix_set_cap_ua(5000U);
	zassert_equal(tree_matrix_get_cap_ua(), 2000U);
	tree_matrix_submit_frame(all_white);
	tree_matrix_get_stats(&st);
	zassert_true(st.est_rail_ua <= 2000U, "Estimated %u uA > 2000 uA hard limit", st.est_rail_ua);
}

ZTEST(power_governor, test_sparse_zero_slots_and_adc_pause)
{
	zassert_ok(tree_matrix_init_safe());
	zassert_ok(tree_matrix_set_tps_sel(true));
	zassert_ok(tree_matrix_start_scan());

	struct tree_rgb sparse[TREE_LED_COUNT] = {0};

	sparse[0] = (struct tree_rgb){ 255, 0, 0 }; /* Only D1-R active */
	tree_matrix_submit_frame(sparse);

	struct tree_matrix_stats st;

	tree_matrix_get_stats(&st);
	zassert_equal(st.active_slots, 1U, "Expected 1 active slot, got %u", st.active_slots);

	/* Rule 14: pause for ADC stops scan, resume restores scan */
	tree_matrix_pause_for_adc();
	tree_matrix_get_stats(&st);
	zassert_true(st.adc_paused);
	zassert_false(st.scanning);

	tree_matrix_resume_after_adc();
	tree_matrix_get_stats(&st);
	zassert_false(st.adc_paused);
	zassert_true(st.scanning);
	zassert_ok(tree_matrix_stop_scan());
}

ZTEST(power_governor, test_rule4_cutoff_and_hysteresis)
{
	zassert_ok(tree_matrix_init_safe());
	zassert_ok(tree_settings_init());
	zassert_ok(tree_power_init());

	tree_power_sim_set_vbat_mv(2900U);
	zassert_equal(tree_power_step(true, false), TREE_PWR_ACTIVE);

	/* Drop below 2.0 V -> LOW_BAT_OFF */
	tree_power_sim_set_vbat_mv(1980U);
	zassert_equal(tree_power_step(true, false), TREE_PWR_LOW_BAT_OFF);

	/* Stay locked out at 2.10 V (< 2.20 V re-arm hysteresis) */
	tree_power_sim_set_vbat_mv(2100U);
	zassert_equal(tree_power_step(true, false), TREE_PWR_LOW_BAT_OFF);

	/* Re-arm at >= 2.20 V */
	tree_power_sim_set_vbat_mv(2250U);
	zassert_equal(tree_power_step(true, false), TREE_PWR_ACTIVE);
}

ZTEST(power_governor, test_subfloor_pwm_zeroed_and_vbat_cal_clamped)
{
	zassert_ok(tree_matrix_init_safe());
	tree_matrix_set_cap_ua(2000U);

	/* Very dim RGB value produces post-gamma/WB PWM < 16 -> clamped to 0 (H7) */
	struct tree_rgb dim[TREE_LED_COUNT] = {0};

	dim[0] = (struct tree_rgb){ 10, 10, 10 };
	tree_matrix_submit_frame(dim);

	uint8_t pwms[TREE_SLOT_COUNT];

	tree_matrix_get_slot_pwms(pwms);
	for (uint8_t i = 0U; i < TREE_SLOT_COUNT; i++) {
		zassert_true(pwms[i] == 0U || pwms[i] >= 16U,
			     "Slot %u below 6us safe floor: %u", i, pwms[i]);
	}

	/* C2: sanitize_config must clamp extreme calibration offsets to +-300 mV */
	struct tree_config cfg;

	tree_settings_fill_defaults(&cfg);
	cfg.vbat_cal_offset_mv = -6000;
	cfg.vbat_cal_gain_ppm = 500000;
	zassert_ok(tree_settings_set(&cfg, false));
	tree_settings_get(&cfg);
	zassert_equal(cfg.vbat_cal_offset_mv, TREE_VBAT_CAL_OFF_MIN_MV);
	zassert_equal(cfg.vbat_cal_gain_ppm, 1000000);
}

ZTEST_SUITE(power_governor, NULL, NULL, NULL, NULL, NULL);
