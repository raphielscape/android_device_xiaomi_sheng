// SPDX-License-Identifier: Apache-2.0

#include "ThermalService.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <sstream>

namespace aidl::android::hardware::thermal::implementation {

namespace {

bool interfacesEqual(const std::shared_ptr<::ndk::ICInterface>& left,
                     const std::shared_ptr<::ndk::ICInterface>& right) {
    if (left == nullptr || right == nullptr || !left->isRemote() || !right->isRemote()) {
        return left == right;
    }
    return left->asBinder() == right->asBinder();
}

Temperature toAidlTemperature(const ::sheng::thermal::SensorState& s) {
    Temperature t;
    t.type = static_cast<TemperatureType>(static_cast<int32_t>(s.kind));
    t.name = s.label;
    t.value = s.value;
    t.throttlingStatus = static_cast<ThrottlingSeverity>(s.severity);
    return t;
}

TemperatureThreshold toAidlThreshold(const ::sheng::thermal::SensorState& s) {
    TemperatureThreshold t;
    t.type = static_cast<TemperatureType>(static_cast<int32_t>(s.kind));
    t.name = s.label;
    t.hotThrottlingThresholds.assign(s.hotThresholdsC.begin(), s.hotThresholdsC.end());
    t.coldThrottlingThresholds.assign(s.coldThresholdsC.begin(), s.coldThresholdsC.end());
    return t;
}

CoolingDevice toAidlCoolingDevice(const ::sheng::thermal::CoolingDeviceState& c) {
    CoolingDevice out;
    out.type = static_cast<CoolingType>(static_cast<int32_t>(c.kind));
    out.name = c.name;
    out.value = c.value;
    out.powerLimitMw = 0;
    out.powerMw = 0;
    out.timeWindowMs = 0;
    return out;
}

}  // namespace

ThermalService::ThermalService(std::string thermalSysfsRoot)
    : core_(thermalSysfsRoot),
      governor_(std::move(thermalSysfsRoot)),
      netlink_(
          [this](int tzn, int tripId) {
              core_.onTripEvent(tzn, tripId,
                                [this](const ::sheng::thermal::SensorState& s) {
                                    notifyThermal(s);
                                });
          },
          [this](int tzn, int tempMilli) {
              core_.onRawSampleEvent(tzn, tempMilli,
                                     [this](const ::sheng::thermal::SensorState& s) {
                                         notifyThermal(s);
                                     });
          },
          [this](int cdevn, int64_t state) {
              core_.onCdevEvent(cdevn, state,
                                [this](const ::sheng::thermal::CoolingDeviceState& c) {
                                    notifyCooling(c);
                                });
          }) {
    core_.setVirtualSkinProvider([this](int64_t& outMc) {
        return governor_.computeVirtualSkinMc(outMc);
    });
    if (!core_.init()) {
        LOG(ERROR) << "Failed to initialize sheng thermal sensors";
        return;
    }
    governor_.init(core_.discoveredZones(), core_.discoveredCdevs());
    // The AOSP reference HAL aborts when a configured sensor or cooling device is
    // missing. Do not crash-loop: report "not initialized" (EX_ILLEGAL_STATE) instead,
    // so a kernel or sysfs mismatch is loud and not a silent no-op.
    const std::vector<std::string> missing = governor_.missingInputs();
    if (!missing.empty()) {
        for (const std::string& m : missing) {
            LOG(ERROR) << "Thermal governor input missing: " << m;
        }
        LOG(ERROR) << "Thermal HAL not initialized: the governor cannot run";
        core_.invalidate();
        return;
    }
    for (const std::string& m : governor_.degradedInputs()) {
        LOG(WARNING) << "Thermal governor input degraded (cooling states are not clamped): " << m;
    }
    core_.refreshSkinInitial();
    (void)governor_.start([this](int64_t skinMc) {
        const int skinTzn = core_.skinZoneId();
        if (skinTzn >= 0) {
            core_.onSampleEvent(skinTzn, static_cast<int>(skinMc),
                                [this](const ::sheng::thermal::SensorState& s) {
                                    notifyThermal(s);
                                });
        }
    },
    [](bool ok) {
        if (ok) {
            LOG(INFO) << "Thermal governor skin inputs readable again";
        } else {
            LOG(ERROR) << "Thermal governor cannot read the skin inputs; holding cooling states";
        }
    });
    if (!netlink_.start()) {
        LOG(WARNING) << "Thermal netlink monitor unavailable; operating in query mode";
    }
}

ndk::ScopedAStatus ThermalService::getCoolingDevices(std::vector<CoolingDevice>* _aidl_return) {
    if (_aidl_return == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Null output vector");
    }
    std::vector<::sheng::thermal::CoolingDeviceState> raw;
    if (!core_.readCoolingDevices(raw, false, ::sheng::thermal::CdevKind::CPU)) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                                "Thermal HAL not initialized");
    }
    _aidl_return->clear();
    _aidl_return->reserve(raw.size());
    for (const auto& c : raw) {
        _aidl_return->push_back(toAidlCoolingDevice(c));
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::getCoolingDevicesWithType(
    CoolingType in_type, std::vector<CoolingDevice>* _aidl_return) {
    if (_aidl_return == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Null output vector");
    }
    if (!core_.isInitialized()) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                                "Thermal HAL not initialized");
    }
    std::vector<::sheng::thermal::CoolingDeviceState> raw;
    core_.readCoolingDevices(raw, true,
                             static_cast<::sheng::thermal::CdevKind>(static_cast<int32_t>(in_type)));
    _aidl_return->clear();
    _aidl_return->reserve(raw.size());
    for (const auto& c : raw) {
        _aidl_return->push_back(toAidlCoolingDevice(c));
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::getTemperatures(std::vector<Temperature>* _aidl_return) {
    if (_aidl_return == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Null output vector");
    }
    std::vector<::sheng::thermal::SensorState> raw;
    if (!core_.readTemperatures(raw, false, ::sheng::thermal::SensorKind::CPU,
                                [this](const ::sheng::thermal::SensorState& s) {
                                    notifyThermal(s);
                                })) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                                "Thermal HAL not initialized");
    }
    _aidl_return->clear();
    _aidl_return->reserve(raw.size());
    for (const auto& s : raw) {
        _aidl_return->push_back(toAidlTemperature(s));
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::getTemperaturesWithType(
    TemperatureType in_type, std::vector<Temperature>* _aidl_return) {
    if (_aidl_return == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Null output vector");
    }
    if (!core_.isInitialized()) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                                "Thermal HAL not initialized");
    }
    std::vector<::sheng::thermal::SensorState> raw;
    core_.readTemperatures(
        raw, true, static_cast<::sheng::thermal::SensorKind>(static_cast<int32_t>(in_type)),
        [this](const ::sheng::thermal::SensorState& s) { notifyThermal(s); });
    _aidl_return->clear();
    _aidl_return->reserve(raw.size());
    for (const auto& s : raw) {
        _aidl_return->push_back(toAidlTemperature(s));
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::getTemperatureThresholds(
    std::vector<TemperatureThreshold>* _aidl_return) {
    if (_aidl_return == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Null output vector");
    }
    std::vector<::sheng::thermal::SensorState> raw;
    if (!core_.getThresholds(raw, false, ::sheng::thermal::SensorKind::CPU)) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                                "Thermal HAL not initialized");
    }
    _aidl_return->clear();
    _aidl_return->reserve(raw.size());
    for (const auto& s : raw) {
        _aidl_return->push_back(toAidlThreshold(s));
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::getTemperatureThresholdsWithType(
    TemperatureType in_type, std::vector<TemperatureThreshold>* _aidl_return) {
    if (_aidl_return == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Null output vector");
    }
    if (!core_.isInitialized()) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_STATE,
                                                                "Thermal HAL not initialized");
    }
    std::vector<::sheng::thermal::SensorState> raw;
    core_.getThresholds(raw, true,
                        static_cast<::sheng::thermal::SensorKind>(static_cast<int32_t>(in_type)));
    _aidl_return->clear();
    _aidl_return->reserve(raw.size());
    for (const auto& s : raw) {
        _aidl_return->push_back(toAidlThreshold(s));
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::registerThermalChangedCallback(
    const std::shared_ptr<IThermalChangedCallback>& in_callback) {
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    std::lock_guard<std::mutex> lock(thermalCbMutex_);
    for (const auto& entry : thermalCallbacks_) {
        if (interfacesEqual(entry.callback, in_callback)) {
            return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                    "Callback already registered");
        }
    }
    thermalCallbacks_.push_back({in_callback, false, TemperatureType::UNKNOWN});
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::registerThermalChangedCallbackWithType(
    const std::shared_ptr<IThermalChangedCallback>& in_callback, TemperatureType in_type) {
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    if (in_type == TemperatureType::BCL_VOLTAGE || in_type == TemperatureType::BCL_CURRENT) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(
            EX_ILLEGAL_ARGUMENT, "BCL current and voltage notification not supported");
    }
    std::lock_guard<std::mutex> lock(thermalCbMutex_);
    for (const auto& entry : thermalCallbacks_) {
        if (interfacesEqual(entry.callback, in_callback)) {
            return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                    "Callback already registered");
        }
    }
    thermalCallbacks_.push_back({in_callback, true, in_type});
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::unregisterThermalChangedCallback(
    const std::shared_ptr<IThermalChangedCallback>& in_callback) {
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    std::lock_guard<std::mutex> lock(thermalCbMutex_);
    for (auto it = thermalCallbacks_.begin(); it != thermalCallbacks_.end(); ++it) {
        if (interfacesEqual(it->callback, in_callback)) {
            thermalCallbacks_.erase(it);
            return ndk::ScopedAStatus::ok();
        }
    }
    return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                            "Callback wasn't registered");
}

