// SPDX-License-Identifier: Apache-2.0
#define LOG_TAG "vendor.lineage.health-service.sheng"

#include "BatteryHealth.h"
#include "SmartCharge.h"

#include <aidl/vendor/lineage/health/BnChargingControl.h>
#include <aidl/vendor/lineage/health/ChargingControlSupportedMode.h>
#include <aidl/vendor/lineage/health/ChargingLimitInfo.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <android-base/unique_fd.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <poll.h>
#include <stdio.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#include <chrono>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

using aidl::vendor::lineage::health::BnChargingControl;
using aidl::vendor::lineage::health::ChargingControlSupportedMode;
using aidl::vendor::lineage::health::ChargingLimitInfo;
using sheng::health::HoldState;
using sheng::health::kNanosPerSecond;
using sheng::health::LongTermDetector;
using sheng::health::PeakDetector;
using sheng::health::smartBattValue;

namespace {

constexpr char kInputSuspend[] = "/sys/class/qcom-battery/input_suspend";
constexpr char kSmartChg[] = "/sys/class/qcom-battery/smart_chg";
constexpr int64_t kRetryNs = 60 * kNanosPerSecond;

int64_t bootTimeNs() {
    timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return ts.tv_sec * kNanosPerSecond + ts.tv_nsec;
}

// Charging control for the framework's Charging optimization page.
//  - LIMIT: the charger firmware holds the battery at a percentage (see SmartCharge.h).
//  - DEADLINE: adaptive and scheduled charging. The firmware holds at 80 %, and a wake alarm
//    releases the hold so that charging finishes by the deadline. The framework needs this mode:
//    without it, those modes select its Limit provider, which does not implement them and throws
//    in system_server.
//  - TOGGLE: input_suspend stops charger input. The framework uses it only without LIMIT.
class ChargingControl final : public BnChargingControl {
  public:
    ChargingControl()
        : hold_([](int32_t value) {
              return android::base::WriteStringToFile(std::to_string(value), kSmartChg);
          }) {
        // CLOCK_BOOTTIME_ALARM wakes the tablet from suspend; it needs CAP_WAKE_ALARM.
        timer_.reset(timerfd_create(CLOCK_BOOTTIME_ALARM, TFD_CLOEXEC | TFD_NONBLOCK));
        if (!timer_.ok()) {
            PLOG(WARNING) << "No wake alarm; an adaptive release waits until the tablet wakes";
            timer_.reset(timerfd_create(CLOCK_BOOTTIME, TFD_CLOEXEC | TFD_NONBLOCK));
        }
        CHECK(timer_.ok()) << "timerfd_create";
        std::lock_guard<std::mutex> lock(mutex_);
        if (!hold_.start()) PLOG(ERROR) << "Failed to release smart_chg at start";
    }

    int timerFd() const { return timer_.get(); }

