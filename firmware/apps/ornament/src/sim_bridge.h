/* SPDX-License-Identifier: Apache-2.0 */

#ifndef SIM_BRIDGE_H_
#define SIM_BRIDGE_H_

#include "tree_power.h"
#include "tree_settings.h"

void sim_bridge_emit(const struct tree_config *cfg, const struct tree_power_telemetry *tel);

#endif /* SIM_BRIDGE_H_ */
