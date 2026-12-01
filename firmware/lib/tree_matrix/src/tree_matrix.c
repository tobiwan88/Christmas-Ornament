/* SPDX-License-Identifier: Apache-2.0 */

#include "tree_matrix.h"

#include <errno.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(tree_matrix, LOG_LEVEL_INF);

#define ZEPHYR_USER_NODE DT_PATH(zephyr_user)

/* Gamma 2.2 lookup table (0..255 -> 0..255) */
static const uint8_t gamma22_lut[256] = {
	0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   1,
	1,   1,   1,   1,   1,   1,   1,   1,   1,   2,   2,   2,   2,   2,   2,   2,
	3,   3,   3,   3,   3,   4,   4,   4,   4,   5,   5,   5,   5,   6,   6,   6,
	7,   7,   7,   8,   8,   8,   9,   9,   9,   10,  10,  11,  11,  11,  12,  12,
	13,  13,  14,  14,  15,  15,  16,  16,  17,  17,  18,  18,  19,  19,  20,  21,
	21,  22,  22,  23,  24,  24,  25,  26,  26,  27,  28,  28,  29,  30,  31,  31,
	32,  33,  34,  34,  35,  36,  37,  38,  38,  39,  40,  41,  42,  43,  44,  45,
	45,  46,  47,  48,  49,  50,  51,  52,  53,  54,  55,  56,  57,  58,  59,  60,
	61,  62,  64,  65,  66,  67,  68,  69,  70,  71,  73,  74,  75,  76,  77,  79,
	80,  81,  82,  84,  85,  86,  87,  89,  90,  91,  93,  94,  95,  97,  98,  99,
	101, 102, 104, 105, 107, 108, 109, 111, 112, 114, 115, 117, 118, 120, 121, 123,
	125, 126, 128, 129, 131, 133, 134, 136, 137, 139, 141, 142, 144, 146, 147, 149,
	151, 153, 154, 156, 158, 160, 162, 163, 165, 167, 169, 171, 172, 174, 176, 178,
	180, 182, 184, 186, 188, 190, 192, 194, 196, 198, 200, 202, 204, 206, 208, 210,
	212, 214, 216, 218, 220, 222, 224, 227, 229, 231, 233, 235, 237, 240, 242, 244,
	246, 249, 251, 253, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
};

/* White-balance weights (0..255) compensating green ~5x mcd/mA vs red/blue */
static const uint8_t wb_weight[3] = {
	[TREE_COLOR_R] = 255U,
	[TREE_COLOR_G] = 165U,
	[TREE_COLOR_B] = 118U,
};

static const uint32_t die_peak_ua[3] = {
	[TREE_COLOR_R] = TREE_DIE_PEAK_R_UA,
	[TREE_COLOR_G] = TREE_DIE_PEAK_G_UA,
	[TREE_COLOR_B] = TREE_DIE_PEAK_B_UA,
};

/* Double-buffered slot PWM table shared with hardware scan ISR */
uint8_t tree_matrix_slot_buf[2][TREE_SLOT_COUNT];
atomic_t tree_matrix_active_buf = ATOMIC_INIT(0);

static struct tree_rgb g_rendered_rgb[TREE_LED_COUNT];
static struct tree_matrix_stats g_stats = {
	.cap_ua = TREE_MATRIX_CAP_DEFAULT_UA,
	.scale_q15 = 32768U,
};
static bool g_was_scanning_before_adc;

/* Optional nRF54L hardware scan backend hooks */
#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && IS_ENABLED(CONFIG_SOC_SERIES_NRF54L) && \
	DT_NODE_EXISTS(ZEPHYR_USER_NODE) && DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, led_line_gpios)
int tree_matrix_hw_init(void);
int tree_matrix_hw_start(void);
int tree_matrix_hw_stop(void);
#else
static inline int tree_matrix_hw_init(void) { return 0; }
static inline int tree_matrix_hw_start(void) { return 0; }
static inline int tree_matrix_hw_stop(void) { return 0; }
#endif

#if !IS_ENABLED(CONFIG_TREE_SIM_BACKEND) && \
	DT_NODE_EXISTS(ZEPHYR_USER_NODE) && \
	DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, led_line_gpios) && \
	DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, tps_sel_gpios)

static const struct gpio_dt_spec tps_sel_gpio =
	GPIO_DT_SPEC_GET(ZEPHYR_USER_NODE, tps_sel_gpios);

static const struct gpio_dt_spec led_line_gpios[TREE_LED_LINE_COUNT] = {
	GPIO_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, led_line_gpios, 0),
	GPIO_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, led_line_gpios, 1),
	GPIO_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, led_line_gpios, 2),
	GPIO_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, led_line_gpios, 3),
	GPIO_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, led_line_gpios, 4),
	GPIO_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, led_line_gpios, 5),
	GPIO_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, led_line_gpios, 6),
	GPIO_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, led_line_gpios, 7),
};

