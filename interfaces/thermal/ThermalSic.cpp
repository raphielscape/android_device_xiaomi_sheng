// SPDX-License-Identifier: Apache-2.0

#include "ThermalSic.h"

#include <algorithm>

namespace sheng::thermal {

namespace {

// thermal-gl-normal.conf [GL-SIC-BAT]
const std::vector<SicRow> kNormal = {
    {15000, 14000, 0, 0, 0, 0, 22000, 22000},
    {33500, 29000, 34700, 0, 0, 0, 22000, 22000},
    {35500, 34500, 36000, 10650000, 670000, 0, 22000, 7300},
    {38500, 37500, 39200, 10650000, 670000, 0, 20000, 7100},
    {39500, 39000, 40000, 10650000, 670000, 0, 18000, 5000},
    {40500, 39700, 43000, 10650000, 670000, 0, 10000, 4000},
    {44000, 43500, 44000, 10650000, 670000, 0, 1000, 1000},
    {45000, 44500, 45000, 10650000, 670000, 0, 500, 500},
    {45500, 45000, 45500, 10650000, 670000, 0, 300, 300},
};

// thermal-gl-mgame.conf [GL-MGAME-SIC-BAT]
const std::vector<SicRow> kMgame = {
    {15000, 14000, 0, 0, 0, 0, 22000, 22000},
    {28000, 25000, 0, 0, 0, 0, 22000, 22000},
    {30000, 29000, 0, 0, 0, 0, 22000, 22000},
    {34000, 32500, 35500, 0, 0, 0, 22000, 22000},
    {36000, 35000, 37500, 10650000, 670000, 0, 22000, 18000},
    {38000, 37500, 38800, 10650000, 670000, 50000, 18000, 1000},
    {41000, 40000, 42500, 10650000, 670000, 0, 4000, 2500},
    {45500, 44500, 45500, 10650000, 670000, 0, 2800, 2000},
    {46500, 46000, 46500, 10650000, 670000, 0, 2000, 1000},
    {47000, 46700, 47000, 6650000, 670000, 0, 500, 500},
};

// Both stock profiles set "proportion 0": the offset has no effect while the screen is on.
constexpr int64_t kScreenOnPercent = 0;

}  // namespace

const std::vector<SicRow>& SicController::rows(SicProfile profile) {
    return profile == SicProfile::Mgame ? kMgame : kNormal;
}

int64_t SicController::offsetMc(int64_t node, bool screenOn) {
    const int64_t mc = std::clamp<int64_t>(node, 0, 8) * 1000;
    return screenOn ? (kScreenOnPercent * mc) / 100 : mc;
}

std::vector<SicRow> SicController::adjust(const std::vector<SicRow>& rows, int64_t offsetMc) {
    std::vector<SicRow> out = rows;
    size_t first = 0;
    while (first < rows.size() && rows[first].targetMc == 0) {
        ++first;
    }
    if (first == rows.size()) {
        return out;
    }
    const int64_t ft = rows[first].targetMc;
    const int64_t fm = rows[first].maxMa;
    const int64_t lim = ft + offsetMc;
    for (size_t i = 1; i < rows.size(); ++i) {
        if (rows[i].targetMc == 0) {
            continue;
        }
        if (rows[i].targetMc < lim) {
            out[i].maxMa = out[i - 1].maxMa;
            out[i].minMa = out[i - 1].minMa;
        } else if (rows[i - 1].targetMc != 0 && rows[i - 1].targetMc < lim) {
            out[i].maxMa = fm;
        }
    }
    return out;
}

int64_t SicController::step(SicProfile profile, bool online, int64_t offsetMc, int64_t tempMc,
                            int64_t currentUa) {
    const std::vector<SicRow>& base = rows(profile);
    if (profile != profile_ || set_.size() != base.size()) {
        profile_ = profile;
        set_.assign(base.size(), false);
    }
    tempMc = std::clamp(tempMc, -kMaxAbsTempMc, kMaxAbsTempMc);
    currentUa = std::clamp<int64_t>(currentUa, 0, kMaxCurrentUa);

    if (!haveTemps_) {
        temps_ = {tempMc, tempMc, tempMc};
        haveTemps_ = true;
    } else {
        temps_ = {tempMc, temps_[0], temps_[1]};
    }

    // Per-row hysteresis (clear at <= clr, set at >= trig), then the leading run of set rows.
    for (size_t i = 0; i < base.size(); ++i) {
        if (tempMc <= base[i].clrMc) {
            set_[i] = false;
        } else if (tempMc >= base[i].trigMc) {
            set_[i] = true;
        }
    }
    size_t lead = 0;
    while (lead < base.size() && set_[lead]) {
        ++lead;
    }
    level_ = static_cast<int>(lead) - 1;

    if (!online || level_ < 0) {
        return kDefaultUa;
    }
    const std::vector<SicRow> bands = adjust(base, offsetMc);
    const SicRow& r = bands[static_cast<size_t>(level_)];
    const int64_t e0 = r.targetMc - temps_[0];
    const int64_t e1 = r.targetMc - temps_[1];
    const int64_t e2 = r.targetMc - temps_[2];
    const int64_t delta = ((e0 - e1) * r.ks + e0 * r.ki + (e0 - 2 * e1 + e2) * r.kc) / 1000;
    int64_t o = currentUa + delta;
    if (o >= r.maxMa * 1000) {
        o = r.maxMa * 1000;
    }
    if (o <= r.minMa * 1000) {
        o = r.minMa * 1000;
    }
    return o;
}

int64_t SicController::applyCeiling(bool ceilingActive, int64_t capUa, int64_t requestUa) {
    return ceilingActive ? std::min(capUa, requestUa) : requestUa;
}

}  // namespace sheng::thermal
