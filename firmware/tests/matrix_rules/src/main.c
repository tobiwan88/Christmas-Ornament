/* SPDX-License-Identifier: Apache-2.0 */

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/ztest.h>

#include "tree_matrix.h"

ZTEST(matrix_rules, test_slot_count_and_rule1_ghost_safety)
{
	zassert_equal(TREE_SLOT_COUNT, 48U, "Expected 48 slots");

	for (uint8_t i = 0U; i < TREE_SLOT_COUNT; i++) {
		const struct tree_slot_def *s = tree_matrix_get_slot(i);

		zassert_not_null(s, "Slot %u is NULL", i);
		zassert_true(s->led < TREE_LED_COUNT, "Invalid LED index %u", s->led);
		zassert_true(s->color <= TREE_COLOR_B, "Invalid color %u", s->color);
		zassert_true(s->anode_line < TREE_LED_LINE_COUNT, "Invalid anode line");
		zassert_true(s->cathode_line < TREE_LED_LINE_COUNT, "Invalid cathode line");
		zassert_not_equal(s->anode_line, s->cathode_line,
				  "Slot %u drives same line", i);

		/* Rule 1 (R4.3): never drive line a with line (a + 4) mod 8 */
		uint8_t diff = (s->cathode_line + TREE_LED_LINE_COUNT - s->anode_line) %
			       TREE_LED_LINE_COUNT;

		zassert_not_equal(diff, 4U,
				  "Slot %u violates Rule 1 (a=%u, k=%u)",
				  i, s->anode_line, s->cathode_line);
	}
}

ZTEST(matrix_rules, test_every_led_has_three_distinct_cathodes)
{
	bool seen[TREE_LED_COUNT][3] = {false};
	uint8_t cathodes[TREE_LED_COUNT][3] = {0};

	for (uint8_t i = 0U; i < TREE_SLOT_COUNT; i++) {
		const struct tree_slot_def *s = tree_matrix_get_slot(i);

		zassert_false(seen[s->led][s->color],
			      "Duplicate die for LED %u color %u", s->led, s->color);
		seen[s->led][s->color] = true;
		cathodes[s->led][s->color] = s->cathode_line;
	}

	for (uint8_t led = 0U; led < TREE_LED_COUNT; led++) {
		for (uint8_t c = 0U; c < 3U; c++) {
			zassert_true(seen[led][c], "Missing LED %u color %u", led, c);
		}
		zassert_not_equal(cathodes[led][0], cathodes[led][1]);
		zassert_not_equal(cathodes[led][0], cathodes[led][2]);
		zassert_not_equal(cathodes[led][1], cathodes[led][2]);
	}
}

ZTEST(matrix_rules, test_d33_p1_pin_map_is_unique_and_matches_hardware)
{
	const uint8_t expected[TREE_LED_LINE_COUNT] = {11U, 12U, 13U, 14U, 5U, 6U, 7U, 8U};
	bool used[32] = {false};

	for (uint8_t i = 0U; i < TREE_LED_LINE_COUNT; i++) {
		uint8_t pin = tree_line_p1_pins[i];

		zassert_equal(pin, expected[i], "Line L%u mismatch", i + 1U);
		zassert_false(used[pin], "Duplicate P1.%u", pin);
		used[pin] = true;
	}
}

ZTEST_SUITE(matrix_rules, NULL, NULL, NULL, NULL, NULL);
