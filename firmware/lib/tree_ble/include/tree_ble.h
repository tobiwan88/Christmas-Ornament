/* SPDX-License-Identifier: Apache-2.0 */

#ifndef TREE_BLE_H_
#define TREE_BLE_H_

#include <stdbool.h>
#include <stdint.h>

/* Base UUID: 7a3e0001-5452-4545-3031-000000000000 */
#define TREE_BLE_UUID_SERVICE_VAL \
	BT_UUID_128_ENCODE(0x7a3e0001, 0x5452, 0x4545, 0x3031, 0x000000000000)
#define TREE_BLE_UUID_STATE_VAL \
	BT_UUID_128_ENCODE(0x7a3e0002, 0x5452, 0x4545, 0x3031, 0x000000000000)
#define TREE_BLE_UUID_SCHEDULE_VAL \
	BT_UUID_128_ENCODE(0x7a3e0003, 0x5452, 0x4545, 0x3031, 0x000000000000)
#define TREE_BLE_UUID_APPEARANCE_VAL \
	BT_UUID_128_ENCODE(0x7a3e0004, 0x5452, 0x4545, 0x3031, 0x000000000000)
#define TREE_BLE_UUID_TLV_VAL \
	BT_UUID_128_ENCODE(0x7a3e0005, 0x5452, 0x4545, 0x3031, 0x000000000000)
#define TREE_BLE_UUID_COMMAND_VAL \
	BT_UUID_128_ENCODE(0x7a3e0006, 0x5452, 0x4545, 0x3031, 0x000000000000)

int tree_ble_init(void);
int tree_ble_set_adv_interval(uint16_t interval_ms);
void tree_ble_notify_state(void);
bool tree_ble_is_connected(void);

#endif /* TREE_BLE_H_ */
