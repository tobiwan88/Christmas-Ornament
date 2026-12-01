/* SPDX-License-Identifier: Apache-2.0 */

#ifndef TREE_MATRIX_H_
#define TREE_MATRIX_H_

#include <stdbool.h>
#include <stdint.h>

#include "tree_matrix_gen.h"
#include "tree_settings.h"

#define TREE_MATRIX_CAP_MIN_UA     100U
#define TREE_MATRIX_CAP_DEFAULT_UA 1000U
#define TREE_MATRIX_CAP_HARD_MAX_UA 2000U

#define TREE_SLOT_US       100U
#define TREE_FRAME_US      5000U
#define TREE_DUTY_INV      50U /* 100 us / 5000 us = 1/50 = 2.00% */

/* Typical per-die peak currents at 3.5 V from hardware/calc/led_matrix.py (uA) */
#define TREE_DIE_PEAK_R_UA 10140U
#define TREE_DIE_PEAK_G_UA 4920U
#define TREE_DIE_PEAK_B_UA 4640U

struct tree_matrix_stats {
	uint32_t est_rail_ua;
	uint32_t cap_ua;
	uint16_t scale_q15; /* 32768 = 100.0% (no throttling) */
	uint8_t active_slots;
	bool scanning;
	bool tps_sel;
	bool adc_paused;
};

/**
 * @brief Put TPS_SEL low (3.0 V) and all 8 LED lines into Hi-Z (Rule 12).
 */
int tree_matrix_init_safe(void);

/**
 * @brief Place all 8 LED charlieplex lines in Hi-Z (Rule 11).
 */
int tree_matrix_all_hiz(void);

/**
 * @brief Set TPS63900 SEL output state (false = 3.0 V sleep, true = 3.5 V lit).
 *
 * If lit_mode is set to false while scanning is active, scanning is stopped
 * first and all LED lines are placed in Hi-Z (Rule 3 & Rule 11).
 */
int tree_matrix_set_tps_sel(bool lit_mode);

/**
 * @brief Configure maximum frame-average LED rail current (clamped 100..2000 uA).
 */
void tree_matrix_set_cap_ua(uint32_t cap_ua);

/**
 * @brief Get current configured LED rail current cap in uA.
 */
uint32_t tree_matrix_get_cap_ua(void);

/**
 * @brief Submit a 16-LED RGB frame (gamma + white balance + current governor).
 *
 * Populates the double-buffered 48-slot PWM table and updates stats and the
 * effective power-capped RGB snapshot.
 */
void tree_matrix_submit_frame(const struct tree_rgb frame[TREE_LED_COUNT]);

/**
 * @brief Clear all 48 slots to 0 (dark frame).
 */
void tree_matrix_clear(void);

/**
 * @brief Start the 200 Hz charlieplex scan (requires TPS_SEL == true, Rule 3).
 *
 * @return 0 on success, -EPERM if TPS_SEL is low.
 */
int tree_matrix_start_scan(void);

/**
 * @brief Stop scanning and place all 8 LED lines in Hi-Z immediately (Rule 11).
 */
int tree_matrix_stop_scan(void);

/**
 * @brief Pause scanning and place all LED lines Hi-Z before SAADC sampling (Rule 14).
 */
void tree_matrix_pause_for_adc(void);

/**
 * @brief Resume scanning after SAADC sampling if it was active before pause (Rule 14).
 */
void tree_matrix_resume_after_adc(void);

/**
 * @brief Copy current matrix statistics and power-governor telemetry.
 */
void tree_matrix_get_stats(struct tree_matrix_stats *out);

/**
 * @brief Copy effective post-gamma, post-white-balance, post-cap RGB values.
 */
void tree_matrix_get_rendered_rgb(struct tree_rgb out[TREE_LED_COUNT]);

/**
 * @brief Copy current active 48-slot PWM array (for diagnostics & unit tests).
 */
void tree_matrix_get_slot_pwms(uint8_t out[TREE_SLOT_COUNT]);

/**
 * @brief Return slot definition for index 0..TREE_SLOT_COUNT-1.
 */
const struct tree_slot_def *tree_matrix_get_slot(uint8_t slot_idx);

/**
 * @brief Return human-readable color letter ("R", "G", or "B").
 */
const char *tree_matrix_color_name(uint8_t color);

#endif /* TREE_MATRIX_H_ */
