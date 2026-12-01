/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

#include "tree_proto.h"
#include "tree_schedule.h"
#include "tree_settings.h"

ZTEST(schedule_proto, test_daily_windows_and_midnight_wrap)
{
	struct tree_config cfg;

	tree_settings_fill_defaults(&cfg);
	cfg.tz_offset_min = 0; /* UTC for deterministic math */

	/* 05:59 -> sleep, 06:00 -> active, 09:00 -> sleep, 16:00 -> active, 23:59 -> active */
	int64_t midnight = 1796083200LL; /* 2026-12-01 00:00:00 UTC */

	zassert_false(tree_schedule_in_window(midnight + 5 * 3600 + 59 * 60, &cfg));
	zassert_true(tree_schedule_in_window(midnight + 6 * 3600, &cfg));
	zassert_false(tree_schedule_in_window(midnight + 9 * 3600, &cfg));
	zassert_false(tree_schedule_in_window(midnight + 15 * 3600 + 59 * 60, &cfg));
	zassert_true(tree_schedule_in_window(midnight + 16 * 3600, &cfg));
	zassert_true(tree_schedule_in_window(midnight + 23 * 3600 + 59 * 60, &cfg));

	/* Midnight wrap window: 22:00..02:00 */
	cfg.num_windows = 1U;
	cfg.windows[0] = (struct tree_window){ .start_min = 22U * 60U, .end_min = 2U * 60U };
	zassert_true(tree_schedule_in_window(midnight + 23 * 3600, &cfg));
	zassert_true(tree_schedule_in_window(midnight + 1 * 3600, &cfg));
	zassert_false(tree_schedule_in_window(midnight + 2 * 3600, &cfg));
}

ZTEST(schedule_proto, test_ble_binary_codecs_and_bounds)
{
	struct tree_config src;
	struct tree_config dst;
	uint8_t buf[TREE_PROTO_SCHEDULE_SIZE];

	tree_settings_fill_defaults(&src);
	src.effect_id = 4U;
	src.speed = 200U;
	src.twinkle_rate = 90U;
	src.current_cap_ua = 1500U;
	src.star_color = (struct tree_rgb){ 10, 20, 30 };

	zassert_equal(tree_proto_encode_appearance(&src, buf, sizeof(buf)),
		      TREE_PROTO_APPEARANCE_SIZE);
	tree_settings_fill_defaults(&dst);
	zassert_ok(tree_proto_decode_appearance(buf, TREE_PROTO_APPEARANCE_SIZE, &dst));
	zassert_equal(dst.effect_id, 4U);
	zassert_equal(dst.current_cap_ua, 1500U);
	zassert_equal(dst.star_color.g, 20U);

	/* Invalid length or invalid current cap (> 2000 uA) must fail */
	zassert_equal(tree_proto_decode_appearance(buf, 5U, &dst), -EINVAL);
	buf[4] = 0xD0U;
	buf[5] = 0x07U; /* 2000 -> ok */
	zassert_ok(tree_proto_decode_appearance(buf, TREE_PROTO_APPEARANCE_SIZE, &dst));
	buf[4] = 0xD1U; /* 2001 -> invalid */
	zassert_equal(tree_proto_decode_appearance(buf, TREE_PROTO_APPEARANCE_SIZE, &dst), -EINVAL);

	/* Schedule round-trip */
	int64_t epoch_in = 1796144400LL;
	int64_t epoch_out = 0;

	zassert_equal(tree_proto_encode_schedule(epoch_in, &src, buf, sizeof(buf)),
		      TREE_PROTO_SCHEDULE_SIZE);
	zassert_ok(tree_proto_decode_schedule(buf, TREE_PROTO_SCHEDULE_SIZE, &epoch_out, &dst));
	zassert_equal(epoch_out, epoch_in);
	zassert_equal(dst.num_windows, src.num_windows);
	zassert_equal(dst.windows[1].start_min, 960U);
}

