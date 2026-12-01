/* SPDX-License-Identifier: Apache-2.0 */

#include "tree_proto.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>

int tree_proto_encode_state(const struct tree_proto_state *in, uint8_t *buf, size_t len)
{
	if (in == NULL || buf == NULL || len < TREE_PROTO_STATE_SIZE) {
		return -EINVAL;
	}
	buf[0] = in->version;
	buf[1] = in->mode;
	buf[2] = in->effect_id;
	buf[3] = in->battery_pct;
	sys_put_le16(in->vbat_mv, &buf[4]);
	sys_put_le32(in->rail_ua, &buf[6]);
	sys_put_le32(in->cell_ua, &buf[10]);
	sys_put_le16(in->cap_ua, &buf[14]);
	sys_put_le16(in->ble_adv_ms, &buf[16]);
	sys_put_le16(in->autonomy_days_x10, &buf[18]);
	sys_put_le16(in->local_time_min, &buf[20]);
	sys_put_le16(in->flags, &buf[22]);
	return TREE_PROTO_STATE_SIZE;
}

int tree_proto_decode_state(const uint8_t *buf, size_t len, struct tree_proto_state *out)
{
	if (buf == NULL || out == NULL || len < TREE_PROTO_STATE_SIZE) {
		return -EINVAL;
	}
	out->version = buf[0];
	out->mode = buf[1];
	out->effect_id = buf[2];
	out->battery_pct = buf[3];
	out->vbat_mv = sys_get_le16(&buf[4]);
	out->rail_ua = sys_get_le32(&buf[6]);
	out->cell_ua = sys_get_le32(&buf[10]);
	out->cap_ua = sys_get_le16(&buf[14]);
	out->ble_adv_ms = sys_get_le16(&buf[16]);
	out->autonomy_days_x10 = sys_get_le16(&buf[18]);
	out->local_time_min = sys_get_le16(&buf[20]);
	out->flags = sys_get_le16(&buf[22]);
	return 0;
}

int tree_proto_encode_schedule(int64_t epoch_s, const struct tree_config *cfg,
			       uint8_t *buf, size_t len)
{
	if (cfg == NULL || buf == NULL || len < TREE_PROTO_SCHEDULE_SIZE) {
		return -EINVAL;
	}
	sys_put_le64((uint64_t)epoch_s, &buf[0]);
	sys_put_le16((uint16_t)cfg->tz_offset_min, &buf[8]);
	buf[10] = cfg->num_windows;
	buf[11] = 0U;
	for (uint8_t i = 0U; i < TREE_MAX_WINDOWS; i++) {
		size_t off = 12U + (i * 4U);

		sys_put_le16(cfg->windows[i].start_min, &buf[off]);
		sys_put_le16(cfg->windows[i].end_min, &buf[off + 2U]);
	}
	return TREE_PROTO_SCHEDULE_SIZE;
}

#define TREE_EPOCH_MIN 1735689600LL /* 2025-01-01 00:00:00 UTC */
#define TREE_EPOCH_MAX 4102444800LL /* 2100-01-01 00:00:00 UTC */

int tree_proto_decode_schedule(const uint8_t *buf, size_t len,
			       int64_t *out_epoch_s, struct tree_config *cfg)
{
	if (buf == NULL || cfg == NULL || len != TREE_PROTO_SCHEDULE_SIZE) {
		return -EINVAL;
	}
	int64_t epoch_s = (int64_t)sys_get_le64(&buf[0]);
	int16_t tz = (int16_t)sys_get_le16(&buf[8]);
	uint8_t num_win = buf[10];

	if (epoch_s != 0 && (epoch_s < TREE_EPOCH_MIN || epoch_s > TREE_EPOCH_MAX)) {
		return -EINVAL;
	}
	if (tz < -720 || tz > 840 || num_win > TREE_MAX_WINDOWS) {
		return -EINVAL;
	}

	struct tree_window wins[TREE_MAX_WINDOWS] = {0};

	for (uint8_t i = 0U; i < num_win; i++) {
		size_t off = 12U + (i * 4U);

		wins[i].start_min = sys_get_le16(&buf[off]);
		wins[i].end_min = sys_get_le16(&buf[off + 2U]);
		if (wins[i].start_min >= 1440U || wins[i].end_min > 1440U) {
			return -EINVAL;
		}
	}

	if (out_epoch_s != NULL) {
		*out_epoch_s = epoch_s;
	}
	cfg->tz_offset_min = tz;
	cfg->num_windows = num_win;
	memcpy(cfg->windows, wins, sizeof(wins));
	return 0;
}