ndk::ScopedAStatus ThermalService::registerCoolingDeviceChangedCallbackWithType(
    const std::shared_ptr<ICoolingDeviceChangedCallback>& in_callback, CoolingType in_type) {
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    std::lock_guard<std::mutex> lock(cdevCbMutex_);
    for (const auto& entry : cdevCallbacks_) {
        if (interfacesEqual(entry.callback, in_callback)) {
            return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                    "Callback already registered");
        }
    }
    cdevCallbacks_.push_back({in_callback, true, in_type});
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ThermalService::unregisterCoolingDeviceChangedCallback(
    const std::shared_ptr<ICoolingDeviceChangedCallback>& in_callback) {
    if (in_callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCodeWithMessage(EX_ILLEGAL_ARGUMENT,
                                                                "Invalid nullptr callback");
    }
    std::lock_guard<std::mutex> lock(cdevCbMutex_);
    for (auto it = cdevCallbacks_.begin(); it != cdevCallbacks_.end(); ++it) {
        if (interfacesEqual(it->callback, in_callback)) {
            cdevCallbacks_.erase(it);
            return ndk::ScopedAStatus::ok();
        }
    }
    return ndk::ScopedAStatus::fromExceptionCodeWithMessage(
        EX_ILLEGAL_ARGUMENT, "CoolingDevice changed callback wasn't registered");
}

