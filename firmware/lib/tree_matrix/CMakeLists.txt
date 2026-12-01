# SPDX-License-Identifier: Apache-2.0

zephyr_include_directories(include)

zephyr_library()
zephyr_library_sources_ifdef(CONFIG_TREE_MATRIX src/tree_matrix.c)
if(CONFIG_TREE_MATRIX AND NOT CONFIG_TREE_SIM_BACKEND AND CONFIG_SOC_SERIES_NRF54L)
	zephyr_library_sources(src/tree_matrix_nrf54l.c)
endif()
