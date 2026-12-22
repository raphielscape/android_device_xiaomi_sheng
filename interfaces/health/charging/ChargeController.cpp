// SPDX-License-Identifier: Apache-2.0
#define LOG_TAG "android.hardware.health-service.sheng"

#include "ChargeController.h"

#include "BatteryHealth.h"
#include "ChargePolicyFile.h"
#include "SmartCharge.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <android-base/unique_fd.h>
#include <poll.h>
#include <stdio.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#include <chrono>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace sheng::health {
namespace {

constexpr char kSmartChg[] = "/sys/class/qcom-battery/smart_chg";
constexpr char kPolicyFile[] = "/data/vendor/sheng_health/charging_policy";

int64_t bootTimeNs() {
    timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return ts.tv_sec * kNanosPerSecond + ts.tv_nsec;
}

bool replaceFile(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    if (android::base::WriteStringToFile(text, tmp) && rename(tmp.c_str(), path.c_str()) == 0) {
        return true;
    }
    PLOG(ERROR) << "Failed to save " << path;
    return false;
}

// Battery health protection (BatteryHealth.h): samples the battery and writes smart_batt.
// Runs only on the loop thread, so it needs no lock.
class HealthMonitor {
  public:
    HealthMonitor() {
        // While a charger is connected, sample every 30 s on a wake alarm, as stock does.
        wakeTimer_.reset(timerfd_create(CLOCK_BOOTTIME_ALARM, TFD_CLOEXEC | TFD_NONBLOCK));
        if (!wakeTimer_.ok()) {
            PLOG(WARNING) << "No wake alarm; health samples only while the tablet is awake";
            wakeTimer_.reset(timerfd_create(CLOCK_BOOTTIME, TFD_CLOEXEC | TFD_NONBLOCK));
        }
        // Without a charger, sample every 60 s while awake for the long-term totals.
        idleTimer_.reset(timerfd_create(CLOCK_BOOTTIME, TFD_CLOEXEC | TFD_NONBLOCK));
        CHECK(wakeTimer_.ok() && idleTimer_.ok()) << "timerfd_create";
        setPeriod(idleTimer_.get(), kIdlePeriodS);

        std::string text;
        if (android::base::ReadFileToString(kStateFile, &text)) {
            if (auto loaded = LongTermDetector::parse(text)) {
                longTerm_ = *loaded;
            } else {
                LOG(WARNING) << "Ignoring a damaged " << kStateFile;
            }
        }
        lastSampleNs_ = bootTimeNs();
        lastSaveNs_ = lastSampleNs_;
        sample(false);
    }

    int wakeFd() const { return wakeTimer_.get(); }

    // An ADSP restart clears smart_batt and the kernel driver does not restore it (it even
    // reports success while the link is down), so write it again at the next sample.
    void forceRewrite() { written_ = -1; }
    int idleFd() const { return idleTimer_.get(); }

    // fromWakeTimer: the 30 s charging sample, which also feeds the peak detector.
    void onTimer(int fd, bool fromWakeTimer) {
        uint64_t expirations;
        if (TEMP_FAILURE_RETRY(read(fd, &expirations, sizeof(expirations))) != sizeof(expirations)) {
            return;
        }
        sample(fromWakeTimer);
    }

  private:
    static constexpr char kStateFile[] = "/data/vendor/sheng_health/state";
    static constexpr char kSmartBatt[] = "/sys/class/qcom-battery/smart_batt";
    static constexpr char kEnableProp[] = "persist.vendor.sheng.battery_health";
    static constexpr int kChargingPeriodS = 30;
    static constexpr int kIdlePeriodS = 60;
    static constexpr int64_t kSaveIntervalNs = 10 * 60 * kNanosPerSecond;

    static std::optional<int> readInt(const char* path) {
        std::string text;
        int value;
        if (!android::base::ReadFileToString(path, &text) ||
            !android::base::ParseInt(android::base::Trim(text), &value)) {
            return std::nullopt;
        }
        return value;
    }

    static bool charging() {
        return readInt("/sys/class/power_supply/usb/online").value_or(0) == 1 ||
               readInt("/sys/class/power_supply/wireless/online").value_or(0) == 1;
    }

    static void setPeriod(int fd, int seconds) {
        itimerspec spec{};
        spec.it_value.tv_sec = seconds;
        spec.it_interval.tv_sec = seconds;
        if (timerfd_settime(fd, 0, &spec, nullptr) != 0) PLOG(ERROR) << "timerfd_settime";
    }

