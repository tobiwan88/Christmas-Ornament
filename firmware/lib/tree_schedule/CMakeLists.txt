# SPDX-License-Identifier: Apache-2.0

zephyr_include_directories(include)

zephyr_library()
zephyr_library_sources_ifdef(CONFIG_TREE_SCHEDULE src/tree_schedule.c)
