/* SPDX-License-Identifier: Apache-2.0 */

#include "sim_bridge.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>

#include "tree_effects.h"
#include "tree_matrix.h"
#include "tree_proto.h"
#include "tree_schedule.h"

static bool parse_hex_rgb(const char *hex, struct tree_rgb *out)
{
	if (hex == NULL || out == NULL || strlen(hex) != 6U) {
		return false;
	}
	char *end = NULL;
	unsigned long v = strtoul(hex, &end, 16);

	if (end == NULL || *end != '\0') {
		return false;
	}
	out->r = (uint8_t)((v >> 16) & 0xFFUL);
	out->g = (uint8_t)((v >> 8) & 0xFFUL);
	out->b = (uint8_t)(v & 0xFFUL);
	return true;
}

static size_t parse_hex_bytes(const char *hex, uint8_t *out, size_t max_len)
{
	if (hex == NULL || out == NULL) {
		return 0U;
	}
	size_t slen = strlen(hex);

	if ((slen % 2U) != 0U || slen == 0U || (slen / 2U) > max_len) {
		return 0U;
	}
	for (size_t i = 0U; i < slen / 2U; i++) {
		char tmp[3] = { hex[i * 2U], hex[i * 2U + 1U], '\0' };
		char *end = NULL;
		unsigned long b = strtoul(tmp, &end, 16);

		if (end == NULL || *end != '\0') {
			return 0U;
		}
		out[i] = (uint8_t)b;
	}
	return slen / 2U;
}

void sim_bridge_emit(const struct tree_config *cfg, const struct tree_power_telemetry *tel)
{
	struct tree_rgb leds[TREE_LED_COUNT];
	struct tree_matrix_stats mstats;

	tree_matrix_get_rendered_rgb(leds);
	tree_matrix_get_stats(&mstats);

	int64_t now = tree_schedule_now_epoch();
	uint32_t local_sec = tree_schedule_local_sec_of_day(now, cfg->tz_offset_min);
	uint32_t scale_pct = ((uint32_t)mstats.scale_q15 * 100U) / 32768U;

	printf("@SIM {\"mode\":\"%s\",\"tps\":%d,\"vbat\":%u,\"pct\":%u,"
	       "\"rail\":%u,\"cell\":%u,\"sleep\":%u,\"cap\":%u,"
	       "\"scale\":%u,\"slots\":%u,\"adv\":%u,\"sleep_adv\":%u,"
	       "\"active_adv\":%u,\"d10\":%u,\"eff\":%u,\"spd\":%u,"
	       "\"twk\":%u,\"flg\":%u,\"lsec\":%u,\"ts\":%u,\"tz\":%d,"
	       "\"pair\":%d,\"star\":[%u,%u,%u],\"pri\":[%u,%u,%u],\"sec\":[%u,%u,%u],"
	       "\"win\":[[%u,%u],[%u,%u]],\"leds\":[",
	       tree_power_state_name(tel->state),
	       tel->tps_sel ? 1 : 0,
	       tel->vbat_mv,
	       tel->battery_pct,
	       tel->rail_ua,
	       tel->cell_ua,
	       tel->sleep_ua,
	       cfg->current_cap_ua,
	       scale_pct,
	       mstats.active_slots,
	       tel->ble_adv_ms,
	       cfg->ble_sleep_adv_ms,
	       cfg->ble_active_adv_ms,
	       tel->autonomy_days_x10,
	       cfg->effect_id,
	       cfg->speed,
	       cfg->twinkle_rate,
	       cfg->flags,
	       local_sec,
	       tree_schedule_get_timescale(),
	       cfg->tz_offset_min,
	       tel->pairing_burst ? 1 : 0,
	       cfg->star_color.r, cfg->star_color.g, cfg->star_color.b,
	       cfg->primary_color.r, cfg->primary_color.g, cfg->primary_color.b,
	       cfg->secondary_color.r, cfg->secondary_color.g, cfg->secondary_color.b,
	       cfg->windows[0].start_min, cfg->windows[0].end_min,
	       cfg->windows[1].start_min, cfg->windows[1].end_min);

	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		if (tel->state == TREE_PWR_ACTIVE && tel->tps_sel) {
			printf("[%u,%u,%u]%s", leds[i].r, leds[i].g, leds[i].b,
			       (i + 1U < TREE_LED_COUNT) ? "," : "");
		} else {
			printf("[0,0,0]%s", (i + 1U < TREE_LED_COUNT) ? "," : "");
		}
	}
	printf("]}\n");
	fflush(stdout);
}

