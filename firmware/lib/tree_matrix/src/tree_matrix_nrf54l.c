/* SPDX-License-Identifier: Apache-2.0 */

#include "tree_matrix.h"

#include <errno.h>
#include <string.h>
#include <hal/nrf_gpio.h>
#include <nrfx_timer.h>
#include <zephyr/devicetree.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

extern uint8_t tree_matrix_slot_buf[2][TREE_SLOT_COUNT];
extern atomic_t tree_matrix_active_buf;

#define SCAN_TIMER_NODE DT_NODELABEL(timer20)

static nrfx_timer_t scan_timer = NRFX_TIMER_INSTANCE(DT_REG_ADDR(SCAN_TIMER_NODE));
static bool timer_inited;
static volatile bool scan_enabled;
static uint8_t scan_pwms[TREE_SLOT_COUNT];
static uint8_t cur_slot;
static bool frame_wrap = true;
static int8_t lit_anode = -1;
static int8_t lit_cathode = -1;

static inline uint32_t line_to_nrf_pin(uint8_t line)
{
	return NRF_GPIO_PIN_MAP(1U, tree_line_p1_pins[line]);
}

static void hiz_lit_pair(void)
{
	if (lit_anode >= 0) {
		nrf_gpio_cfg_default(line_to_nrf_pin((uint8_t)lit_anode));
		lit_anode = -1;
	}
	if (lit_cathode >= 0) {
		nrf_gpio_cfg_default(line_to_nrf_pin((uint8_t)lit_cathode));
		lit_cathode = -1;
	}
}

static void latch_frame_snapshot(void)
{
	unsigned int key = irq_lock();
	uint8_t idx = (uint8_t)atomic_get(&tree_matrix_active_buf);

	memcpy(scan_pwms, tree_matrix_slot_buf[idx], TREE_SLOT_COUNT);
	irq_unlock(key);
}

static void drive_slot(const struct tree_slot_def *s)
{
	/* Rule 1 belt-and-suspenders guard: never drive line a with a+4 */
	uint8_t diff = (s->cathode_line + TREE_LED_LINE_COUNT - s->anode_line) %
		       TREE_LED_LINE_COUNT;

	if (s->anode_line == s->cathode_line || diff == 4U) {
		return;
	}

	uint32_t a_pin = line_to_nrf_pin(s->anode_line);
	uint32_t k_pin = line_to_nrf_pin(s->cathode_line);

	nrf_gpio_pin_set(a_pin);
	nrf_gpio_pin_clear(k_pin);

	nrf_gpio_cfg(a_pin, NRF_GPIO_PIN_DIR_OUTPUT, NRF_GPIO_PIN_INPUT_DISCONNECT,
		     NRF_GPIO_PIN_NOPULL, NRF_GPIO_PIN_H0H1, NRF_GPIO_PIN_NOSENSE);
	nrf_gpio_cfg(k_pin, NRF_GPIO_PIN_DIR_OUTPUT, NRF_GPIO_PIN_INPUT_DISCONNECT,
		     NRF_GPIO_PIN_NOPULL, NRF_GPIO_PIN_H0H1, NRF_GPIO_PIN_NOSENSE);

	lit_anode = (int8_t)s->anode_line;
	lit_cathode = (int8_t)s->cathode_line;
}

