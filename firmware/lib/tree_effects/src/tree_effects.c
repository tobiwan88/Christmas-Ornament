/* SPDX-License-Identifier: Apache-2.0 */

#include "tree_effects.h"

#include <stddef.h>
#include <zephyr/sys/util.h>

/* Quarter-wave sine LUT (0..64 -> 0..255) for zero-libm smooth waves */
static uint8_t sin8(uint8_t phase)
{
	static const uint8_t qsin[65] = {
		0,   6,   13,  19,  25,  31,  37,  44,  50,  56,  62,  68,  74,  80,  86,  92,
		98,  103, 109, 115, 120, 126, 131, 136, 142, 147, 152, 157, 162, 167, 171, 176,
		180, 185, 189, 193, 197, 201, 205, 208, 212, 215, 219, 222, 225, 228, 231, 233,
		236, 238, 240, 242, 244, 246, 247, 249, 250, 251, 252, 253, 254, 254, 255, 255,
		255,
	};

	uint8_t q = phase & 0x3FU;
	uint8_t quad = phase >> 6;
	int16_t s;

	switch (quad) {
	case 0U:
		s = (int16_t)qsin[q];
		break;
	case 1U:
		s = (int16_t)qsin[64U - q];
		break;
	case 2U:
		s = -(int16_t)qsin[q];
		break;
	default:
		s = -(int16_t)qsin[64U - q];
		break;
	}
	return (uint8_t)((s + 255) >> 1); /* 0..255 */
}

static struct tree_rgb scale_rgb(struct tree_rgb c, uint8_t scale)
{
	return (struct tree_rgb){
		.r = (uint8_t)(((uint16_t)c.r * (uint16_t)scale) / 255U),
		.g = (uint8_t)(((uint16_t)c.g * (uint16_t)scale) / 255U),
		.b = (uint8_t)(((uint16_t)c.b * (uint16_t)scale) / 255U),
	};
}

static struct tree_rgb hsv_to_rgb(uint8_t h, uint8_t s, uint8_t v)
{
	if (s == 0U) {
		return (struct tree_rgb){ v, v, v };
	}
	uint8_t region = h / 43U;
	uint8_t rem = (uint8_t)((h - (region * 43U)) * 6U);
	uint8_t p = (uint8_t)(((uint16_t)v * (255U - s)) >> 8);
	uint8_t q = (uint8_t)(((uint16_t)v * (255U - (((uint16_t)s * rem) >> 8))) >> 8);
	uint8_t t = (uint8_t)(((uint16_t)v * (255U - (((uint16_t)s * (255U - rem)) >> 8))) >> 8);

	switch (region) {
	case 0U:
		return (struct tree_rgb){ v, t, p };
	case 1U:
		return (struct tree_rgb){ q, v, p };
	case 2U:
		return (struct tree_rgb){ p, v, t };
	case 3U:
		return (struct tree_rgb){ p, q, v };
	case 4U:
		return (struct tree_rgb){ t, p, v };
	default:
		return (struct tree_rgb){ v, p, q };
	}
}

static uint32_t xorshift32(uint32_t x)
{
	if (x == 0U) {
		x = 0x12345678U;
	}
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return x;
}

static uint32_t speed_phase(int64_t time_ms, uint8_t speed, uint32_t base_div)
{
	uint32_t sp = 32U + ((uint32_t)speed * 224U) / 255U;

	return (uint32_t)((((uint64_t)time_ms * (uint64_t)sp) / base_div) & 0xFFFFFFFFULL);
}

static uint8_t mirror_pair_idx(uint8_t led_idx, const struct tree_config *cfg)
{
	/* D1..D8 (0..7) on front Board B; D9..D16 (8..15) sit back-to-back on A */
	if (cfg->flags & TREE_CFG_FLAG_SYMMETRY) {
		return led_idx & 0x07U;
	}
	return led_idx;
}

static struct tree_rgb palette_color_for_led(uint8_t idx, const struct tree_config *cfg)
{
	if (cfg->flags & TREE_CFG_FLAG_CUSTOM_LED) {
		return cfg->custom_leds[idx];
	}
	uint8_t pair = idx & 0x07U;

	if (pair == 0U) {
		return cfg->star_color;
	}
	return (pair & 1U) ? cfg->primary_color : cfg->secondary_color;
}