static int cmd_sim_vbat(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	long mv = strtol(argv[1], NULL, 10);

	if (mv < 1000 || mv > 4500) {
		shell_error(sh, "vbat out of range (1000..4500)");
		return -EINVAL;
	}
	tree_power_sim_set_vbat_mv((uint16_t)mv);
	return 0;
}

static int cmd_sim_timescale(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	long s = strtol(argv[1], NULL, 10);

	if (s < 1 || s > 3600) {
		shell_error(sh, "timescale 1..3600");
		return -EINVAL;
	}
	tree_schedule_set_timescale((uint32_t)s);
	return 0;
}

static int cmd_sim_time(const struct shell *sh, size_t argc, char **argv)
{
	if (argc < 2 || argc > 3) {
		return -EINVAL;
	}
	int64_t epoch = strtoll(argv[1], NULL, 10);
	struct tree_config cfg;

	tree_settings_get(&cfg);
	if (argc == 3) {
		cfg.tz_offset_min = (int16_t)strtol(argv[2], NULL, 10);
		(void)tree_settings_set(&cfg, false);
	}
	tree_schedule_set_time(epoch);
	return 0;
}

static int cmd_sim_btn(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	bool is_long = (strcmp(argv[1], "long") == 0);

	tree_power_inject_button(is_long);
	return 0;
}

