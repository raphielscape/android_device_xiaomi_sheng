// SPDX-License-Identifier: BSD-3-Clause-Clear
#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>

namespace sheng::health {

inline constexpr int32_t kMaxSafeMah = 2000000;
inline constexpr int32_t kMaxZeroSocMah = 500;
inline constexpr int32_t kMinValidFullChargeUah = 1000000;

// Matches android.hardware.health.BatteryStatus AIDL backing values.
enum class BatteryStatusCode : int32_t {
    UNKNOWN = 1,
    CHARGING = 2,
    DISCHARGING = 3,
    NOT_CHARGING = 4,
    FULL = 5,
};

inline int32_t effectiveFullChargeUah(int32_t fullChargeUah, int32_t designFullChargeUah) {
    return std::max(fullChargeUah, designFullChargeUah);
}

// Stateless normalizer for Xiaomi dual-gauge qti_battery_charger
// charge_counter readings (reported in mAh while charge_full is in uAh).
// Both UpdateHealthInfo() and getChargeCounterUah() must call this identically.
// Apply it exactly once to each raw reading. It is NOT idempotent when
// capacityPct >= 1: normalize(1, 1000000, 100) == 1000, but a second pass
// returns 1000000. Only the 0% SOC branch below is idempotent.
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

// Enforces VTS IsBatteryStatusCorrect:
//   - Disconnected: only UNKNOWN or DISCHARGING is valid (stock fg_math can report NOT_CHARGING).
//   - Connected: DISCHARGING is mapped to NOT_CHARGING.
inline BatteryStatusCode normalizeBatteryStatus(BatteryStatusCode raw, bool isConnected) {
    if (!isConnected) {
        return (raw == BatteryStatusCode::UNKNOWN) ? BatteryStatusCode::UNKNOWN
                                                   : BatteryStatusCode::DISCHARGING;
    }
    return (raw == BatteryStatusCode::DISCHARGING) ? BatteryStatusCode::NOT_CHARGING : raw;
}

inline int32_t safeNegateInt32(int32_t x) {
    if (x == std::numeric_limits<int32_t>::min()) {
        return std::numeric_limits<int32_t>::max();
    }
    return -x;
}

// Normalizes QTI PMIC GLINK battery current (+ = discharge, - = charge) to
// Android IHealth / BatteryManager convention (+ = charge, - = discharge).
// Must be called with the normalized BatteryStatusCode.
inline int32_t normalizeCurrentMicroamps(int32_t raw, BatteryStatusCode normalizedStatus) {
    switch (normalizedStatus) {
        case BatteryStatusCode::UNKNOWN:
            return 0;
        case BatteryStatusCode::CHARGING:
            return (raw < 0) ? safeNegateInt32(raw) : raw;
        case BatteryStatusCode::DISCHARGING:
        case BatteryStatusCode::NOT_CHARGING:
            return (raw > 0) ? safeNegateInt32(raw) : raw;
        case BatteryStatusCode::FULL:
            return raw;
    }
    return raw;
}

}  // namespace sheng::health
