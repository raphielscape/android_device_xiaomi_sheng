// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sheng::thermal {

// Charge-current controller that follows the stock mi_thermald "SIC" algorithm.
// The model and proofs are in sheng-thermal-sic.lean; the tables are checked against the
// stock profiles by sheng-thermal-sic-check.py.
struct SicRow {
    int64_t trigMc;
    int64_t clrMc;
    int64_t targetMc;  // PID setpoint, 0 = no setpoint
    int64_t ks;
    int64_t ki;
    int64_t kc;
    int64_t maxMa;
    int64_t minMa;
};

enum class SicProfile { Normal, Mgame };

class SicController {
  public:
    static constexpr int64_t kDefaultUa = 22000000;
    // Temperature inputs outside +-500 C and currents outside 0..100 A are clamped so that
    // the PID arithmetic stays far inside int64 (proved in the Lean model).
    static constexpr int64_t kMaxAbsTempMc = 500000;
    static constexpr int64_t kMaxCurrentUa = 100000000;

    static const std::vector<SicRow>& rows(SicProfile profile);

    // charger_temp node value (0..8, clamped) in mC, scaled by the profile "proportion"
    // (0 percent in the stock profiles) while the screen is on.
    static int64_t offsetMc(int64_t chargerTempNode, bool screenOn);

    // Working bands for an offset in mC: same rows with adjusted max/min (update_sic_algo_info).
    static std::vector<SicRow> adjust(const std::vector<SicRow>& rows, int64_t offsetMc);

    // One controller tick. Returns the requested charge current in uA.
    // `currentUa` is the value read from constant_charge_current.
    int64_t step(SicProfile profile, bool online, int64_t offsetMc, int64_t tempMc,
                 int64_t currentUa);

    // Overheat ceiling: min(cap, request) while active.
    static int64_t applyCeiling(bool ceilingActive, int64_t capUa, int64_t requestUa);

    // Selected level of the last step, -1 when below the first trigger.
    int level() const { return level_; }

  private:
    std::vector<bool> set_;
    SicProfile profile_ = SicProfile::Normal;
    std::array<int64_t, 3> temps_{};  // current, previous, one before
    bool haveTemps_ = false;
    int level_ = -1;
};

}  // namespace sheng::thermal