    // Sends the charge hold again (see HoldState::reassert).
    void reassert() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!hold_.reassert()) PLOG(ERROR) << "Failed to re-send smart_chg";
    }

    // The release timer expired: release the adaptive hold if its time has come.
    void onTimer() {
        uint64_t expirations;
        if (TEMP_FAILURE_RETRY(read(timer_.get(), &expirations, sizeof(expirations))) !=
            sizeof(expirations)) {
            return;  // Disarmed after poll() saw it; nothing to do.
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (hold_.fire(bootTimeNs())) {
            if (!hold_.releaseAtNs()) LOG(INFO) << "Adaptive charging: hold released";
            syncTimer();
        } else {
            PLOG(ERROR) << "Failed to release smart_chg; retrying";
            arm(bootTimeNs() + kRetryNs);
        }
    }

    ndk::ScopedAStatus getChargingEnabled(bool* enabled) override {
        std::string value;
        if (!android::base::ReadFileToString(kInputSuspend, &value)) return failure("read input_suspend");
        *enabled = android::base::Trim(value) == "0";
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setChargingEnabled(bool enabled) override {
        if (!android::base::WriteStringToFile(enabled ? "0" : "1", kInputSuspend)) {
            return failure("write input_suspend");
        }
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getSupportedMode(int* mode) override {
        *mode = static_cast<int>(ChargingControlSupportedMode::TOGGLE) |
                static_cast<int>(ChargingControlSupportedMode::DEADLINE) |
                static_cast<int>(ChargingControlSupportedMode::LIMIT);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setChargingLimit(const ChargingLimitInfo& limit) override {
        // The firmware keeps its own recharge band, so only the maximum is used.
        std::lock_guard<std::mutex> lock(mutex_);
        if (!hold_.setLimit(limit.max)) return failure("write smart_chg");
        syncTimer();
        LOG(INFO) << "Charging limit max=" << limit.max << " held=" << hold_.reported();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getChargingLimit(ChargingLimitInfo* limit) override {
        // smart_chg reads back in a different format than it is written, so report the value
        // that was written last, whichever request wrote it.
        std::lock_guard<std::mutex> lock(mutex_);
        limit->max = hold_.reported();
        limit->min = 0;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setChargingDeadline(int64_t deadline) override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!hold_.setDeadline(bootTimeNs(), deadline)) return failure("write smart_chg");
        deadline_ = deadline;
        syncTimer();
        LOG(INFO) << "Charging deadline " << deadline << " s, held=" << hold_.reported();
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getChargingDeadline(int64_t* deadline) override {
        std::lock_guard<std::mutex> lock(mutex_);
        *deadline = deadline_;
        return ndk::ScopedAStatus::ok();
    }

  private:
    static ndk::ScopedAStatus failure(const char* what) {
        PLOG(ERROR) << "Failed to " << what;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    // Arms the timer at the pending release, or disarms it. Caller holds mutex_.
    void syncTimer() {
        if (const auto at = hold_.releaseAtNs()) {
            arm(*at);
        } else {
            itimerspec off{};
            if (timerfd_settime(timer_.get(), 0, &off, nullptr) != 0) PLOG(ERROR) << "disarm";
        }
    }

    void arm(int64_t atNs) {
        itimerspec spec{};
        spec.it_value.tv_sec = atNs / kNanosPerSecond;
        spec.it_value.tv_nsec = atNs % kNanosPerSecond;
        if (timerfd_settime(timer_.get(), TFD_TIMER_ABSTIME, &spec, nullptr) != 0) {
            PLOG(ERROR) << "Failed to arm the release timer";
        }
    }

    std::mutex mutex_;
    HoldState hold_;
    android::base::unique_fd timer_;
    int64_t deadline_ = -1;
};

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
        const std::string tmp = std::string(kStateFile) + ".tmp";
        if (!android::base::WriteStringToFile(longTerm_.serialize(), tmp) ||
            rename(tmp.c_str(), kStateFile) != 0) {
            PLOG(ERROR) << "Failed to save " << kStateFile;
        }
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

// One thread for all timers: the adaptive release and the health samples.
[[noreturn]] void runLoop(std::shared_ptr<ChargingControl> control) {
    HealthMonitor health;
    // Re-send the firmware state every 10 idle samples (10 minutes while awake).
    constexpr int kReassertTicks = 10;
    int idleTicks = 0;
    pollfd fds[] = {{control->timerFd(), POLLIN, 0},
                    {health.wakeFd(), POLLIN, 0},
                    {health.idleFd(), POLLIN, 0}};
    for (;;) {
        if (TEMP_FAILURE_RETRY(poll(fds, std::size(fds), -1)) < 0) {
            PLOG(ERROR) << "poll";
            std::this_thread::sleep_for(std::chrono::seconds(1));
            continue;
        }
        if (fds[0].revents & POLLIN) control->onTimer();
        if (fds[1].revents & POLLIN) health.onTimer(fds[1].fd, true);
        if (fds[2].revents & POLLIN) {
            if (++idleTicks >= kReassertTicks) {
                idleTicks = 0;
                control->reassert();
                health.forceRewrite();
            }
            health.onTimer(fds[2].fd, false);
        }
    }
}

}  // namespace

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto service = ndk::SharedRefBase::make<ChargingControl>();
    std::thread(runLoop, service).detach();
    const std::string instance = std::string(ChargingControl::descriptor) + "/default";
    CHECK_EQ(AServiceManager_addService(service->asBinder().get(), instance.c_str()), STATUS_OK);
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // not reached
}