    void sample(bool peakSample) {
        const int64_t now = bootTimeNs();
        const size_t daysBefore = longTerm_.days().size();
        const bool onBefore = longTerm_.on();
        longTerm_.advance((now - lastSampleNs_) / 1000000);
        lastSampleNs_ = now;

        const auto temp = readInt("/sys/class/power_supply/battery/temp");
        const auto capacity = readInt("/sys/class/power_supply/battery/capacity");
        const auto level = readInt("/sys/class/power_supply/battery/charge_control_limit");
        if (temp && capacity) longTerm_.observe(*temp, *capacity);

        const bool plugged = charging();
        if (plugged != plugged_) {
            plugged_ = plugged;
            if (plugged) {
                setPeriod(wakeTimer_.get(), kChargingPeriodS);
            } else {
                itimerspec off{};
                timerfd_settime(wakeTimer_.get(), 0, &off, nullptr);
                peak_.reset();
            }
        }
        if (plugged && peakSample && temp && level) peak_.sample(*temp, *level);

        const bool enabled = android::base::GetBoolProperty(kEnableProp, true);
        const int32_t value = smartBattValue(enabled, peak_.on(), longTerm_.on());
        if (value != written_) {
            if (android::base::WriteStringToFile(std::to_string(value), kSmartBatt)) {
                if (value != logged_) {
                    LOG(INFO) << "smart_batt " << logged_ << " -> " << value << " (enabled="
                              << enabled << " peak=" << peak_.on()
                              << " long-term=" << longTerm_.on() << ")";
                    logged_ = value;
                }
                written_ = value;
            } else {
                PLOG(ERROR) << "Failed to write smart_batt";
            }
        }

        if (longTerm_.days().size() != daysBefore || longTerm_.on() != onBefore ||
            now - lastSaveNs_ >= kSaveIntervalNs) {
            save();
            lastSaveNs_ = now;
        }
    }

    void save() {
        replaceFile(kStateFile, longTerm_.serialize());
    }

    android::base::unique_fd wakeTimer_;
    android::base::unique_fd idleTimer_;
    PeakDetector peak_;
    LongTermDetector longTerm_;
    bool plugged_ = false;
    int32_t written_ = -1;  // Unknown: the first sample always writes.
    int32_t logged_ = -1;
    int64_t lastSampleNs_ = 0;
    int64_t lastSaveNs_ = 0;
};

}  // namespace

struct ChargeController::State {
    State()
        : hold([](int32_t value) {
              return android::base::WriteStringToFile(std::to_string(value), kSmartChg);
          }) {}

    // Caller holds mutex.
    bool apply(Policy wanted) {
        if (!hold.setLimit(limitPercent(wanted))) return false;
        policy = wanted;
        return true;
    }

    mutable std::mutex mutex;
    HoldState hold;
    Policy policy = Policy::kDefault;
};

ChargeController::ChargeController() : state_(std::make_shared<State>()) {}
ChargeController::~ChargeController() = default;

bool ChargeController::setPolicy(Policy policy) {
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (!state_->apply(policy)) {
        PLOG(ERROR) << "Failed to write smart_chg";
        return false;
    }
    replaceFile(kPolicyFile, serializePolicy(policy));
    LOG(INFO) << "Charging policy " << serializePolicy(policy) << ", hold at "
              << state_->hold.reported() << " %";
    return true;
}

ChargeController::Policy ChargeController::policy() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->policy;
}

void ChargeController::start() {
    {
        std::string text;
        const Policy stored = android::base::ReadFileToString(kPolicyFile, &text)
                                      ? parsePolicy(text)
                                      : Policy::kDefault;
        std::lock_guard<std::mutex> lock(state_->mutex);
        // A previous instance can have left another hold, so always write the state.
        if (!state_->apply(stored)) PLOG(ERROR) << "Failed to write smart_chg at start";
    }
    std::thread([state = state_] {
        HealthMonitor health;
        // Send the firmware state again after 10 idle samples (10 minutes while awake).
        constexpr int kReassertTicks = 10;
        int idleTicks = 0;
        pollfd fds[] = {{health.wakeFd(), POLLIN, 0}, {health.idleFd(), POLLIN, 0}};
        for (;;) {
            if (TEMP_FAILURE_RETRY(poll(fds, std::size(fds), -1)) < 0) {
                PLOG(ERROR) << "poll";
                std::this_thread::sleep_for(std::chrono::seconds(1));
                continue;
            }
            if (fds[0].revents & POLLIN) health.onTimer(fds[0].fd, true);
            if (fds[1].revents & POLLIN) {
                if (++idleTicks >= kReassertTicks) {
                    idleTicks = 0;
                    std::lock_guard<std::mutex> lock(state->mutex);
                    if (!state->hold.reassert()) PLOG(ERROR) << "Failed to write smart_chg again";
                    health.forceRewrite();
                }
                health.onTimer(fds[1].fd, false);
            }
        }
    }).detach();
}

}  // namespace sheng::health