static void render_jewel_twinkle(int64_t time_ms, const struct tree_config *cfg,
				 struct tree_rgb out[TREE_LED_COUNT])
{
	/* Match render/build_scene.py jewel-tone palette & gentle multi-harmonic twinkle */
	static const struct tree_rgb jewel[8] = {
		{ 255, 194, 77 },  /* Star: warm champagne gold */
		{ 255, 20, 18 },   /* Ruby red */
		{ 255, 122, 13 },  /* Candlelight amber */
		{ 15, 224, 61 },   /* Emerald green */
		{ 23, 117, 255 },  /* Sapphire blue */
		{ 255, 31, 117 },  /* Berry magenta */
		{ 255, 173, 36 },  /* Warm festive gold */
		{ 15, 219, 168 },  /* Ice turquoise */
	};
	static const uint8_t phase_off[8] = { 0, 35, 77, 112, 146, 179, 209, 237 };

	uint32_t t = speed_phase(time_ms, cfg->speed, 3200U);
	uint8_t min_floor = (uint8_t)(210U - ((uint16_t)cfg->twinkle_rate * 155U) / 255U);

	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		uint8_t p = mirror_pair_idx(i, cfg);
		uint8_t base_idx = i & 0x07U;
		struct tree_rgb base = (cfg->flags & TREE_CFG_FLAG_CUSTOM_LED) ?
				       cfg->custom_leds[i] : jewel[base_idx];
		uint8_t w1 = sin8((uint8_t)(t * 2U + phase_off[p & 0x07U] + (p >= 8U ? 90U : 0U)));
		uint8_t w2 = sin8((uint8_t)(t * 3U + phase_off[(p + 3U) & 0x07U] * 2U));
		uint16_t mix = ((uint16_t)w1 + (uint16_t)w2) >> 1;
		uint8_t floor = (base_idx == 0U) ? MAX(min_floor, 150U) : min_floor;
		uint8_t amp = (uint8_t)(floor + (((uint16_t)(255U - floor) * mix) / 255U));

		out[i] = scale_rgb(base, amp);
	}
}

static void render_star_twinkle(int64_t time_ms, const struct tree_config *cfg,
				struct tree_rgb out[TREE_LED_COUNT])
{
	uint32_t t = speed_phase(time_ms, cfg->speed, 2800U);
	uint8_t star_breath = (uint8_t)(165U + ((uint16_t)sin8((uint8_t)t) * 90U) / 255U);
	uint8_t threshold = (uint8_t)(60U + ((uint16_t)cfg->twinkle_rate * 150U) / 255U);

	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		uint8_t pair = i & 0x07U;

		if (pair == 0U) {
			out[i] = scale_rgb(cfg->star_color, star_breath);
			continue;
		}
		uint8_t p = mirror_pair_idx(i, cfg);
		uint32_t slot = (uint32_t)((time_ms / 180LL) + (p * 17U));
		uint32_t rng = xorshift32(slot * 2654435761U + p * 97U);
		uint8_t pulse = sin8((uint8_t)(t * 3U + (p * 41U)));
		struct tree_rgb col = (pair & 1U) ? cfg->primary_color : cfg->secondary_color;

		if ((rng & 0xFFU) < threshold) {
			out[i] = scale_rgb(col, (uint8_t)(64U + ((uint16_t)pulse * 191U) / 255U));
		} else {
			out[i] = scale_rgb(col, 32U);
		}
	}
}

static void render_solid_palette(int64_t time_ms, const struct tree_config *cfg,
				 struct tree_rgb out[TREE_LED_COUNT])
{
	ARG_UNUSED(time_ms);
	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		out[i] = palette_color_for_led(i, cfg);
	}
}

static void render_candle_flicker(int64_t time_ms, const struct tree_config *cfg,
				  struct tree_rgb out[TREE_LED_COUNT])
{
	uint32_t step = (uint32_t)(time_ms / 75LL);
	uint8_t frac = (uint8_t)(((time_ms % 75LL) * 255LL) / 75LL);

	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		uint8_t p = mirror_pair_idx(i, cfg);
		uint32_t a = xorshift32((step + p * 13U) * 747796405U) & 0xFFU;
		uint32_t b = xorshift32((step + 1U + p * 13U) * 747796405U) & 0xFFU;
		uint16_t val = (uint16_t)((a * (255U - frac) + b * frac) / 255U);
		uint8_t level = (uint8_t)(110U + (val * 145U) / 255U);
		struct tree_rgb base = ((i & 0x07U) == 0U) ? cfg->star_color :
				       (struct tree_rgb){ 255, 138, 28 };

