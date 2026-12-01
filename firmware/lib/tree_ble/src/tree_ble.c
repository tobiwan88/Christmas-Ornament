/* SPDX-License-Identifier: Apache-2.0 */

#include "tree_ble.h"
#include "tree_effects.h"
#include "tree_matrix.h"
#include "tree_power.h"
#include "tree_proto.h"
#include "tree_schedule.h"
#include "tree_settings.h"

#include <errno.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gap.h>
#include <zephyr/bluetooth/gatt.h>
#if IS_ENABLED(CONFIG_BT_BAS)
#include <zephyr/bluetooth/services/bas.h>
#endif
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(tree_ble, LOG_LEVEL_INF);

#if IS_ENABLED(CONFIG_BT_SMP)
#define TREE_GATT_PERM_SECURE_WRITE BT_GATT_PERM_WRITE_ENCRYPT
#else
#define TREE_GATT_PERM_SECURE_WRITE BT_GATT_PERM_WRITE
#endif

#define PREVIEW_COOLDOWN_MS 10000LL

static struct bt_uuid_128 uuid_service = BT_UUID_INIT_128(TREE_BLE_UUID_SERVICE_VAL);
static struct bt_uuid_128 uuid_state = BT_UUID_INIT_128(TREE_BLE_UUID_STATE_VAL);
static struct bt_uuid_128 uuid_schedule = BT_UUID_INIT_128(TREE_BLE_UUID_SCHEDULE_VAL);
static struct bt_uuid_128 uuid_appearance = BT_UUID_INIT_128(TREE_BLE_UUID_APPEARANCE_VAL);
static struct bt_uuid_128 uuid_tlv = BT_UUID_INIT_128(TREE_BLE_UUID_TLV_VAL);
static struct bt_uuid_128 uuid_command = BT_UUID_INIT_128(TREE_BLE_UUID_COMMAND_VAL);

static const struct bt_data adv_data[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, TREE_BLE_UUID_SERVICE_VAL),
};

static const struct bt_data scan_rsp_data[] = {
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static bool g_bt_ready;
static bool g_adv_active;
static uint16_t g_current_adv_ms;
static atomic_t g_desired_adv_ms = ATOMIC_INIT(0);
static atomic_t g_conn_count = ATOMIC_INIT(0);
static atomic_t g_state_notify_enabled = ATOMIC_INIT(0);
static int64_t g_last_preview_cmd_ms = -PREVIEW_COOLDOWN_MS;

static void adv_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	if (!g_bt_ready) {
		return;
	}

	/* Never hold any lock across synchronous bt_le_adv_* HCI calls (H4 fix) */
	if (atomic_get(&g_conn_count) > 0) {
		g_adv_active = false;
		return;
	}

	uint16_t target_ms = (uint16_t)atomic_get(&g_desired_adv_ms);

	if (target_ms == g_current_adv_ms && ((target_ms > 0U) == g_adv_active)) {
		return;
	}

	if (g_adv_active) {
		(void)bt_le_adv_stop();
		g_adv_active = false;
	}

	int rc = 0;

	if (target_ms > 0U) {
		uint16_t min_units = (uint16_t)(((uint32_t)target_ms * 1000U) / 625U);
		uint16_t max_units = min_units + 32U;
		struct bt_le_adv_param param = BT_LE_ADV_PARAM_INIT(
			BT_LE_ADV_OPT_CONN, min_units, max_units, NULL);

		rc = bt_le_adv_start(&param, adv_data, ARRAY_SIZE(adv_data),
				     scan_rsp_data, ARRAY_SIZE(scan_rsp_data));
		if (rc == 0) {
			g_adv_active = true;
		}
	}
	g_current_adv_ms = (rc == 0) ? target_ms : 0U;
}

static K_WORK_DEFINE(g_adv_work, adv_work_handler);

static void state_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	atomic_set(&g_state_notify_enabled, (value == BT_GATT_CCC_NOTIFY) ? 1 : 0);
}

static void build_proto_state(struct tree_proto_state *out)
{
	struct tree_config cfg;
	struct tree_power_telemetry tel;

	tree_settings_get(&cfg);
	tree_power_get_telemetry(&cfg, &tel);
	int64_t now = tree_schedule_now_epoch();
	uint32_t local_min = tree_schedule_local_sec_of_day(now, cfg.tz_offset_min) / 60U;

	out->version = TREE_PROTO_VERSION;
	out->mode = (uint8_t)tel.state;
	out->effect_id = cfg.effect_id;
	out->battery_pct = tel.battery_pct;
	out->vbat_mv = tel.vbat_mv;
	out->rail_ua = tel.rail_ua;
	out->cell_ua = tel.cell_ua;
	out->cap_ua = cfg.current_cap_ua;
	out->ble_adv_ms = tel.ble_adv_ms;
	out->autonomy_days_x10 = tel.autonomy_days_x10;
	out->local_time_min = (uint16_t)local_min;
	out->flags = (uint16_t)cfg.flags |
		     (tree_schedule_is_time_valid() ? BIT(8) : 0U) |
		     (tel.pairing_burst ? BIT(9) : 0U) |
		     (tel.adc_fault ? BIT(10) : 0U);
}