ZTEST(schedule_proto, test_tlv_ble_sleep_adv_and_state_roundtrip)
{
	struct tree_config cfg;

	tree_settings_fill_defaults(&cfg);

	/* Set sleep adv to 5000 ms (0x1388 LE) and symmetry OFF via TLV */
	const uint8_t tlv_ok[] = {
		TREE_TLV_BLE_SLEEP_ADV_MS, 2U, 0x88U, 0x13U,
		TREE_TLV_SYMMETRY_MODE, 1U, 0x00U,
	};
	zassert_ok(tree_proto_apply_tlv(tlv_ok, sizeof(tlv_ok), &cfg));
	zassert_equal(cfg.ble_sleep_adv_ms, 5000U);
	zassert_false((cfg.flags & TREE_CFG_FLAG_SYMMETRY) != 0U);

	/* 0 ms (OFF) allowed for sleep adv, but 50 ms invalid */
	const uint8_t tlv_off[] = { TREE_TLV_BLE_SLEEP_ADV_MS, 2U, 0x00U, 0x00U };
	const uint8_t tlv_bad[] = { TREE_TLV_BLE_SLEEP_ADV_MS, 2U, 50U, 0x00U };

	zassert_ok(tree_proto_apply_tlv(tlv_off, sizeof(tlv_off), &cfg));
	zassert_equal(cfg.ble_sleep_adv_ms, 0U);
	zassert_equal(tree_proto_apply_tlv(tlv_bad, sizeof(tlv_bad), &cfg), -EINVAL);

	/* State packet round-trip */
	struct tree_proto_state st_in = {
		.version = TREE_PROTO_VERSION,
		.mode = TREE_PWR_SLEEP,
		.effect_id = 3U,
		.battery_pct = 74U,
		.vbat_mv = 2814U,
		.rail_ua = 0U,
		.cell_ua = 16U,
		.cap_ua = 1000U,
		.ble_adv_ms = 2000U,
		.autonomy_days_x10 = 363U,
		.local_time_min = 720U,
		.flags = 0x0101U,
	};
	struct tree_proto_state st_out = {0};
	uint8_t sbuf[TREE_PROTO_STATE_SIZE];

	zassert_equal(tree_proto_encode_state(&st_in, sbuf, sizeof(sbuf)),
		      TREE_PROTO_STATE_SIZE);
	zassert_ok(tree_proto_decode_state(sbuf, sizeof(sbuf), &st_out));
	zassert_equal(st_out.vbat_mv, 2814U);
	zassert_equal(st_out.autonomy_days_x10, 363U);
	zassert_equal(st_out.ble_adv_ms, 2000U);
}

ZTEST(schedule_proto, test_unsynced_clock_sleeps_and_rejects_bad_epoch_or_cal)
{
	struct tree_config cfg;

	tree_settings_fill_defaults(&cfg);
	tree_schedule_init();

	/* H2: Without time sync (and when DEMO_BOOT_TIME is off), should stay SLEEP unless previewed */
	tree_schedule_set_time(0);
	zassert_false(tree_schedule_is_time_valid());
	zassert_false(tree_schedule_should_be_active(&cfg));

	tree_schedule_set_override(TREE_SCHED_OVERRIDE_PREVIEW_ON, 60U);
	zassert_true(tree_schedule_should_be_active(&cfg));
	tree_schedule_clear_override();

	/* M6: Reject epochs before 2025 or after 2100 */
	uint8_t sbuf[TREE_PROTO_SCHEDULE_SIZE];

	zassert_equal(tree_proto_encode_schedule(100000LL, &cfg, sbuf, sizeof(sbuf)),
		      TREE_PROTO_SCHEDULE_SIZE);
	zassert_equal(tree_proto_decode_schedule(sbuf, sizeof(sbuf), NULL, &cfg), -EINVAL);

	/* C2: Reject extreme calibration TLV */
	const uint8_t bad_cal_tlv[] = {
		TREE_TLV_VBAT_CAL, 6U,
		0x40U, 0x42U, 0x0FU, 0x00U, /* 1,000,000 ppm */
		0x90U, 0xE8U,               /* -6000 mV */
	};
	zassert_equal(tree_proto_apply_tlv(bad_cal_tlv, sizeof(bad_cal_tlv), &cfg), -EINVAL);
}

ZTEST_SUITE(schedule_proto, NULL, NULL, NULL, NULL, NULL);
