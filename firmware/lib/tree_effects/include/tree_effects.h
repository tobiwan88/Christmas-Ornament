/* SPDX-License-Identifier: Apache-2.0 */

#ifndef TREE_EFFECTS_H_
#define TREE_EFFECTS_H_

#include <stdint.h>

#include "tree_matrix_gen.h"
#include "tree_settings.h"

enum tree_effect_id {
	TREE_EFFECT_JEWEL_TWINKLE = 0,
	TREE_EFFECT_STAR_TWINKLE = 1,
	TREE_EFFECT_SOLID_PALETTE = 2,
	TREE_EFFECT_CANDLE_FLICKER = 3,
	TREE_EFFECT_AURORA_DRIFT = 4,
	TREE_EFFECT_GARLAND_WAVE = 5,
	TREE_EFFECT_BRINGUP_WALK = 6,
	TREE_EFFECT_COUNT = 7,
};

/**
 * @brief Render 16 RGB LED values for the given timestamp (ms) and config.
 */
void tree_effects_render(int64_t time_ms, const struct tree_config *cfg,
			 struct tree_rgb out[TREE_LED_COUNT]);

/**
 * @brief Return human-readable name for effect ID.
 */
const char *tree_effects_name(uint8_t effect_id);

#endif /* TREE_EFFECTS_H_ */
