// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <optional>
#include <sstream>
#include <string>

namespace sheng::health {

// Battery health protection through /sys/class/qcom-battery/smart_batt, the charger firmware's
// "smart float voltage": the value lowers the charge voltage. HyperOS (miui-services.jar,
// MiuiBatteryIntelligence and MiuiBatteryServiceImpl.handleBatteryHealthFeature) writes 20 while
// the battery is hot during charging and 15 after a week with long hot or full periods, the
// higher of the two. This is the same policy with three faults of the stock hot detector removed:
// it counted hot samples that were not consecutive, it kept its counters across a change of
// state, and it ignored temperatures above 47 °C.
// Model and proofs: sheng-charging-invariants.lean, sections 5 to 7 (workspace root).
constexpr int32_t kSmartBattPeak = 20;
constexpr int32_t kSmartBattLongTerm = 15;

inline int32_t smartBattValue(bool enabled, bool peak, bool longTerm) {
    if (!enabled) return 0;
    if (peak) return kSmartBattPeak;
    return longTerm ? kSmartBattLongTerm : 0;
}

// Peak temperature detector. One sample every 30 s while a charger is connected.
// Temperatures in 0.1 °C; thermal level is battery/charge_control_limit (0..16).
class PeakDetector {
  public:
    static constexpr int kSamples = 10;

    static bool hot(int tempDeciC, int thermalLevel) { return tempDeciC >= 430 && thermalLevel >= 13; }
    static bool cool(int tempDeciC, int thermalLevel) { return tempDeciC <= 380 && thermalLevel <= 8; }

    void sample(int tempDeciC, int thermalLevel) {
        if (!on_) {
            hotRun_ = hot(tempDeciC, thermalLevel) ? hotRun_ + 1 : 0;
            if (hotRun_ >= kSamples) {
                on_ = true;
                hotRun_ = 0;
            }
        } else {
            coolRun_ = cool(tempDeciC, thermalLevel) ? coolRun_ + 1 : 0;
            if (coolRun_ >= kSamples) {
                on_ = false;
                coolRun_ = 0;
            }
        }
    }

    // Charger removed: stock resets the detector (BatteryTempLevelInfo.dataReset).
    void reset() { *this = PeakDetector(); }

    bool on() const { return on_; }
    int hotRun() const { return hotRun_; }
    int coolRun() const { return coolRun_; }

  private:
    bool on_ = false;
    int hotRun_ = 0;   // consecutive hot samples while off
    int coolRun_ = 0;  // consecutive cool samples while on
};

// Long-term detector: daily totals of time at >= 38 °C, >= 43 °C and >= 99 %, over 7 days.
struct DayTotals {
    int64_t at38Ms = 0;
    int64_t at43Ms = 0;
    int64_t fullMs = 0;
    bool operator==(const DayTotals&) const = default;
};

class LongTermDetector {
  public:
    static constexpr int64_t kDayMs = 24LL * 60 * 60 * 1000;
    static constexpr size_t kDays = 7;
    static constexpr int64_t kAt38LimitMs = 324000000;  // 90 h
    static constexpr int64_t kAt43LimitMs = 252000000;  // 70 h
    static constexpr int64_t kFullLimitMs = 360000000;  // 100 h
    // A longer gap (the service stopped, or the clock is wrong) is not counted.
    static constexpr int64_t kMaxStepMs = 6LL * 60 * 60 * 1000;

    // `elapsedMs` since the previous sample; the conditions are those of the previous sample,
    // which held over that interval.
    void advance(int64_t elapsedMs) {
        if (elapsedMs <= 0) return;
        const int64_t dt = std::min(elapsedMs, kMaxStepMs);
        if (last38_) today_.at38Ms += dt;
        if (last43_) today_.at43Ms += dt;
        if (lastFull_) today_.fullMs += dt;
        todayMs_ += dt;
        if (todayMs_ >= kDayMs) closeDay();
    }

    // The conditions from now on.
    void observe(int tempDeciC, int capacityPercent) {
        last38_ = tempDeciC >= 380;
        last43_ = tempDeciC >= 430;
        lastFull_ = capacityPercent >= 99;
    }

    bool on() const { return on_; }
    const std::deque<DayTotals>& days() const { return days_; }
    const DayTotals& today() const { return today_; }
    int64_t todayMs() const { return todayMs_; }

    std::string serialize() const {
        std::ostringstream out;
        out << "v1 " << on_ << ' ' << todayMs_ << ' ' << days_.size();
        auto put = [&out](const DayTotals& d) {
            out << ' ' << d.at38Ms << ' ' << d.at43Ms << ' ' << d.fullMs;
        };
        put(today_);
        for (const auto& d : days_) put(d);
        return out.str();
    }

    // Returns nothing for a damaged or inconsistent file, so the caller starts afresh.
    static std::optional<LongTermDetector> parse(const std::string& text) {
        std::istringstream in(text);
        std::string tag;
        int on = -1;
        LongTermDetector d;
        size_t count = 0;
        if (!(in >> tag >> on >> d.todayMs_ >> count) || tag != "v1" || (on != 0 && on != 1) ||
            count >= kDays || d.todayMs_ < 0 || d.todayMs_ >= kDayMs) {
            return std::nullopt;
        }
        d.on_ = on == 1;
        auto get = [&in](DayTotals& t, int64_t span) {
            return static_cast<bool>(in >> t.at38Ms >> t.at43Ms >> t.fullMs) && t.at43Ms >= 0 &&
                   t.at43Ms <= t.at38Ms && t.at38Ms <= span && t.fullMs >= 0 && t.fullMs <= span;
        };
        if (!get(d.today_, d.todayMs_)) return std::nullopt;
        for (size_t i = 0; i < count; ++i) {
            DayTotals t;
            if (!get(t, kDayMs + kMaxStepMs)) return std::nullopt;
            d.days_.push_back(t);
        }
        std::string rest;
        if (in >> rest) return std::nullopt;
        return d;
    }

  private:
    void closeDay() {
        days_.push_back(today_);
        today_ = DayTotals();
        todayMs_ = 0;
        if (days_.size() < kDays) return;
        DayTotals sum;
        for (const auto& d : days_) {
            sum.at38Ms += d.at38Ms;
            sum.at43Ms += d.at43Ms;
            sum.fullMs += d.fullMs;
        }
        on_ = sum.at38Ms >= kAt38LimitMs || sum.at43Ms >= kAt43LimitMs || sum.fullMs >= kFullLimitMs;
        // Stock: when the week qualifies, start a new week, so protection stays on at least
        // 7 days; otherwise slide the window by one day.
        if (on_) {
            days_.clear();
        } else {
            days_.pop_front();
        }
    }

    bool on_ = false;
    bool last38_ = false;
    bool last43_ = false;
    bool lastFull_ = false;
    DayTotals today_;
    int64_t todayMs_ = 0;
    std::deque<DayTotals> days_;  // closed days, oldest first; fewer than kDays between closes
};

}  // namespace sheng::health
