// SPDX-License-Identifier: Apache-2.0
#define LOG_TAG "vendor.lineage.health-service.sheng"

#include "SmartCharge.h"

#include <aidl/vendor/lineage/health/BnChargingControl.h>
#include <aidl/vendor/lineage/health/ChargingControlSupportedMode.h>
#include <aidl/vendor/lineage/health/ChargingLimitInfo.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android-base/unique_fd.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#include <chrono>
#include <mutex>
#include <string>
#include <thread>

using aidl::vendor::lineage::health::BnChargingControl;
using aidl::vendor::lineage::health::ChargingControlSupportedMode;
using aidl::vendor::lineage::health::ChargingLimitInfo;
using sheng::health::HoldState;
using sheng::health::kNanosPerSecond;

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
        timer_.reset(timerfd_create(CLOCK_BOOTTIME_ALARM, TFD_CLOEXEC));
        if (!timer_.ok()) {
            PLOG(WARNING) << "No wake alarm; an adaptive release waits until the tablet wakes";
            timer_.reset(timerfd_create(CLOCK_BOOTTIME, TFD_CLOEXEC));
        }
        CHECK(timer_.ok()) << "timerfd_create";
        std::lock_guard<std::mutex> lock(mutex_);
        if (!hold_.start()) PLOG(ERROR) << "Failed to release smart_chg at start";
    }

    // Runs on its own thread: releases the adaptive hold when the timer expires.
    void runTimer() {
        for (;;) {
            uint64_t expirations;
            if (TEMP_FAILURE_RETRY(read(timer_.get(), &expirations, sizeof(expirations))) !=
                sizeof(expirations)) {
                PLOG(ERROR) << "Failed to read the release timer";
                std::this_thread::sleep_for(std::chrono::seconds(1));
                continue;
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

}  // namespace

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto service = ndk::SharedRefBase::make<ChargingControl>();
    std::thread([service] { service->runTimer(); }).detach();
    const std::string instance = std::string(ChargingControl::descriptor) + "/default";
    CHECK_EQ(AServiceManager_addService(service->asBinder().get(), instance.c_str()), STATUS_OK);
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // not reached
}