static int cmd_sim_effect(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	long id = strtol(argv[1], NULL, 10);

	if (id < 0 || id >= TREE_EFFECT_COUNT) {
		shell_error(sh, "effect 0..%d", TREE_EFFECT_COUNT - 1);
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.effect_id = (uint8_t)id;
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_cap(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	long ua = strtol(argv[1], NULL, 10);
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.current_cap_ua = (uint16_t)CLAMP(ua, 100, 2000);
	tree_matrix_set_cap_ua(cfg.current_cap_ua);
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_speed(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.speed = (uint8_t)CLAMP(strtol(argv[1], NULL, 10), 0, 255);
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_twinkle(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.twinkle_rate = (uint8_t)CLAMP(strtol(argv[1], NULL, 10), 0, 255);
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_flags(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.flags = (uint8_t)strtoul(argv[1], NULL, 16);
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_color(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 3) {
		return -EINVAL;
	}
	struct tree_rgb rgb;

	if (!parse_hex_rgb(argv[2], &rgb)) {
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	if (strcmp(argv[1], "star") == 0) {
		cfg.star_color = rgb;
	} else if (strcmp(argv[1], "pri") == 0) {
		cfg.primary_color = rgb;
	} else if (strcmp(argv[1], "sec") == 0) {
		cfg.secondary_color = rgb;
	} else {
		return -EINVAL;
	}
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_led(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 3) {
		return -EINVAL;
	}
	long idx = strtol(argv[1], NULL, 10);
	struct tree_rgb rgb;

	if (idx < 0 || idx >= 16 || !parse_hex_rgb(argv[2], &rgb)) {
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.custom_leds[idx] = rgb;
	cfg.flags |= TREE_CFG_FLAG_CUSTOM_LED;
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_adv(const struct shell *sh, size_t argc, char **argv)
{
	if (argc < 2 || argc > 3) {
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
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_window(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 4) {
		return -EINVAL;
	}
	long idx = strtol(argv[1], NULL, 10);
	long start_min = strtol(argv[2], NULL, 10);
	long end_min = strtol(argv[3], NULL, 10);

	if (idx < 0 || idx >= TREE_MAX_WINDOWS || start_min < 0 || start_min >= 1440 ||
	    end_min < 0 || end_min > 1440) {
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	cfg.windows[idx].start_min = (uint16_t)start_min;
	cfg.windows[idx].end_min = (uint16_t)end_min;
	if ((uint8_t)(idx + 1) > cfg.num_windows) {
		cfg.num_windows = (uint8_t)(idx + 1);
	}
	(void)tree_settings_set(&cfg, false);
	return 0;
}

static int cmd_sim_cmd(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	long cmd = strtol(argv[1], NULL, 10);
	struct tree_config cfg;

	tree_settings_get(&cfg);
	switch (cmd) {
	case TREE_CMD_PREVIEW_ON:
		tree_schedule_set_override(TREE_SCHED_OVERRIDE_PREVIEW_ON, 300U);
		break;
	case TREE_CMD_SLEEP_NOW:
		tree_schedule_set_override(TREE_SCHED_OVERRIDE_FORCE_SLEEP, 0U);
		break;
	case TREE_CMD_CYCLE_EFFECT:
		cfg.effect_id = (cfg.effect_id + 1U) % TREE_EFFECT_COUNT;
		(void)tree_settings_set(&cfg, false);
		break;
	case TREE_CMD_BRINGUP_WALK:
		cfg.effect_id = TREE_EFFECT_BRINGUP_WALK;
		(void)tree_settings_set(&cfg, false);
		tree_schedule_set_override(TREE_SCHED_OVERRIDE_PREVIEW_ON, 120U);
		break;
	case TREE_CMD_FACTORY_RESET:
		(void)tree_settings_reset_defaults(false);
		tree_schedule_clear_override();
		tree_matrix_set_cap_ua(TREE_MATRIX_CAP_DEFAULT_UA);
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static int cmd_sim_tlv(const struct shell *sh, size_t argc, char **argv)
{
	if (argc != 2) {
		return -EINVAL;
	}
	uint8_t raw[32];
	size_t n = parse_hex_bytes(argv[1], raw, sizeof(raw));

	if (n < 2U) {
		return -EINVAL;
	}
	struct tree_config cfg;

	tree_settings_get(&cfg);
	int rc = tree_proto_apply_tlv(raw, n, &cfg);

	if (rc < 0) {
		return rc;
	}
	(void)tree_settings_set(&cfg, false);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(
	sub_sim,
	SHELL_CMD(vbat, NULL, "sim vbat <mv>", cmd_sim_vbat),
	SHELL_CMD(timescale, NULL, "sim timescale <1..3600>", cmd_sim_timescale),
	SHELL_CMD(time, NULL, "sim time <epoch_s> [tz_min]", cmd_sim_time),
	SHELL_CMD(btn, NULL, "sim btn <short|long>", cmd_sim_btn),
	SHELL_CMD(effect, NULL, "sim effect <id>", cmd_sim_effect),
	SHELL_CMD(cap, NULL, "sim cap <ua>", cmd_sim_cap),
	SHELL_CMD(speed, NULL, "sim speed <0..255>", cmd_sim_speed),
	SHELL_CMD(twinkle, NULL, "sim twinkle <0..255>", cmd_sim_twinkle),
	SHELL_CMD(flags, NULL, "sim flags <hex>", cmd_sim_flags),
	SHELL_CMD(color, NULL, "sim color <star|pri|sec> <rrggbb>", cmd_sim_color),
	SHELL_CMD(led, NULL, "sim led <0..15> <rrggbb>", cmd_sim_led),
	SHELL_CMD(adv, NULL, "sim adv <sleep_ms> [active_ms]", cmd_sim_adv),
	SHELL_CMD(window, NULL, "sim window <idx> <start_min> <end_min>", cmd_sim_window),
	SHELL_CMD(cmd, NULL, "sim cmd <id>", cmd_sim_cmd),
	SHELL_CMD(tlv, NULL, "sim tlv <hex>", cmd_sim_tlv),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(sim, &sub_sim, "Simulator bridge commands", NULL);