ndk::ScopedAStatus ThermalService::forecastSkinTemperature(int32_t in_forecastSeconds,
                                                           float* _aidl_return) {
    (void)in_forecastSeconds;
    (void)_aidl_return;
    return ndk::ScopedAStatus::fromExceptionCodeWithMessage(
        EX_UNSUPPORTED_OPERATION, "Skin temperature forecast uses framework regression");
}

ThermalService::~ThermalService() {
    // Threads call back into this object. Members declared after netlink_ (the
    // callback lists and their mutexes) are destroyed before it, so stop first.
    netlink_.stop();
    governor_.stop();
}

binder_status_t ThermalService::dump(int fd, const char** args, uint32_t numArgs) {
    (void)args;
    (void)numArgs;
    std::ostringstream oss;
    oss << "=== sheng ThermalHAL (AIDL V3) ===\n";
    oss << "initialized: " << (core_.isInitialized() ? "true" : "false") << "\n";

    std::vector<::sheng::thermal::SensorState> temps;
    if (core_.readTemperatures(temps, false, ::sheng::thermal::SensorKind::CPU)) {
        oss << "Sensors (" << temps.size() << "):\n";
        for (const auto& s : temps) {
            oss << "  " << s.label << " (" << s.zoneName << ", tz" << s.tzn << "): "
                << s.value << " sev=" << s.severity << "\n";
        }
    }

    for (const std::string& m : governor_.missingInputs()) {
        oss << "missing governor input: " << m << "\n";
    }
    for (const std::string& m : governor_.degradedInputs()) {
        oss << "degraded governor input: " << m << "\n";
    }
    const auto gov = governor_.lastOutputs();
    oss << "Governor:\n"
        << "  virtual_skin_mC=" << gov.skinMc
        << " battery_cdev=" << gov.batteryCdev
        << " cpu0_cdev=" << gov.cpu0Cdev
        << " cpu3_cdev=" << gov.cpu3Cdev
        << " cpu7_cdev=" << gov.cpu7Cdev
        << " gpu_cdev=" << gov.gpuCdev
        << " fps_cdev=" << gov.displayFpsCdev
        << " max_brightness=" << gov.maxBrightness
        << " wifi_limit=" << gov.wifiLimit
        << " temp_state=" << gov.tempState << "\n";

    std::vector<::sheng::thermal::CoolingDeviceState> cdevs;
    if (core_.readCoolingDevices(cdevs, false, ::sheng::thermal::CdevKind::CPU)) {
        oss << "CoolingDevices (" << cdevs.size() << "):\n";
        for (const auto& c : cdevs) {
            oss << "  cooling_device" << c.cdevn << " (" << c.name << "): " << c.value << "\n";
        }
    }

    const std::string text = oss.str();
    if (!::android::base::WriteStringToFd(text, fd)) {
        return STATUS_FAILED_TRANSACTION;
    }
    return STATUS_OK;
}