int tree_matrix_all_hiz(void)
{
	for (uint8_t i = 0U; i < TREE_LED_LINE_COUNT; i++) {
		if (!gpio_is_ready_dt(&led_line_gpios[i])) {
			return -ENODEV;
		}
		int rc = gpio_pin_configure_dt(&led_line_gpios[i], GPIO_DISCONNECTED);

		if (rc < 0) {
			return rc;
		}
	}
	return 0;
}

static int set_tps_sel_pin(bool lit_mode)
{
	if (!gpio_is_ready_dt(&tps_sel_gpio)) {
		return -ENODEV;
	}
	return gpio_pin_set_dt(&tps_sel_gpio, lit_mode ? 1 : 0);
}

int tree_matrix_init_safe(void)
{
	if (!gpio_is_ready_dt(&tps_sel_gpio)) {
		return -ENODEV;
	}

	int rc = gpio_pin_configure_dt(&tps_sel_gpio, GPIO_OUTPUT_INACTIVE);

	if (rc < 0) {
		return rc;
	}

	g_stats.tps_sel = false;
	g_stats.scanning = false;
	g_stats.adc_paused = false;
	tree_matrix_clear();

	rc = tree_matrix_all_hiz();
	if (rc < 0) {
		return rc;
	}

	rc = tree_matrix_hw_init();
	if (rc < 0) {
		return rc;
	}

	LOG_INF("Hardware safe-boot OK (TPS_SEL=0, 8 LED lines Hi-Z)");
	return 0;
}

#else

int tree_matrix_all_hiz(void)
{
	return 0;
}

static int set_tps_sel_pin(bool lit_mode)
{
	ARG_UNUSED(lit_mode);
	return 0;
}

int tree_matrix_init_safe(void)
{
	g_stats.tps_sel = false;
	g_stats.scanning = false;
	g_stats.adc_paused = false;
	tree_matrix_clear();
	LOG_INF("Simulated safe-boot OK (TPS_SEL=0, 8 LED lines Hi-Z)");
	return 0;
}

#endif

int tree_matrix_set_tps_sel(bool lit_mode)
{
	if (!lit_mode && g_stats.scanning) {
		(void)tree_matrix_stop_scan();
	}

	int rc = set_tps_sel_pin(lit_mode);

	if (rc < 0) {
		return rc;
	}
	g_stats.tps_sel = lit_mode;
	return 0;
}

void tree_matrix_set_cap_ua(uint32_t cap_ua)
{
	if (cap_ua < TREE_MATRIX_CAP_MIN_UA) {
		cap_ua = TREE_MATRIX_CAP_MIN_UA;
	} else if (cap_ua > TREE_MATRIX_CAP_HARD_MAX_UA) {
		cap_ua = TREE_MATRIX_CAP_HARD_MAX_UA;
	}
	g_stats.cap_ua = cap_ua;
}

uint32_t tree_matrix_get_cap_ua(void)
{
	return g_stats.cap_ua;
}

/* Minimum slot PWM corresponding to 6 us on-time (6 * 255 / 96 = 16) to avoid
 * ISR compare-miss glitches at sub-6us widths (H7).
 */
#define TREE_MIN_ACTIVE_PWM 16U

static uint32_t compute_frame_rail_ua(const uint8_t pwms[TREE_SLOT_COUNT])
{
	uint64_t weighted = 0ULL;

	for (uint8_t i = 0U; i < TREE_SLOT_COUNT; i++) {
		if (pwms[i] == 0U) {
			continue;
		}
		uint8_t color = tree_slot_table[i].color;

		weighted += (uint64_t)pwms[i] * (uint64_t)die_peak_ua[color];
	}
	/* Average rail current = sum(pwm/255 * 1/50 * I_peak) */
	return (uint32_t)(weighted / (255ULL * TREE_DUTY_INV));
}

static void clamp_subfloor_pwms(uint8_t pwms[TREE_SLOT_COUNT])
{
	for (uint8_t i = 0U; i < TREE_SLOT_COUNT; i++) {
		if (pwms[i] > 0U && pwms[i] < TREE_MIN_ACTIVE_PWM) {
			pwms[i] = 0U;
		}
	}
}

