// SPDX-License-Identifier: BSD-3-Clause-Clear

#include "HealthMath.h"

#include <cassert>
#include <iostream>
#include <limits>

using sheng::health::BatteryStatusCode;
using sheng::health::effectiveFullChargeUah;
using sheng::health::normalizeBatteryStatus;
using sheng::health::normalizeChargeCounterUah;
using sheng::health::normalizeCurrentMicroamps;

int main() {
    // 1. Live tablet counterexample: 2514 mAh at 31% of 8,455,000 uAh
    {
        const int32_t v1 = normalizeChargeCounterUah(2514, 8455000, 31);
        assert(v1 == 2514000);
        assert(normalizeChargeCounterUah(v1, 8455000, 31) == 2514000);
    }

    // 2. Counterexample: 1% SOC low reading (10 mAh -> 10,000 uAh) must NOT double-scale
    {
        const int32_t v1 = normalizeChargeCounterUah(10, 8455000, 1);
        assert(v1 == 10000);
        assert(normalizeChargeCounterUah(v1, 8455000, 1) == 10000);
    }

    // 3. Zero-SOC (0%) readings up to kMaxZeroSocMah scale once and stay universally idempotent
    {
        const int32_t v1 = normalizeChargeCounterUah(1, 8455000, 0);
        assert(v1 == 1000);
        assert(normalizeChargeCounterUah(v1, 8455000, 0) == 1000);

        const int32_t v500 = normalizeChargeCounterUah(500, 8455000, 0);
        assert(v500 == 500000);
        assert(normalizeChargeCounterUah(v500, 8455000, 0) == 500000);
    }

    // 4. Design capacity fallback when charge_full is temporarily 0
    {
        const int32_t eff = effectiveFullChargeUah(0, 9800000);
        assert(eff == 9800000);
        assert(normalizeChargeCounterUah(2514, eff, 31) == 2514000);
    }

    // 5. Naive threshold bug counterexample (40000 uAh at 2% of 2,000,000 uAh)
    {
        assert(normalizeChargeCounterUah(40000, 2000000, 2) == 40000);
    }

    // 6. 50 mAh -> 50000 uAh at 2% of 5,000,000 uAh must NOT double-scale
    {
        const int32_t v1 = normalizeChargeCounterUah(50, 5000000, 2);
        assert(v1 == 50000);
        assert(normalizeChargeCounterUah(v1, 5000000, 2) == 50000);
    }

    // 7. True uAh driver passes through untouched
    {
        assert(normalizeChargeCounterUah(2621050, 8455000, 31) == 2621050);
    }

    // 8. Zero, negative, and INT32_MAX boundaries (no signed overflow UB)
    {
        assert(normalizeChargeCounterUah(0, 8455000, 0) == 0);
        assert(normalizeChargeCounterUah(-1, 8455000, 31) == -1);
        const int32_t maxInt = std::numeric_limits<int32_t>::max();
        assert(normalizeChargeCounterUah(maxInt, 8455000, 100) == maxInt);
        assert(normalizeChargeCounterUah(maxInt, 8455000, 0) == maxInt);
    }

    // 9. BatteryStatus vs connection (VTS IsBatteryStatusCorrect)
    {
        assert(normalizeBatteryStatus(BatteryStatusCode::NOT_CHARGING, false) ==
               BatteryStatusCode::DISCHARGING);
        assert(normalizeBatteryStatus(BatteryStatusCode::CHARGING, false) ==
               BatteryStatusCode::DISCHARGING);
        assert(normalizeBatteryStatus(BatteryStatusCode::UNKNOWN, false) ==
               BatteryStatusCode::UNKNOWN);
        assert(normalizeBatteryStatus(BatteryStatusCode::DISCHARGING, true) ==
               BatteryStatusCode::NOT_CHARGING);
        assert(normalizeBatteryStatus(BatteryStatusCode::NOT_CHARGING, true) ==
               BatteryStatusCode::NOT_CHARGING);
        assert(normalizeBatteryStatus(BatteryStatusCode::CHARGING, true) ==
               BatteryStatusCode::CHARGING);
    }

    // 10. Current sign & INT32_MIN safety (VTS IsBatteryCurrentSignCorrect)
    {
        // Live tablet unplugged: +520000 uA -> -520000 uA (idempotent)
        const int32_t cDis = normalizeCurrentMicroamps(520000, BatteryStatusCode::DISCHARGING);
        assert(cDis == -520000);
        assert(normalizeCurrentMicroamps(cDis, BatteryStatusCode::DISCHARGING) == -520000);

        // QTI charging current (-1500000 uA -> +1500000 uA, idempotent)
        const int32_t cChg = normalizeCurrentMicroamps(-1500000, BatteryStatusCode::CHARGING);
        assert(cChg == 1500000);
        assert(normalizeCurrentMicroamps(cChg, BatteryStatusCode::CHARGING) == 1500000);

        // NOT_CHARGING (plugged with input_suspend=1) keeps <= 0
        assert(normalizeCurrentMicroamps(120000, BatteryStatusCode::NOT_CHARGING) == -120000);
        assert(normalizeCurrentMicroamps(0, BatteryStatusCode::NOT_CHARGING) == 0);

        // UNKNOWN forces 0 per VTS
        assert(normalizeCurrentMicroamps(520000, BatteryStatusCode::UNKNOWN) == 0);

        // INT32_MIN safe negation (no UB)
        const int32_t minInt = std::numeric_limits<int32_t>::min();
        const int32_t maxInt = std::numeric_limits<int32_t>::max();
        assert(normalizeCurrentMicroamps(minInt, BatteryStatusCode::CHARGING) == maxInt);
    }

    {
        // Non-idempotence for capacityPct >= 1 (documented in HealthMath.h):
        // each raw reading must be normalized exactly once.
        const int32_t once = normalizeChargeCounterUah(1, 1000000, 100);
        assert(once == 1000);
        assert(normalizeChargeCounterUah(once, 1000000, 100) == 1000000);
        // The 0% SOC branch is idempotent.
        const int32_t zero = normalizeChargeCounterUah(1, 1000000, 0);
        assert(normalizeChargeCounterUah(zero, 1000000, 0) == zero);
        // Real-device reading: 2837 mAh at 35% of an ~8 Ah pack.
        assert(normalizeChargeCounterUah(2837, 8000000, 35) == 2837000);
    }

    std::cout << "HealthMathTest passed.\n";
    return 0;
}
