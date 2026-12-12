/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "android.hardware.health-service.sheng"

#include <android-base/logging.h>
#include <android/binder_interface_utils.h>
#include <cutils/klog.h>
#include <cutils/properties.h>
#include <fcntl.h>
#include <health-impl/ChargerUtils.h>
#include <health-impl/Health.h>
#include <health/utils.h>
#include <unistd.h>

#include <atomic>
#include <array>
#include <memory>
#include <string_view>

#include "HealthMath.h"

using aidl::android::hardware::health::HalHealthLoop;
using aidl::android::hardware::health::Health;
using aidl::android::hardware::health::HealthInfo;

#if !CHARGER_FORCE_NO_UI
using aidl::android::hardware::health::charger::ChargerCallback;
using aidl::android::hardware::health::charger::ChargerModeMain;
namespace aidl::android::hardware::health {
class ChargerCallbackImpl : public ChargerCallback {
  public:
    ChargerCallbackImpl(const std::shared_ptr<Health>& service) : ChargerCallback(service) {}
    bool ChargerEnableSuspend() override { return true; }
};
}  // namespace aidl::android::hardware::health
#endif

namespace {

constexpr const char* kInstanceName = "default";
constexpr std::string_view kChargerArg{"--charger"};
constexpr int kRetryCount = 100;

constexpr std::array<std::string_view, 3> kUcsiPsyNames = {
    "ucsi-source-psy-soc:qcom,pmic_glink:qcom,ucsi1",
    "ucsi-source-psy-soc:qcom,pmic_glink:qcom,ucsi2",
    "ucsi-source-psy-soc:pmic-glink:ucsi-glink1",
};

class ShengHealth final : public Health {
  public:
    ShengHealth(std::string_view instance_name, std::unique_ptr<struct healthd_config>&& config)
        : Health(instance_name, std::move(config)) {}

    ndk::ScopedAStatus getChargeCounterUah(int32_t* out) override {
        auto status = Health::getChargeCounterUah(out);
        if (!status.isOk() || out == nullptr) {
            return status;
        }

        int32_t full = lastFullChargeUah_.load(std::memory_order_relaxed);
        int32_t cap = lastCapacityPct_.load(std::memory_order_relaxed);
        if (full < sheng::health::kMinValidFullChargeUah) {
            HealthInfo info{};
            if (getHealthInfo(&info).isOk()) {
                full = sheng::health::effectiveFullChargeUah(
                    info.batteryFullChargeUah, info.batteryFullChargeDesignCapacityUah);
                cap = info.batteryLevel;
            }
        } else {
            int32_t liveCap = 0;
            if (getCapacity(&liveCap).isOk()) {
                cap = liveCap;
            }
        }

        *out = sheng::health::normalizeChargeCounterUah(*out, full, cap);
        return status;
    }

  protected:
    void UpdateHealthInfo(HealthInfo* health_info) override {
        if (health_info == nullptr) {
            return;
        }
        const int32_t effectiveFull = sheng::health::effectiveFullChargeUah(
            health_info->batteryFullChargeUah,
            health_info->batteryFullChargeDesignCapacityUah);
        lastFullChargeUah_.store(effectiveFull, std::memory_order_relaxed);
        lastCapacityPct_.store(health_info->batteryLevel, std::memory_order_relaxed);

        health_info->batteryChargeCounterUah = sheng::health::normalizeChargeCounterUah(
            health_info->batteryChargeCounterUah, effectiveFull, health_info->batteryLevel);
    }

  private:
    std::atomic<int32_t> lastFullChargeUah_{0};
    std::atomic<int32_t> lastCapacityPct_{0};
};

void waitForBatteryCapacity(struct healthd_config* hc) {
    for (const auto& name : kUcsiPsyNames) {
        hc->ignorePowerSupplyNames.push_back(android::String8(name.data(), name.size()));
    }

    if (property_get_bool("persist.vendor.hal_health.no_batt_psy", false)) {
        KLOG_INFO(LOG_TAG, "no support for batt_psy\n");
        return;
    }

    for (int attempt = 0; attempt < kRetryCount; ++attempt) {
        const int fd = open("/sys/class/power_supply/battery/capacity", O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            unsigned char buf = 0;
            const ssize_t ret = read(fd, &buf, 1);
            close(fd);
            if (ret >= 0) {
                KLOG_INFO(LOG_TAG, "Read Batt Capacity after %d retries ret : %zd\n", attempt, ret);
                return;
            }
        }
        usleep(100000);
    }

    KLOG_ERROR(LOG_TAG, "Cannot read battery/capacity after %d retries\n", kRetryCount);
}

}  // namespace

int main(int argc, char** argv) {
#ifdef __ANDROID_RECOVERY__
    android::base::InitLogging(argv, android::base::KernelLogger);
#endif
    auto config = std::make_unique<healthd_config>();
    ::android::hardware::health::InitHealthdConfig(config.get());
    waitForBatteryCapacity(config.get());
    // The Xiaomi aggregate gauge supplies measured SOH outside power_supply.
    config->batteryStateOfHealthPath = android::String8("/sys/class/qcom-battery/soh");
    auto binder = ndk::SharedRefBase::make<ShengHealth>(kInstanceName, std::move(config));

    if (argc >= 2 && argv[1] == kChargerArg) {
#if !CHARGER_FORCE_NO_UI
        KLOG_INFO(LOG_TAG, "Starting charger mode with UI.");
        auto charger_callback =
            std::make_shared<aidl::android::hardware::health::ChargerCallbackImpl>(binder);
        return ChargerModeMain(binder, charger_callback);
#endif
        KLOG_INFO(LOG_TAG, "Starting charger mode without UI.");
    } else {
        KLOG_INFO(LOG_TAG, "Starting health HAL.");
    }

    auto hal_health_loop = std::make_shared<HalHealthLoop>(binder, binder);
    return hal_health_loop->StartLoop();
}
