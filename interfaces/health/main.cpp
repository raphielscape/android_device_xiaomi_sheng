/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#define LOG_TAG "android.hardware.health-service.sheng"

#include <android-base/logging.h>
#include <android/binder_interface_utils.h>
#include <cutils/klog.h>
#include <android-base/file.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <cutils/properties.h>
#include <dirent.h>
#include <fcntl.h>
#include <health-impl/ChargerUtils.h>
#include <health-impl/Health.h>
#include <health/utils.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ChargeController.h"
#include "HealthMath.h"

using aidl::android::hardware::health::BatteryChargingPolicy;
using aidl::android::hardware::health::BatteryChargingState;
using aidl::android::hardware::health::BatteryStatus;
using aidl::android::hardware::health::HalHealthLoop;
using aidl::android::hardware::health::Health;
using aidl::android::hardware::health::HealthInfo;
using sheng::health::BatteryStatusCode;
using sheng::health::ChargeController;

static_assert(static_cast<int32_t>(BatteryStatus::UNKNOWN) ==
              static_cast<int32_t>(BatteryStatusCode::UNKNOWN));
static_assert(static_cast<int32_t>(BatteryStatus::CHARGING) ==
              static_cast<int32_t>(BatteryStatusCode::CHARGING));
static_assert(static_cast<int32_t>(BatteryStatus::DISCHARGING) ==
              static_cast<int32_t>(BatteryStatusCode::DISCHARGING));
static_assert(static_cast<int32_t>(BatteryStatus::NOT_CHARGING) ==
              static_cast<int32_t>(BatteryStatusCode::NOT_CHARGING));
static_assert(static_cast<int32_t>(BatteryStatus::FULL) ==
              static_cast<int32_t>(BatteryStatusCode::FULL));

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

inline bool isPowerConnected(const HealthInfo& info) {
    return info.chargerAcOnline || info.chargerUsbOnline || info.chargerWirelessOnline;
}

constexpr const char* kPowerSupplyPath = "/sys/class/power_supply";

// The supply types that BatteryMonitor maps to AC, USB or wireless. Docks are
// left out, as in isPowerConnected() and the VTS status check.
bool isChargerType(std::string_view type) {
    constexpr std::array<std::string_view, 12> kTypes = {
        "Mains",  "USB",     "USB_DCP", "USB_HVDCP", "USB_HVDCP_3", "USB_HVDCP_3P5",
        "USB_CDP", "USB_ACA", "USB_C",  "USB_PD",    "USB_PD_DRP",  "Wireless",
    };
    return std::find(kTypes.begin(), kTypes.end(), type) != kTypes.end();
}

bool isIgnoredSupply(std::string_view name) {
    return std::find(kUcsiPsyNames.begin(), kUcsiPsyNames.end(), name) != kUcsiPsyNames.end();
}

// The online nodes of the chargers that BatteryMonitor::updateValues() reads.
std::vector<std::string> findChargerOnlinePaths() {
    std::vector<std::string> paths;
    std::unique_ptr<DIR, decltype(&closedir)> dir(opendir(kPowerSupplyPath), closedir);
    if (dir == nullptr) {
        return paths;
    }
    while (const struct dirent* entry = readdir(dir.get())) {
        const std::string_view name = entry->d_name;
        if (name == "." || name == ".." || isIgnoredSupply(name)) {
            continue;
        }
        const std::string base = std::string(kPowerSupplyPath) + "/" + std::string(name);
        std::string type;
        if (!android::base::ReadFileToString(base + "/type", &type) ||
            !isChargerType(android::base::Trim(type))) {
            continue;
        }
        const std::string online = base + "/online";
        if (access(online.c_str(), R_OK) == 0) {
            paths.push_back(online);
        }
    }
    return paths;
}

// Same rule as BatteryMonitor: a charger is online when its online node parses to non-zero.
bool anyChargerOnline(const std::vector<std::string>& paths) {
    for (const auto& path : paths) {
        std::string buf;
        int value = 0;
        if (android::base::ReadFileToString(path, &buf) &&
            android::base::ParseInt(android::base::Trim(buf), &value) && value != 0) {
            return true;
        }
    }
    return false;
}

class ShengHealth final : public Health {
  public:
    ShengHealth(std::string_view instance_name, std::unique_ptr<struct healthd_config>&& config)
        : Health(instance_name, std::move(config)),
          chargerOnlinePaths_(findChargerOnlinePaths()) {}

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

    ndk::ScopedAStatus getChargeStatus(BatteryStatus* out) override {
        auto status = Health::getChargeStatus(out);
        if (!status.isOk() || out == nullptr) {
            return status;
        }

        // Read only the charger online nodes. getHealthInfo() rescans every
        // supply over PMIC GLINK (~18 ms per current_now query), and the state
        // cached by the last update is stale between a plug and its uevent.
        const bool connected = anyChargerOnline(chargerOnlinePaths_);
        const auto normalized = sheng::health::normalizeBatteryStatus(
            static_cast<BatteryStatusCode>(*out), connected);
        lastNormalizedStatus_.store(static_cast<int32_t>(normalized), std::memory_order_relaxed);
        *out = static_cast<BatteryStatus>(normalized);
        return status;
    }