void tree_matrix_submit_frame(const struct tree_rgb frame[TREE_LED_COUNT])
{
	if (frame == NULL) {
		return;
	}

	uint8_t next_buf = (uint8_t)(1 - atomic_get(&tree_matrix_active_buf));
	uint8_t *dst = tree_matrix_slot_buf[next_buf];

	/* Step 1: Apply perceptual gamma 2.2 and per-color white balance */
	for (uint8_t i = 0U; i < TREE_SLOT_COUNT; i++) {
		const struct tree_slot_def *s = &tree_slot_table[i];
		uint8_t raw = 0U;

		switch (s->color) {
		case TREE_COLOR_R:
			raw = frame[s->led].r;
			break;
		case TREE_COLOR_G:
			raw = frame[s->led].g;
			break;
		case TREE_COLOR_B:
			raw = frame[s->led].b;
			break;
		default:
			raw = 0U;
			break;
		}

		uint8_t g = gamma22_lut[raw];
		uint16_t balanced = ((uint16_t)g * (uint16_t)wb_weight[s->color] + 127U) / 255U;

		dst[i] = (balanced >= TREE_MIN_ACTIVE_PWM) ? (uint8_t)balanced : 0U;
	}

	/* Step 2: Current governor (Rule 10) */
	uint32_t est_ua = compute_frame_rail_ua(dst);
	uint32_t cap_ua = g_stats.cap_ua;
	uint16_t scale_q15 = 32768U;

	if (est_ua > cap_ua && est_ua > 0U) {
		scale_q15 = (uint16_t)((((uint64_t)cap_ua * 32768ULL)) / (uint64_t)est_ua);
		for (uint8_t i = 0U; i < TREE_SLOT_COUNT; i++) {
			dst[i] = (uint8_t)(((uint32_t)dst[i] * (uint32_t)scale_q15) >> 15);
		}
		clamp_subfloor_pwms(dst);
		est_ua = compute_frame_rail_ua(dst);
		/* Trim rounding residue by 1 LSB on largest active slots if still over cap */
		while (est_ua > cap_ua) {
			bool trimmed = false;

			for (uint8_t i = 0U; i < TREE_SLOT_COUNT && est_ua > cap_ua; i++) {
				if (dst[i] > 0U) {
					dst[i]--;
					if (dst[i] < TREE_MIN_ACTIVE_PWM) {
						dst[i] = 0U;
					}
					trimmed = true;
					est_ua = compute_frame_rail_ua(dst);
				}
			}
			if (!trimmed) {
				break;
			}
		}
	}

	uint8_t active = 0U;
	struct tree_rgb rendered[TREE_LED_COUNT] = {0};

	for (uint8_t i = 0U; i < TREE_SLOT_COUNT; i++) {
		const struct tree_slot_def *s = &tree_slot_table[i];

		if (dst[i] > 0U) {
			active++;
		}
		switch (s->color) {
		case TREE_COLOR_R:
			rendered[s->led].r = dst[i];
			break;
		case TREE_COLOR_G:
			rendered[s->led].g = dst[i];
			break;
		case TREE_COLOR_B:
			rendered[s->led].b = dst[i];
			break;
		default:
			break;
		}
	}

	/* Atomic buffer swap */
	atomic_set(&tree_matrix_active_buf, (atomic_val_t)next_buf);

	unsigned int key = irq_lock();

	memcpy(g_rendered_rgb, rendered, sizeof(g_rendered_rgb));
	g_stats.est_rail_ua = est_ua;
	g_stats.scale_q15 = scale_q15;
	g_stats.active_slots = active;
	irq_unlock(key);
}

void tree_matrix_clear(void)
{
	struct tree_rgb dark[TREE_LED_COUNT] = {0};

	tree_matrix_submit_frame(dark);
}

int tree_matrix_start_scan(void)
{
	/* Rule 3: Never scan unless TPS_SEL is high (3.5 V rail active) */
	if (!g_stats.tps_sel) {
		return -EPERM;
	}

	int rc = tree_matrix_hw_start();

	if (rc < 0) {
		return rc;
	}

	g_stats.scanning = true;
	return 0;
}

int tree_matrix_stop_scan(void)
{
	int rc = tree_matrix_hw_stop();

	g_stats.scanning = false;
	if (rc < 0) {
		return rc;
	}
	return tree_matrix_all_hiz();
}

void tree_matrix_pause_for_adc(void)
{
	g_was_scanning_before_adc = g_stats.scanning;
	if (g_stats.scanning) {
		(void)tree_matrix_stop_scan();
	} else {
		(void)tree_matrix_all_hiz();
	}
	g_stats.adc_paused = true;
}

void tree_matrix_resume_after_adc(void)
{
	g_stats.adc_paused = false;
	if (g_was_scanning_before_adc && g_stats.tps_sel) {
		(void)tree_matrix_start_scan();
	}
	g_was_scanning_before_adc = false;
}

void tree_matrix_get_stats(struct tree_matrix_stats *out)
{
	if (out == NULL) {
		return;
	}
	unsigned int key = irq_lock();

	*out = g_stats;
	irq_unlock(key);
}

void tree_matrix_get_rendered_rgb(struct tree_rgb out[TREE_LED_COUNT])
{
	if (out == NULL) {
		return;
	}
	unsigned int key = irq_lock();

	memcpy(out, g_rendered_rgb, sizeof(g_rendered_rgb));
	irq_unlock(key);
}

void tree_matrix_get_slot_pwms(uint8_t out[TREE_SLOT_COUNT])
{
	if (out == NULL) {
		return;
	}
	uint8_t active = (uint8_t)atomic_get(&tree_matrix_active_buf);

	memcpy(out, tree_matrix_slot_buf[active], TREE_SLOT_COUNT);
}

const struct tree_slot_def *tree_matrix_get_slot(uint8_t slot_idx)
{
	if (slot_idx >= TREE_SLOT_COUNT) {
		return NULL;
	}
	return &tree_slot_table[slot_idx];
}

const char *tree_matrix_color_name(uint8_t color)
{
	switch (color) {
	case TREE_COLOR_R:
		return "R";
	case TREE_COLOR_G:
		return "G";
	case TREE_COLOR_B:
		return "B";
	default:
		return "?";
	}
}
