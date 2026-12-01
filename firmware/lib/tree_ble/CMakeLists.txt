# SPDX-License-Identifier: Apache-2.0

zephyr_include_directories(include)

zephyr_library()
zephyr_library_sources_ifdef(CONFIG_TREE_BLE src/tree_proto.c)
zephyr_library_sources_ifdef(CONFIG_BT src/tree_ble.c)
