// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "ChargeController.h"
#include "SmartCharge.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace sheng::health {

// The battery percentage where the firmware stops charging; 100 releases the hold.
constexpr int32_t limitPercent(ChargeController::Policy policy) {
    return policy == ChargeController::Policy::kLongLife ? kAdaptiveHoldPercent : 100;
}

// The text of the stored policy. A damaged or missing file means the default policy, so a bad
// file can never leave a charge limit that the user did not choose.
inline std::string serializePolicy(ChargeController::Policy policy) {
    return policy == ChargeController::Policy::kLongLife ? "long_life" : "default";
}

inline ChargeController::Policy parsePolicy(std::string_view text) {
    return text == "long_life" ? ChargeController::Policy::kLongLife
                               : ChargeController::Policy::kDefault;
}

}  // namespace sheng::health
