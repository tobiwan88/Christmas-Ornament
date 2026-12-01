/* SPDX-License-Identifier: Apache-2.0 */

#ifndef TREE_SCHEDULE_H_
#define TREE_SCHEDULE_H_

#include <stdbool.h>
#include <stdint.h>

#include "tree_settings.h"

enum tree_schedule_override {
	TREE_SCHED_OVERRIDE_NONE = 0,
	TREE_SCHED_OVERRIDE_PREVIEW_ON = 1,
	TREE_SCHED_OVERRIDE_FORCE_SLEEP = 2,
};

/**
 * @brief Initialize scheduler clock state.
 */
void tree_schedule_init(void);

/**
 * @brief Set UTC UNIX epoch (seconds) and optionally update timezone offset.
 */
void tree_schedule_set_time(int64_t epoch_s);

/**
 * @brief Return true if wall clock has been synchronized or demo-seeded.
 */
bool tree_schedule_is_time_valid(void);

/**
 * @brief Set simulation timescale multiplier (1..3600x).
 */
void tree_schedule_set_timescale(uint32_t scale);

/**
 * @brief Get current simulation timescale multiplier.
 */
uint32_t tree_schedule_get_timescale(void);

/**
 * @brief Return current UTC UNIX epoch in seconds.
 */
int64_t tree_schedule_now_epoch(void);

/**
 * @brief Return local seconds since midnight (0..86399) for given UTC epoch and TZ offset.
 */
uint32_t tree_schedule_local_sec_of_day(int64_t epoch_s, int16_t tz_offset_min);

/**
 * @brief Pure evaluation of daily windows at a given UTC epoch (unit-testable).
 */
bool tree_schedule_in_window(int64_t epoch_s, const struct tree_config *cfg);

/**
 * @brief Evaluate whether LEDs should currently be active (including overrides).
 *
 * When time has never been synced (time_valid == false), defaults to active
 * unless overridden to FORCE_SLEEP so a fresh ornament lights up on first power-on.
 */
bool tree_schedule_should_be_active(const struct tree_config *cfg);

/**
 * @brief Activate manual preview or force-sleep override.
 *
 * @param ov Override mode.
 * @param duration_s Expiry in seconds (0 = until next window edge).
 */
void tree_schedule_set_override(enum tree_schedule_override ov, uint32_t duration_s);

/**
 * @brief Clear any active manual override.
 */
void tree_schedule_clear_override(void);

/**
 * @brief Get current manual override mode.
 */
enum tree_schedule_override tree_schedule_get_override(void);

/**
 * @brief Return seconds until next scheduled window boundary (1..86400).
 */
uint32_t tree_schedule_seconds_to_next_edge(int64_t epoch_s, const struct tree_config *cfg);

#endif /* TREE_SCHEDULE_H_ */
