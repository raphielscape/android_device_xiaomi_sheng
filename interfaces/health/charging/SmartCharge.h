// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

namespace sheng::health {

// The charge hold of the Xiaomi charger firmware (ADSP battery manager), written through
// /sys/class/qcom-battery/smart_chg: the upper 16 bits hold the limit percentage, the lower bits
// the function (bit 0 = on). HyperOS Security Center (ChargeProtectionUtils) writes
// (limit << 16) | 3 for its navigation protection and 0x2 to end it. The sheng firmware enforces
// only that function: it sets the SOC ceiling (soc_upper_thre = limit * 100) and stops charging
// above it, and the tablet then runs from the charger. The "always" function, (limit << 16) | 0x11,
// is decoded but not enforced on sheng; stock does not offer it here (persist.vendor.smartchg 0).
// Checked with the ADSP charger log (charger_ulog) on the tablet for limits 80 and 90.
constexpr int kSmartChgHold = 0x3;
constexpr int kSmartChgRelease = 0x2;
constexpr int kMinLimitPercent = 20;  // The lowest limit that this HAL sends.

// Adaptive charging: hold here, then release so that charging finishes by the deadline.
constexpr int32_t kAdaptiveHoldPercent = 80;
constexpr int64_t kAdaptiveFinishSeconds = 2 * 60 * 60;
// Longest hold that one deadline can start, so the release time cannot overflow.
constexpr int64_t kMaxHoldSeconds = 7 * 24 * 60 * 60;
// Reported limit while the firmware state is not known. It equals no request (0..100), so the
// framework never skips a request because of it.
constexpr int32_t kUnknownPercent = -1;
constexpr int64_t kNanosPerSecond = 1000000000;

// The percentage that the firmware holds for a request; 100 means released.
inline int32_t normPercent(int32_t maxPercent) {
    if (maxPercent >= 100) return 100;
    return std::clamp<int32_t>(maxPercent, kMinLimitPercent, 99);
}

// Value for a charging limit request. A maximum of 100 % or more releases the hold.
inline int32_t smartChgValue(int32_t maxPercent) {
    if (maxPercent >= 100) return kSmartChgRelease;
    return (normPercent(maxPercent) << 16) | kSmartChgHold;
}

// The one smart_chg hold that the limit and adaptive (deadline) requests share. The last
// successful request wins, and reported() is always what the firmware was last set to. The
// framework's Limit provider skips a request when the reported maximum already equals it, so a
// report of anything else could leave a hold in place. A failed write changes nothing.
// Model and proofs: sheng-charging-invariants.lean, section 3 (workspace root).
class HoldState {
  public:
    using Writer = std::function<bool(int32_t smartChg)>;

    explicit HoldState(Writer write) : write_(std::move(write)) {}

    // A previous instance can have left a hold, so start from a known release.
    bool start() { return apply(100); }

    bool setLimit(int32_t maxPercent) {
        if (!apply(maxPercent)) return false;
        releaseAtNs_.reset();
        return true;
    }

    // deadline: seconds from nowNs until the battery should be full; -1 cancels.
    bool setDeadline(int64_t nowNs, int64_t deadline) {
        if (deadline <= kAdaptiveFinishSeconds) {
            if (!apply(100)) return false;
            releaseAtNs_.reset();
            return true;
        }
        if (!apply(kAdaptiveHoldPercent)) return false;
        const int64_t holdSeconds = std::min(deadline - kAdaptiveFinishSeconds, kMaxHoldSeconds);
        releaseAtNs_ = nowNs + holdSeconds * kNanosPerSecond;
        return true;
    }

    // The release timer expired. Releases only an adaptive hold whose time has come.
    bool fire(int64_t nowNs) {
        if (!releaseAtNs_ || nowNs < *releaseAtNs_) return true;
        if (!apply(100)) return false;
        releaseAtNs_.reset();
        return true;
    }

    // Sends the reported state again. An ADSP restart clears the firmware hold, and the kernel
    // driver does not restore it. An unknown state is released, as at start.
    bool reassert() { return apply(reported_ == kUnknownPercent ? 100 : reported_); }

    int32_t reported() const { return reported_; }
    std::optional<int64_t> releaseAtNs() const { return releaseAtNs_; }

  private:
    bool apply(int32_t maxPercent) {
        if (!write_(smartChgValue(maxPercent))) return false;
        reported_ = normPercent(maxPercent);
        return true;
    }

    Writer write_;
    int32_t reported_ = kUnknownPercent;
    std::optional<int64_t> releaseAtNs_;
};

}  // namespace sheng::health