void ThermalService::notifyThermal(const ::sheng::thermal::SensorState& s) {
    const Temperature t = toAidlTemperature(s);
    std::vector<ThermalCallbackEntry> snapshot;
    {
        std::lock_guard<std::mutex> lock(thermalCbMutex_);
        snapshot = thermalCallbacks_;
    }
    std::vector<std::shared_ptr<IThermalChangedCallback>> dead;
    for (const auto& entry : snapshot) {
        if (!entry.filtered || entry.type == t.type) {
            auto status = entry.callback->notifyThrottling(t);
            if (!status.isOk()) {
                dead.push_back(entry.callback);
            }
        }
    }
    if (!dead.empty()) {
        std::lock_guard<std::mutex> lock(thermalCbMutex_);
        for (const auto& cb : dead) {
            for (auto it = thermalCallbacks_.begin(); it != thermalCallbacks_.end();) {
                if (interfacesEqual(it->callback, cb)) {
                    it = thermalCallbacks_.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }
}

void ThermalService::notifyCooling(const ::sheng::thermal::CoolingDeviceState& c) {
    const CoolingDevice out = toAidlCoolingDevice(c);
    std::vector<CoolingCallbackEntry> snapshot;
    {
        std::lock_guard<std::mutex> lock(cdevCbMutex_);
        snapshot = cdevCallbacks_;
    }
    std::vector<std::shared_ptr<ICoolingDeviceChangedCallback>> dead;
    for (const auto& entry : snapshot) {
        if (!entry.filtered || entry.type == out.type) {
            auto status = entry.callback->notifyCoolingDeviceChanged(out);
            if (!status.isOk()) {
                dead.push_back(entry.callback);
            }
        }
    }
    if (!dead.empty()) {
        std::lock_guard<std::mutex> lock(cdevCbMutex_);
        for (const auto& cb : dead) {
            for (auto it = cdevCallbacks_.begin(); it != cdevCallbacks_.end();) {
                if (interfacesEqual(it->callback, cb)) {
                    it = cdevCallbacks_.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }
}

}  // namespace aidl::android::hardware::thermal::implementation