static void schedule_next_slot(void)
{
	hiz_lit_pair();

	if (!scan_enabled) {
		return;
	}

	/* Pause timer while configuring compare registers & GPIO so on_us never races ISR latency */
	nrfx_timer_disable(&scan_timer);
	nrfx_timer_clear(&scan_timer);

	if (frame_wrap || cur_slot >= TREE_SLOT_COUNT) {
		cur_slot = 0U;
		frame_wrap = false;
		latch_frame_snapshot();
	}

	uint8_t skipped = 0U;

	while (cur_slot < TREE_SLOT_COUNT && scan_pwms[cur_slot] == 0U) {
		cur_slot++;
		skipped++;
	}

	if (cur_slot >= TREE_SLOT_COUNT) {
		/* Remainder of 5000 us frame stays completely Hi-Z; next IRQ wraps to new frame */
		uint32_t rest_us = ((uint32_t)skipped * TREE_SLOT_US) +
				   (TREE_FRAME_US - TREE_SLOT_COUNT * TREE_SLOT_US);

		if (rest_us < TREE_SLOT_US) {
			rest_us = TREE_SLOT_US;
		}
		nrfx_timer_compare_int_disable(&scan_timer, NRF_TIMER_CC_CHANNEL0);
		nrfx_timer_extended_compare(&scan_timer, NRF_TIMER_CC_CHANNEL1, rest_us,
					    NRF_TIMER_SHORT_COMPARE1_CLEAR_MASK, true);
		cur_slot = 0U;
		frame_wrap = true;
		nrfx_timer_enable(&scan_timer);
		return;
	}

	if (skipped > 0U) {
		/* Wait through skipped dark slots before lighting cur_slot */
		uint32_t skip_us = (uint32_t)skipped * TREE_SLOT_US;

		nrfx_timer_compare_int_disable(&scan_timer, NRF_TIMER_CC_CHANNEL0);
		nrfx_timer_extended_compare(&scan_timer, NRF_TIMER_CC_CHANNEL1, skip_us,
					    NRF_TIMER_SHORT_COMPARE1_CLEAR_MASK, true);
		nrfx_timer_enable(&scan_timer);
		return;
	}

	const struct tree_slot_def *s = &tree_slot_table[cur_slot];
	uint32_t on_us = ((uint32_t)scan_pwms[cur_slot] * 96U) / 255U;

	if (on_us < 6U) {
		on_us = 6U;
	}
	cur_slot++;
	if (cur_slot >= TREE_SLOT_COUNT) {
		frame_wrap = true;
	}

	/* Set compare channels BEFORE driving the pin and BEFORE enabling the timer (H7 fix) */
	nrfx_timer_compare(&scan_timer, NRF_TIMER_CC_CHANNEL0, on_us, true);
	nrfx_timer_extended_compare(&scan_timer, NRF_TIMER_CC_CHANNEL1, TREE_SLOT_US,
				    NRF_TIMER_SHORT_COMPARE1_CLEAR_MASK, true);
	drive_slot(s);
	nrfx_timer_enable(&scan_timer);
}

static void scan_timer_handler(nrf_timer_event_t event_type, void *p_context)
{
	ARG_UNUSED(p_context);

	if (event_type == NRF_TIMER_EVENT_COMPARE0) {
		hiz_lit_pair();
	} else if (event_type == NRF_TIMER_EVENT_COMPARE1) {
		schedule_next_slot();
	}
}

static void scan_timer_isr(const void *arg)
{
	ARG_UNUSED(arg);
	nrfx_timer_irq_handler(&scan_timer);
}

int tree_matrix_hw_init(void)
{
	if (timer_inited) {
		return 0;
	}

	nrfx_timer_config_t cfg = NRFX_TIMER_DEFAULT_CONFIG(1000000U);

	cfg.bit_width = NRF_TIMER_BIT_WIDTH_32;
	cfg.mode = NRF_TIMER_MODE_TIMER;

	int err = nrfx_timer_init(&scan_timer, &cfg, scan_timer_handler);

	if (err != 0) {
		return -EIO;
	}

	IRQ_CONNECT(DT_IRQN(SCAN_TIMER_NODE), 2, scan_timer_isr, NULL, 0);
	irq_enable(DT_IRQN(SCAN_TIMER_NODE));

	timer_inited = true;
	return 0;
}

int tree_matrix_hw_start(void)
{
	if (!timer_inited) {
		int rc = tree_matrix_hw_init();

		if (rc < 0) {
			return rc;
		}
	}

	unsigned int key = irq_lock();

	if (!scan_enabled) {
		scan_enabled = true;
		cur_slot = 0U;
		frame_wrap = true;
		schedule_next_slot();
	}
	irq_unlock(key);
	return 0;
}

int tree_matrix_hw_stop(void)
{
	unsigned int key = irq_lock();

	scan_enabled = false;
	frame_wrap = true;
	if (timer_inited) {
		nrfx_timer_disable(&scan_timer);
		nrfx_timer_compare_int_disable(&scan_timer, NRF_TIMER_CC_CHANNEL0);
		nrfx_timer_compare_int_disable(&scan_timer, NRF_TIMER_CC_CHANNEL1);
	}
	hiz_lit_pair();
	for (uint8_t i = 0U; i < TREE_LED_LINE_COUNT; i++) {
		nrf_gpio_cfg_default(line_to_nrf_pin(i));
	}
	irq_unlock(key);
	return 0;
}
