// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ThermalCore.h"
#include "ThermalGovernor.h"
#include "ThermalNetlink.h"

#include <aidl/android/hardware/thermal/BnThermal.h>
#include <mutex>
#include <vector>

namespace aidl::android::hardware::thermal::implementation {

struct ThermalCallbackEntry {
    std::shared_ptr<IThermalChangedCallback> callback;
    bool filtered;
    TemperatureType type;
};

struct CoolingCallbackEntry {
    std::shared_ptr<ICoolingDeviceChangedCallback> callback;
    bool filtered;
    CoolingType type;
};

class ThermalService final : public BnThermal {
  public:
    explicit ThermalService(std::string thermalSysfsRoot = "/sys/class/thermal");
    ~ThermalService() override = default;

    ndk::ScopedAStatus getCoolingDevices(std::vector<CoolingDevice>* _aidl_return) override;
    ndk::ScopedAStatus getCoolingDevicesWithType(
        CoolingType in_type, std::vector<CoolingDevice>* _aidl_return) override;

    ndk::ScopedAStatus getTemperatures(std::vector<Temperature>* _aidl_return) override;
    ndk::ScopedAStatus getTemperaturesWithType(
        TemperatureType in_type, std::vector<Temperature>* _aidl_return) override;

    ndk::ScopedAStatus getTemperatureThresholds(
        std::vector<TemperatureThreshold>* _aidl_return) override;
    ndk::ScopedAStatus getTemperatureThresholdsWithType(
        TemperatureType in_type, std::vector<TemperatureThreshold>* _aidl_return) override;

    ndk::ScopedAStatus registerThermalChangedCallback(
        const std::shared_ptr<IThermalChangedCallback>& in_callback) override;
    ndk::ScopedAStatus registerThermalChangedCallbackWithType(
        const std::shared_ptr<IThermalChangedCallback>& in_callback,
        TemperatureType in_type) override;
    ndk::ScopedAStatus unregisterThermalChangedCallback(
        const std::shared_ptr<IThermalChangedCallback>& in_callback) override;

    ndk::ScopedAStatus registerCoolingDeviceChangedCallbackWithType(
        const std::shared_ptr<ICoolingDeviceChangedCallback>& in_callback,
        CoolingType in_type) override;
    ndk::ScopedAStatus unregisterCoolingDeviceChangedCallback(
        const std::shared_ptr<ICoolingDeviceChangedCallback>& in_callback) override;

    ndk::ScopedAStatus forecastSkinTemperature(int32_t in_forecastSeconds,
                                               float* _aidl_return) override;

    binder_status_t dump(int fd, const char** args, uint32_t numArgs) override;

  private:
    void notifyThermal(const ::sheng::thermal::SensorState& s);
    void notifyCooling(const ::sheng::thermal::CoolingDeviceState& c);

    ::sheng::thermal::ThermalCore core_;
    ::sheng::thermal::ThermalGovernor governor_;
    ::sheng::thermal::ThermalNetlink netlink_;

    std::mutex thermalCbMutex_;
    std::vector<ThermalCallbackEntry> thermalCallbacks_;

    std::mutex cdevCbMutex_;
    std::vector<CoolingCallbackEntry> cdevCallbacks_;
};

}  // namespace aidl::android::hardware::thermal::implementation