static ssize_t read_state(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			  void *buf, uint16_t len, uint16_t offset)
{
	uint8_t pkt[TREE_PROTO_STATE_SIZE];
	struct tree_proto_state st;

	build_proto_state(&st);
	(void)tree_proto_encode_state(&st, pkt, sizeof(pkt));
	return bt_gatt_attr_read(conn, attr, buf, len, offset, pkt, sizeof(pkt));
}

static ssize_t read_schedule(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			     void *buf, uint16_t len, uint16_t offset)
{
	uint8_t pkt[TREE_PROTO_SCHEDULE_SIZE];
	struct tree_config cfg;

	tree_settings_get(&cfg);
	(void)tree_proto_encode_schedule(tree_schedule_now_epoch(), &cfg, pkt, sizeof(pkt));
	return bt_gatt_attr_read(conn, attr, buf, len, offset, pkt, sizeof(pkt));
}

static ssize_t write_schedule(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			      const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len != TREE_PROTO_SCHEDULE_SIZE) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	struct tree_config cfg;
	int64_t new_epoch = 0;

	tree_settings_get(&cfg);
	if (tree_proto_decode_schedule(buf, len, &new_epoch, &cfg) < 0) {
		return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
	}
	if (new_epoch > 0) {
		tree_schedule_set_time(new_epoch);
	}
	(void)tree_settings_set(&cfg, true);
	return len;
}

static ssize_t read_appearance(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			       void *buf, uint16_t len, uint16_t offset)
{
	uint8_t pkt[TREE_PROTO_APPEARANCE_SIZE];
	struct tree_config cfg;

	tree_settings_get(&cfg);
	(void)tree_proto_encode_appearance(&cfg, pkt, sizeof(pkt));
	return bt_gatt_attr_read(conn, attr, buf, len, offset, pkt, sizeof(pkt));
}

static ssize_t write_appearance(struct bt_conn *conn, const struct bt_gatt_attr *attr,
				const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len != TREE_PROTO_APPEARANCE_SIZE) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	struct tree_config cfg;

	tree_settings_get(&cfg);
	if (tree_proto_decode_appearance(buf, len, &cfg) < 0) {
		return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
	}
	tree_matrix_set_cap_ua(cfg.current_cap_ua);
	(void)tree_settings_set(&cfg, true);
	return len;
}

static ssize_t read_tlv(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			void *buf, uint16_t len, uint16_t offset)
{
	struct tree_config cfg;

	tree_settings_get(&cfg);
	uint8_t resp[8] = {
		TREE_TLV_BLE_SLEEP_ADV_MS, 2U,
		(uint8_t)(cfg.ble_sleep_adv_ms & 0xFFU), (uint8_t)(cfg.ble_sleep_adv_ms >> 8),
		TREE_TLV_BLE_ACTIVE_ADV_MS, 2U,
		(uint8_t)(cfg.ble_active_adv_ms & 0xFFU), (uint8_t)(cfg.ble_active_adv_ms >> 8),
	};

	return bt_gatt_attr_read(conn, attr, buf, len, offset, resp, sizeof(resp));
}

static ssize_t write_tlv(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			 const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len < 2U || len > 64U) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	struct tree_config cfg;

	tree_settings_get(&cfg);
	if (tree_proto_apply_tlv(buf, len, &cfg) < 0) {
		return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
	}
	(void)tree_settings_set(&cfg, true);
	return len;
}