int tree_proto_encode_appearance(const struct tree_config *cfg, uint8_t *buf, size_t len)
{
	if (cfg == NULL || buf == NULL || len < TREE_PROTO_APPEARANCE_SIZE) {
		return -EINVAL;
	}
	buf[0] = cfg->effect_id;
	buf[1] = cfg->speed;
	buf[2] = cfg->twinkle_rate;
	buf[3] = cfg->flags;
	sys_put_le16(cfg->current_cap_ua, &buf[4]);
	buf[6] = cfg->star_color.r;
	buf[7] = cfg->star_color.g;
	buf[8] = cfg->star_color.b;
	buf[9] = cfg->primary_color.r;
	buf[10] = cfg->primary_color.g;
	buf[11] = cfg->primary_color.b;
	buf[12] = cfg->secondary_color.r;
	buf[13] = cfg->secondary_color.g;
	buf[14] = cfg->secondary_color.b;
	buf[15] = 0U;
	return TREE_PROTO_APPEARANCE_SIZE;
}

int tree_proto_decode_appearance(const uint8_t *buf, size_t len, struct tree_config *cfg)
{
	if (buf == NULL || cfg == NULL || len != TREE_PROTO_APPEARANCE_SIZE) {
		return -EINVAL;
	}
	if (buf[0] > 6U) {
		return -EINVAL;
	}
	uint16_t cap = sys_get_le16(&buf[4]);

	if (cap < 100U || cap > 2000U) {
		return -EINVAL;
	}

	cfg->effect_id = buf[0];
	cfg->speed = buf[1];
	cfg->twinkle_rate = buf[2];
	cfg->flags = buf[3];
	cfg->current_cap_ua = cap;
	cfg->star_color = (struct tree_rgb){ buf[6], buf[7], buf[8] };
	cfg->primary_color = (struct tree_rgb){ buf[9], buf[10], buf[11] };
	cfg->secondary_color = (struct tree_rgb){ buf[12], buf[13], buf[14] };
	return 0;
}

int tree_proto_apply_tlv(const uint8_t *buf, size_t len, struct tree_config *cfg)
{
	if (buf == NULL || cfg == NULL || len < 2U) {
		return -EINVAL;
	}

	size_t off = 0U;

	while (off < len) {
		if ((len - off) < 2U) {
			return -EINVAL;
		}
		uint8_t tag = buf[off];
		uint8_t vlen = buf[off + 1U];

		off += 2U;
		if ((len - off) < vlen) {
			return -EINVAL;
		}
		const uint8_t *val = &buf[off];

		switch (tag) {
		case TREE_TLV_BLE_SLEEP_ADV_MS: {
			if (vlen != 2U) {
				return -EINVAL;
			}
			uint16_t ms = sys_get_le16(val);

			if (ms != 0U && (ms < 200U || ms > 10000U)) {
				return -EINVAL;
			}
			cfg->ble_sleep_adv_ms = ms;
			break;
		}
		case TREE_TLV_BLE_ACTIVE_ADV_MS: {
			if (vlen != 2U) {
				return -EINVAL;
			}
			uint16_t ms = sys_get_le16(val);

			if (ms < 200U || ms > 10000U) {
				return -EINVAL;
			}
			cfg->ble_active_adv_ms = ms;
			break;
		}
		case TREE_TLV_TWINKLE_RATE:
			if (vlen != 1U) {
				return -EINVAL;
			}
			cfg->twinkle_rate = val[0];
			break;
		case TREE_TLV_CUSTOM_LED_RGB: {
			if (vlen != 4U || val[0] >= 16U) {
				return -EINVAL;
			}
			cfg->custom_leds[val[0]] = (struct tree_rgb){ val[1], val[2], val[3] };
			cfg->flags |= TREE_CFG_FLAG_CUSTOM_LED;
			break;
		}
		case TREE_TLV_VBAT_CAL: {
			if (vlen != 6U) {
				return -EINVAL;
			}
			int32_t gain = (int32_t)sys_get_le32(&val[0]);
			int16_t offset = (int16_t)sys_get_le16(&val[4]);

			if (gain < TREE_VBAT_CAL_GAIN_MIN_PPM ||
			    gain > TREE_VBAT_CAL_GAIN_MAX_PPM ||
			    offset < TREE_VBAT_CAL_OFF_MIN_MV ||
			    offset > TREE_VBAT_CAL_OFF_MAX_MV) {
				return -EINVAL;
			}
			cfg->vbat_cal_gain_ppm = gain;
			cfg->vbat_cal_offset_mv = offset;
			break;
		}
		case TREE_TLV_SYMMETRY_MODE:
			if (vlen != 1U) {
				return -EINVAL;
			}
			if (val[0] != 0U) {
				cfg->flags |= TREE_CFG_FLAG_SYMMETRY;
			} else {
				cfg->flags &= ~TREE_CFG_FLAG_SYMMETRY;
			}
			break;
		default:
			/* Ignore unknown future tags for forward compatibility */
			break;
		}
		off += vlen;
	}
	return 0;
}