		out[i] = scale_rgb(base, level);
	}
}

static void render_aurora_drift(int64_t time_ms, const struct tree_config *cfg,
				struct tree_rgb out[TREE_LED_COUNT])
{
	uint32_t t = speed_phase(time_ms, cfg->speed, 5000U);

	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		uint8_t p = mirror_pair_idx(i, cfg);
		uint32_t y_norm = tree_led_positions[p].y_um / 420U;
		uint32_t x_norm = tree_led_positions[p].x_um / 600U;
		uint8_t hue = (uint8_t)(t + y_norm + (x_norm >> 1));

		out[i] = hsv_to_rgb(hue, 225U, 245U);
	}
}

static void render_garland_wave(int64_t time_ms, const struct tree_config *cfg,
				struct tree_rgb out[TREE_LED_COUNT])
{
	uint32_t t = speed_phase(time_ms, cfg->speed, 2200U);

	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		uint8_t p = mirror_pair_idx(i, cfg);
		uint8_t phase = (uint8_t)(t * 3U - (tree_led_positions[p].y_um / 350U));
		uint8_t wave = sin8(phase);
		struct tree_rgb col = ((i & 0x07U) == 0U) ? cfg->star_color :
				       ((wave > 128U) ? cfg->primary_color : cfg->secondary_color);

		out[i] = scale_rgb(col, (uint8_t)(48U + ((uint16_t)wave * 207U) / 255U));
	}
}

static void render_bringup_walk(int64_t time_ms, const struct tree_config *cfg,
				struct tree_rgb out[TREE_LED_COUNT])
{
	ARG_UNUSED(cfg);
	uint32_t step = (uint32_t)((time_ms / 250LL) % 48LL);
	uint8_t target_led = (uint8_t)(step / 3U);
	uint8_t target_col = (uint8_t)(step % 3U);

	for (uint8_t i = 0U; i < TREE_LED_COUNT; i++) {
		out[i] = (struct tree_rgb){ 0, 0, 0 };
	}
	if (target_col == 0U) {
		out[target_led].r = 255U;
	} else if (target_col == 1U) {
		out[target_led].g = 255U;
	} else {
		out[target_led].b = 255U;
	}
}

void tree_effects_render(int64_t time_ms, const struct tree_config *cfg,
			 struct tree_rgb out[TREE_LED_COUNT])
{
	if (cfg == NULL || out == NULL) {
		return;
	}

	switch (cfg->effect_id) {
	case TREE_EFFECT_JEWEL_TWINKLE:
		render_jewel_twinkle(time_ms, cfg, out);
		break;
	case TREE_EFFECT_STAR_TWINKLE:
		render_star_twinkle(time_ms, cfg, out);
		break;
	case TREE_EFFECT_SOLID_PALETTE:
		render_solid_palette(time_ms, cfg, out);
		break;
	case TREE_EFFECT_CANDLE_FLICKER:
		render_candle_flicker(time_ms, cfg, out);
		break;
	case TREE_EFFECT_AURORA_DRIFT:
		render_aurora_drift(time_ms, cfg, out);
		break;
	case TREE_EFFECT_GARLAND_WAVE:
		render_garland_wave(time_ms, cfg, out);
		break;
	case TREE_EFFECT_BRINGUP_WALK:
		render_bringup_walk(time_ms, cfg, out);
		break;
	default:
		render_jewel_twinkle(time_ms, cfg, out);
		break;
	}
}

const char *tree_effects_name(uint8_t effect_id)
{
	switch (effect_id) {
	case TREE_EFFECT_JEWEL_TWINKLE:
		return "Jewel Twinkle";
	case TREE_EFFECT_STAR_TWINKLE:
		return "Star Twinkle";
	case TREE_EFFECT_SOLID_PALETTE:
		return "Solid Palette";
	case TREE_EFFECT_CANDLE_FLICKER:
		return "Candle Flicker";
	case TREE_EFFECT_AURORA_DRIFT:
		return "Aurora Drift";
	case TREE_EFFECT_GARLAND_WAVE:
		return "Garland Wave";
	case TREE_EFFECT_BRINGUP_WALK:
		return "Bring-up Walk";
	default:
		return "Unknown";
	}
}
