# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(tree01_ornament)

target_sources(app PRIVATE src/main.c)
target_sources_ifdef(CONFIG_TREE_SIM_BRIDGE app PRIVATE src/sim_bridge.c)
