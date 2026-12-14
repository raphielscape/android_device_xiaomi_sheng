// SPDX-License-Identifier: Apache-2.0
#define LOG_TAG "vendor.lineage.health-service.sheng"

#include "SmartCharge.h"

#include <aidl/vendor/lineage/health/BnChargingControl.h>
#include <aidl/vendor/lineage/health/ChargingControlSupportedMode.h>
#include <aidl/vendor/lineage/health/ChargingLimitInfo.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include <mutex>
#include <string>

using aidl::vendor::lineage::health::BnChargingControl;
using aidl::vendor::lineage::health::ChargingControlSupportedMode;
using aidl::vendor::lineage::health::ChargingLimitInfo;
using sheng::health::smartChgValue;

namespace {

constexpr char kInputSuspend[] = "/sys/class/qcom-battery/input_suspend";
constexpr char kSmartChg[] = "/sys/class/qcom-battery/smart_chg";

// Charging control for the framework's Charging control page.
//  - LIMIT: the charger firmware holds the battery at a percentage (see SmartCharge.h). The
//    framework uses it for the limit mode and, at 100 %, to finish adaptive charging.
//  - TOGGLE: input_suspend stops charger input; the fallback when LIMIT is not chosen.
class ChargingControl final : public BnChargingControl {
  public:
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
                static_cast<int>(ChargingControlSupportedMode::LIMIT);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setChargingLimit(const ChargingLimitInfo& limit) override {
        // The firmware keeps its own recharge band, so only the maximum is used.
        const int32_t value = smartChgValue(limit.max);
        std::lock_guard<std::mutex> lock(mutex_);
        if (!android::base::WriteStringToFile(std::to_string(value), kSmartChg)) {
            return failure("write smart_chg");
        }
        limit_ = limit;
        LOG(INFO) << "Charging limit max=" << limit.max << " smart_chg=" << value;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getChargingLimit(ChargingLimitInfo* limit) override {
        // smart_chg reads back in a different format than it is written; report the request.
        std::lock_guard<std::mutex> lock(mutex_);
        *limit = limit_;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setChargingDeadline(int64_t /* deadline */) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    ndk::ScopedAStatus getChargingDeadline(int64_t* /* deadline */) override {
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

  private:
    static ndk::ScopedAStatus failure(const char* what) {
        PLOG(ERROR) << "Failed to " << what;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    std::mutex mutex_;
    ChargingLimitInfo limit_{.max = 100, .min = 0};
};

}  // namespace

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto service = ndk::SharedRefBase::make<ChargingControl>();
    const std::string instance = std::string(ChargingControl::descriptor) + "/default";
    CHECK_EQ(AServiceManager_addService(service->asBinder().get(), instance.c_str()), STATUS_OK);
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // not reached
}