static ssize_t write_command(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			     const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len < 1U) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	uint8_t cmd = ((const uint8_t *)buf)[0];
	struct tree_config cfg;

	tree_settings_get(&cfg);

	switch (cmd) {
	case TREE_CMD_PREVIEW_ON: {
		int64_t now = k_uptime_get();

		if ((now - g_last_preview_cmd_ms) >= PREVIEW_COOLDOWN_MS) {
			g_last_preview_cmd_ms = now;
			tree_schedule_set_override(TREE_SCHED_OVERRIDE_PREVIEW_ON, 300U);
		}
		break;
	}
	case TREE_CMD_SLEEP_NOW:
		tree_schedule_set_override(TREE_SCHED_OVERRIDE_FORCE_SLEEP, 0U);
		break;
	case TREE_CMD_CYCLE_EFFECT:
		/* Cycle festive effects 0..(TREE_EFFECT_COUNT - 2); walk test uses CMD_BRINGUP_WALK */
		cfg.effect_id = (cfg.effect_id + 1U) % (TREE_EFFECT_COUNT - 1U);
		(void)tree_settings_set(&cfg, true);
		break;
	case TREE_CMD_BRINGUP_WALK:
		cfg.effect_id = TREE_EFFECT_BRINGUP_WALK;
		(void)tree_settings_set(&cfg, false);
		tree_schedule_set_override(TREE_SCHED_OVERRIDE_PREVIEW_ON, 120U);
		break;
	case TREE_CMD_SAVE_SETTINGS:
		(void)tree_settings_save_now();
		break;
	case TREE_CMD_FACTORY_RESET:
		(void)tree_settings_reset_defaults(true);
		tree_schedule_clear_override();
		break;
	default:
		return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
	}
	return len;
}

BT_GATT_SERVICE_DEFINE(tree_svc,
	BT_GATT_PRIMARY_SERVICE(&uuid_service),
	BT_GATT_CHARACTERISTIC(&uuid_state.uuid,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
			       BT_GATT_PERM_READ, read_state, NULL, NULL),
	BT_GATT_CCC(state_ccc_changed, BT_GATT_PERM_READ | TREE_GATT_PERM_SECURE_WRITE),
	BT_GATT_CHARACTERISTIC(&uuid_schedule.uuid,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_READ | TREE_GATT_PERM_SECURE_WRITE,
			       read_schedule, write_schedule, NULL),
	BT_GATT_CHARACTERISTIC(&uuid_appearance.uuid,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_READ | TREE_GATT_PERM_SECURE_WRITE,
			       read_appearance, write_appearance, NULL),
	BT_GATT_CHARACTERISTIC(&uuid_tlv.uuid,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_READ | TREE_GATT_PERM_SECURE_WRITE,
			       read_tlv, write_tlv, NULL),
	BT_GATT_CHARACTERISTIC(&uuid_command.uuid,
			       BT_GATT_CHRC_WRITE,
			       TREE_GATT_PERM_SECURE_WRITE,
			       NULL, write_command, NULL),
);

static void connected_cb(struct bt_conn *conn, uint8_t err)
{
	ARG_UNUSED(conn);
	if (err != 0U) {
		return;
	}
	atomic_inc(&g_conn_count);
	g_adv_active = false;
}

static void disconnected_cb(struct bt_conn *conn, uint8_t reason)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(reason);
	if (atomic_get(&g_conn_count) > 0) {
		atomic_dec(&g_conn_count);
	}
	g_current_adv_ms = 0U;
	(void)k_work_submit(&g_adv_work);
}

BT_CONN_CB_DEFINE(tree_conn_cbs) = {
	.connected = connected_cb,
	.disconnected = disconnected_cb,
};

int tree_ble_init(void)
{
	int rc = bt_enable(NULL);

	if (rc < 0) {
		LOG_ERR("bt_enable failed: %d", rc);
		return rc;
	}
	g_bt_ready = true;
	return 0;
}

int tree_ble_set_adv_interval(uint16_t interval_ms)
{
	if (!g_bt_ready) {
		return -EAGAIN;
	}
	atomic_set(&g_desired_adv_ms, (atomic_val_t)interval_ms);
	(void)k_work_submit(&g_adv_work);
	return 0;
}

void tree_ble_notify_state(void)
{
	if (!g_bt_ready) {
		return;
	}

	struct tree_proto_state st;

	build_proto_state(&st);
#if IS_ENABLED(CONFIG_BT_BAS)
	(void)bt_bas_set_battery_level(st.battery_pct);
#endif

	if (!atomic_get(&g_state_notify_enabled) || atomic_get(&g_conn_count) == 0) {
		return;
	}

	uint8_t pkt[TREE_PROTO_STATE_SIZE];

	(void)tree_proto_encode_state(&st, pkt, sizeof(pkt));
	/* attrs[0]=service, attrs[1]=state chrc decl, attrs[2]=state chrc value (L1 fix) */
	(void)bt_gatt_notify(NULL, &tree_svc.attrs[2], pkt, sizeof(pkt));
}

bool tree_ble_is_connected(void)
{
	return atomic_get(&g_conn_count) > 0;
}
