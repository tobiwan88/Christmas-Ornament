/* SPDX-License-Identifier: Apache-2.0 */

#include "tree_schedule.h"

#include <zephyr/kernel.h>

/* 2026-12-01 17:00:00 UTC => 18:00:00 at default +60 min TZ */
#define DEMO_BOOT_EPOCH_S 1796144400LL

static int64_t g_base_epoch_s;
static int64_t g_base_uptime_ms;
static uint32_t g_timescale = 1U;
static bool g_time_valid;
static enum tree_schedule_override g_override = TREE_SCHED_OVERRIDE_NONE;
static int64_t g_override_until_epoch_s;
static bool g_override_start_in_window;
static K_MUTEX_DEFINE(g_sched_mutex);

void tree_schedule_init(void)
{
	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	g_base_uptime_ms = k_uptime_get();
	g_timescale = 1U;
	g_override = TREE_SCHED_OVERRIDE_NONE;
	g_override_until_epoch_s = 0;

	if (IS_ENABLED(CONFIG_TREE_SCHEDULE_DEMO_BOOT_TIME)) {
		g_base_epoch_s = DEMO_BOOT_EPOCH_S;
		g_time_valid = true;
	} else {
		g_base_epoch_s = 0;
		g_time_valid = false;
	}
	k_mutex_unlock(&g_sched_mutex);
}

static int64_t now_epoch_locked(void)
{
	int64_t up_ms = k_uptime_get();
	int64_t delta_ms = up_ms - g_base_uptime_ms;

	if (delta_ms < 0) {
		delta_ms = 0;
	}
	return g_base_epoch_s + ((delta_ms * (int64_t)g_timescale) / 1000LL);
}

void tree_schedule_set_time(int64_t epoch_s)
{
	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	g_base_epoch_s = epoch_s;
	g_base_uptime_ms = k_uptime_get();
	g_time_valid = (epoch_s > 0);
	k_mutex_unlock(&g_sched_mutex);
}

bool tree_schedule_is_time_valid(void)
{
	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	bool valid = g_time_valid;

	k_mutex_unlock(&g_sched_mutex);
	return valid;
}

void tree_schedule_set_timescale(uint32_t scale)
{
	if (scale < 1U) {
		scale = 1U;
	} else if (scale > 3600U) {
		scale = 3600U;
	}

	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	/* Re-anchor before changing timescale so wall clock never jumps */
	g_base_epoch_s = now_epoch_locked();
	g_base_uptime_ms = k_uptime_get();
	g_timescale = scale;
	k_mutex_unlock(&g_sched_mutex);
}

uint32_t tree_schedule_get_timescale(void)
{
	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	uint32_t s = g_timescale;

	k_mutex_unlock(&g_sched_mutex);
	return s;
}

int64_t tree_schedule_now_epoch(void)
{
	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	int64_t now = now_epoch_locked();

	k_mutex_unlock(&g_sched_mutex);
	return now;
}

uint32_t tree_schedule_local_sec_of_day(int64_t epoch_s, int16_t tz_offset_min)
{
	int64_t local_s = epoch_s + ((int64_t)tz_offset_min * 60LL);
	int64_t rem = local_s % 86400LL;

	if (rem < 0) {
		rem += 86400LL;
	}
	return (uint32_t)rem;
}

bool tree_schedule_in_window(int64_t epoch_s, const struct tree_config *cfg)
{
	if (cfg == NULL || cfg->num_windows == 0U) {
		return false;
	}

	uint32_t local_min = tree_schedule_local_sec_of_day(epoch_s, cfg->tz_offset_min) / 60U;

	for (uint8_t i = 0U; i < cfg->num_windows && i < TREE_MAX_WINDOWS; i++) {
		uint16_t start = cfg->windows[i].start_min;
		uint16_t end = cfg->windows[i].end_min;

		if (start == end) {
			continue;
		}
		if (start < end) {
			if (local_min >= start && local_min < end) {
				return true;
			}
		} else {
			/* Midnight-wrapping window, e.g. 22:00..02:00 */
			if (local_min >= start || local_min < end) {
				return true;
			}
		}
	}
	return false;
}

bool tree_schedule_should_be_active(const struct tree_config *cfg)
{
	struct tree_config local_cfg;

	if (cfg == NULL) {
		tree_settings_get(&local_cfg);
		cfg = &local_cfg;
	}

	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	int64_t now = now_epoch_locked();
	bool valid = g_time_valid;
	enum tree_schedule_override ov = g_override;
	int64_t ov_until = g_override_until_epoch_s;
	bool start_in_win = g_override_start_in_window;

	/* H2 fix: unsynced clock stays in SLEEP (< 5 uA) until phone sync or SW1 preview */
	bool in_win = valid ? tree_schedule_in_window(now, cfg) : false;

	if (ov != TREE_SCHED_OVERRIDE_NONE) {
		if (ov_until > 0 && now >= ov_until) {
			g_override = TREE_SCHED_OVERRIDE_NONE;
			ov = TREE_SCHED_OVERRIDE_NONE;
		} else if (ov_until == 0 && valid && (in_win != start_in_win)) {
			/* Override lasts until the next scheduled window edge */
			g_override = TREE_SCHED_OVERRIDE_NONE;
			ov = TREE_SCHED_OVERRIDE_NONE;
		}
	}
	k_mutex_unlock(&g_sched_mutex);

	if (ov == TREE_SCHED_OVERRIDE_PREVIEW_ON) {
		return true;
	}
	if (ov == TREE_SCHED_OVERRIDE_FORCE_SLEEP) {
		return false;
	}
	return in_win;
}

void tree_schedule_set_override(enum tree_schedule_override ov, uint32_t duration_s)
{
	struct tree_config cfg;

	tree_settings_get(&cfg);

	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	int64_t now = now_epoch_locked();

	g_override = ov;
	g_override_until_epoch_s = (duration_s > 0U) ? (now + (int64_t)duration_s) : 0;
	g_override_start_in_window = g_time_valid ? tree_schedule_in_window(now, &cfg) : false;
	k_mutex_unlock(&g_sched_mutex);
}

void tree_schedule_clear_override(void)
{
	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	g_override = TREE_SCHED_OVERRIDE_NONE;
	g_override_until_epoch_s = 0;
	k_mutex_unlock(&g_sched_mutex);
}

enum tree_schedule_override tree_schedule_get_override(void)
{
	k_mutex_lock(&g_sched_mutex, K_FOREVER);
	enum tree_schedule_override ov = g_override;

	k_mutex_unlock(&g_sched_mutex);
	return ov;
}

uint32_t tree_schedule_seconds_to_next_edge(int64_t epoch_s, const struct tree_config *cfg)
{
	if (cfg == NULL || cfg->num_windows == 0U) {
		return 3600U;
	}

	uint32_t now_sec = tree_schedule_local_sec_of_day(epoch_s, cfg->tz_offset_min);
	uint32_t best = 86400U;

	for (uint8_t i = 0U; i < cfg->num_windows && i < TREE_MAX_WINDOWS; i++) {
		uint32_t edges[2] = {
			(uint32_t)cfg->windows[i].start_min * 60U,
			((uint32_t)cfg->windows[i].end_min * 60U) % 86400U,
		};

		for (uint8_t e = 0U; e < 2U; e++) {
			uint32_t delta = (edges[e] > now_sec) ? (edges[e] - now_sec) :
					 (86400U - now_sec + edges[e]);

			if (delta > 0U && delta < best) {
				best = delta;
			}
		}
	}
	return best;
}