    ndk::ScopedAStatus getCurrentNowMicroamps(int32_t* out) override {
        auto status = Health::getCurrentNowMicroamps(out);
        if (!status.isOk() || out == nullptr) {
            return status;
        }

        BatteryStatus curStatus =
            static_cast<BatteryStatus>(lastNormalizedStatus_.load(std::memory_order_relaxed));
        if (!getChargeStatus(&curStatus).isOk()) {
            curStatus =
                static_cast<BatteryStatus>(lastNormalizedStatus_.load(std::memory_order_relaxed));
        }
        *out = sheng::health::normalizeCurrentMicroamps(
            *out, static_cast<BatteryStatusCode>(curStatus));
        return status;
    }

    ndk::ScopedAStatus getCurrentAverageMicroamps(int32_t* out) override {
        auto status = Health::getCurrentAverageMicroamps(out);
        if (!status.isOk() || out == nullptr) {
            return status;
        }

        BatteryStatus curStatus =
            static_cast<BatteryStatus>(lastNormalizedStatus_.load(std::memory_order_relaxed));
        if (!getChargeStatus(&curStatus).isOk()) {
            curStatus =
                static_cast<BatteryStatus>(lastNormalizedStatus_.load(std::memory_order_relaxed));
        }
        *out = sheng::health::normalizeCurrentMicroamps(
            *out, static_cast<BatteryStatusCode>(curStatus));
        return status;
    }

    ndk::ScopedAStatus setChargingPolicy(BatteryChargingPolicy policy) override {
        ChargeController::Policy wanted;
        switch (policy) {
            case BatteryChargingPolicy::DEFAULT:
            case BatteryChargingPolicy::FORCE_FULL_CHARGE:
                wanted = ChargeController::Policy::kDefault;
                break;
            case BatteryChargingPolicy::LONG_LIFE:
                wanted = ChargeController::Policy::kLongLife;
                break;
            default:
                // ADAPTIVE needs a prediction of the unplug time, which the firmware does not have.
                return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        if (!charge_.setPolicy(wanted)) {
            return ndk::ScopedAStatus::fromStatus(STATUS_INVALID_OPERATION);
        }
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getChargingPolicy(BatteryChargingPolicy* out) override {
        *out = charge_.policy() == ChargeController::Policy::kLongLife
                       ? BatteryChargingPolicy::LONG_LIFE
                       : BatteryChargingPolicy::DEFAULT;
        return ndk::ScopedAStatus::ok();
    }

    // Not for charger mode: /data is not mounted there, and the firmware keeps the hold.
    void startChargeController() { charge_.start(); }

  protected:
    void UpdateHealthInfo(HealthInfo* health_info) override {
        if (health_info == nullptr) {
            return;
        }
        // Order matters: normalize status first so current sign matches VTS.
        const bool connected = isPowerConnected(*health_info);
        // A charger supply that registers after start-up (or goes away) makes
        // the list disagree with the full scan: find the chargers again.
        if (anyChargerOnline(chargerOnlinePaths_) != connected) {
            chargerOnlinePaths_ = findChargerOnlinePaths();
        }

        const auto normalizedStatus = sheng::health::normalizeBatteryStatus(
            static_cast<BatteryStatusCode>(health_info->batteryStatus), connected);
        lastNormalizedStatus_.store(static_cast<int32_t>(normalizedStatus),
                                    std::memory_order_relaxed);
        health_info->batteryStatus = static_cast<BatteryStatus>(normalizedStatus);

        health_info->batteryCurrentMicroamps = sheng::health::normalizeCurrentMicroamps(
            health_info->batteryCurrentMicroamps, normalizedStatus);
        health_info->batteryCurrentAverageMicroamps = sheng::health::normalizeCurrentMicroamps(
            health_info->batteryCurrentAverageMicroamps, normalizedStatus);

        const int32_t effectiveFull = sheng::health::effectiveFullChargeUah(
            health_info->batteryFullChargeUah,
            health_info->batteryFullChargeDesignCapacityUah);
        lastFullChargeUah_.store(effectiveFull, std::memory_order_relaxed);
        lastCapacityPct_.store(health_info->batteryLevel, std::memory_order_relaxed);

        health_info->batteryChargeCounterUah = sheng::health::normalizeChargeCounterUah(
            health_info->batteryChargeCounterUah, effectiveFull, health_info->batteryLevel);

        // The framework reads these two fields, not getChargingPolicy(), to show the hold.
        const bool longLife = charge_.policy() == ChargeController::Policy::kLongLife;
        health_info->chargingPolicy =
            longLife ? BatteryChargingPolicy::LONG_LIFE : BatteryChargingPolicy::DEFAULT;
        health_info->chargingState = longLife && connected ? BatteryChargingState::LONG_LIFE
                                                           : BatteryChargingState::NORMAL;
    }

  private:
    std::atomic<int32_t> lastFullChargeUah_{0};
    std::atomic<int32_t> lastCapacityPct_{0};
    std::atomic<int32_t> lastNormalizedStatus_{static_cast<int32_t>(BatteryStatus::UNKNOWN)};
    // Touched only on the health loop thread: binder calls are polled by that loop.
    std::vector<std::string> chargerOnlinePaths_;
    ChargeController charge_;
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
        binder->startChargeController();
    }

    auto hal_health_loop = std::make_shared<HalHealthLoop>(binder, binder);
    return hal_health_loop->StartLoop();
}
