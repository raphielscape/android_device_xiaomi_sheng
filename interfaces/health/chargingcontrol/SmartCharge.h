// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace sheng::health {

// The Xiaomi charger firmware's "long-term charging protection" (smart charging function 16).
// HyperOS Security Center writes it through /sys/class/qcom-battery/smart_chg: the upper 16 bits
// hold the limit percentage and the lower 16 bits the mode, 0x11 to hold and 0x10 to release.
// Stock writes 0x500011 for its fixed 80 %. While holding, the tablet runs from the charger.
constexpr int kSmartChgHold = 0x11;
constexpr int kSmartChgRelease = 0x10;
constexpr int kMinLimitPercent = 20;  // The lowest limit HyperOS offers through this function.

// Value for a charging limit request. A maximum of 100 % or more releases the hold.
inline int32_t smartChgValue(int32_t maxPercent) {
    if (maxPercent >= 100) return kSmartChgRelease;
    const int32_t percent = std::clamp<int32_t>(maxPercent, kMinLimitPercent, 99);
    return (percent << 16) | kSmartChgHold;
}

}  // namespace sheng::health
