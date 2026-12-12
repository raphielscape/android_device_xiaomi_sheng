// SPDX-License-Identifier: BSD-3-Clause-Clear
#pragma once

#include <algorithm>
#include <cstdint>

namespace sheng::health {

inline constexpr int32_t kMaxSafeMah = 2000000;
inline constexpr int32_t kMaxZeroSocMah = 500;
inline constexpr int32_t kMinValidFullChargeUah = 1000000;

inline int32_t effectiveFullChargeUah(int32_t fullChargeUah, int32_t designFullChargeUah) {
    return std::max(fullChargeUah, designFullChargeUah);
}

// Stateless, idempotent normalizer for Xiaomi dual-gauge qti_battery_charger
// charge_counter readings (reported in mAh while charge_full is in uAh).
// Both UpdateHealthInfo() and getChargeCounterUah() must call this identically.
inline int32_t normalizeChargeCounterUah(int32_t raw,
                                         int32_t fullChargeUah,
                                         int32_t capacityPct) {
    if (raw <= 0) {
        return raw;
    }

    if (capacityPct >= 1 && fullChargeUah >= kMinValidFullChargeUah) {
        const int64_t expectedUah =
            (static_cast<int64_t>(capacityPct) * static_cast<int64_t>(fullChargeUah)) / 100;
        if (raw <= kMaxSafeMah && static_cast<int64_t>(raw) * 20 <= expectedUah) {
            return static_cast<int32_t>(static_cast<int64_t>(raw) * 1000);
        }
        return raw;
    }

    // At 0% SOC, kMaxZeroSocMah (< 1000) keeps scaling universally idempotent:
    // any raw >= 1 scales to >= 1000 > kMaxZeroSocMah.
    if (fullChargeUah >= kMinValidFullChargeUah && raw <= kMaxZeroSocMah) {
        return static_cast<int32_t>(static_cast<int64_t>(raw) * 1000);
    }

    return raw;
}

}  // namespace sheng::health
