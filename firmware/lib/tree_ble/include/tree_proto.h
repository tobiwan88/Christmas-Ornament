/* SPDX-License-Identifier: Apache-2.0 */

#ifndef TREE_PROTO_H_
#define TREE_PROTO_H_

#include <stddef.h>
#include <stdint.h>

#include "tree_power.h"
#include "tree_settings.h"

#define TREE_PROTO_VERSION 1U

#define TREE_PROTO_STATE_SIZE      24U
#define TREE_PROTO_SCHEDULE_SIZE   28U
#define TREE_PROTO_APPEARANCE_SIZE 16U

enum tree_proto_tlv_tag {
	TREE_TLV_BLE_SLEEP_ADV_MS = 0x01,
	TREE_TLV_BLE_ACTIVE_ADV_MS = 0x02,
	TREE_TLV_TWINKLE_RATE = 0x03,
	TREE_TLV_CUSTOM_LED_RGB = 0x04,
	TREE_TLV_VBAT_CAL = 0x05,
	TREE_TLV_SYMMETRY_MODE = 0x06,
};

enum tree_proto_cmd_id {
	TREE_CMD_PREVIEW_ON = 1,
	TREE_CMD_SLEEP_NOW = 2,
	TREE_CMD_CYCLE_EFFECT = 3,
	TREE_CMD_BRINGUP_WALK = 4,
	TREE_CMD_SAVE_SETTINGS = 5,
	TREE_CMD_FACTORY_RESET = 6,
};

struct tree_proto_state {
	uint8_t version;
	uint8_t mode;
	uint8_t effect_id;
	uint8_t battery_pct;
	uint16_t vbat_mv;
	uint32_t rail_ua;
	uint32_t cell_ua;
	uint16_t cap_ua;
	uint16_t ble_adv_ms;
	uint16_t autonomy_days_x10;
	uint16_t local_time_min;
	uint16_t flags;
};

int tree_proto_encode_state(const struct tree_proto_state *in, uint8_t *buf, size_t len);
int tree_proto_decode_state(const uint8_t *buf, size_t len, struct tree_proto_state *out);

int tree_proto_encode_schedule(int64_t epoch_s, const struct tree_config *cfg,
			       uint8_t *buf, size_t len);
int tree_proto_decode_schedule(const uint8_t *buf, size_t len,
			       int64_t *out_epoch_s, struct tree_config *cfg);

int tree_proto_encode_appearance(const struct tree_config *cfg, uint8_t *buf, size_t len);
int tree_proto_decode_appearance(const uint8_t *buf, size_t len, struct tree_config *cfg);

int tree_proto_apply_tlv(const uint8_t *buf, size_t len, struct tree_config *cfg);

#endif /* TREE_PROTO_H_ */
