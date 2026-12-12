// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace sheng::thermal {

enum class SensorKind : int32_t {
    CPU = 0,
    GPU = 1,
    BATTERY = 2,
    SKIN = 3,
    USB_PORT = 4,
    BCL_CURRENT = 7,
    NPU = 9,
};

enum class CdevKind : int32_t {
    FAN = 0,
    BATTERY = 1,
    CPU = 2,
    GPU = 3,
    MODEM = 4,
    NPU = 5,
    COMPONENT = 6,
    DISPLAY = 9,
};

constexpr size_t kSeverityCount = 7;  // NONE..SHUTDOWN
constexpr float kUnknownThreshold = std::numeric_limits<float>::quiet_NaN();
constexpr float kDefaultHysteresisC = 2.0f;
constexpr float kDefaultOtherHysteresisC = 5.0f;
// ibat thresholds are 1 apart (9 and 10), so the hysteresis must stay below 1.
constexpr float kIbatHysteresisC = 0.5f;
constexpr int64_t kDisableTripTempMc = 125000;
constexpr int64_t kKernelTripHystMc = 1000;

struct SensorSpec {
    SensorKind kind;
    std::string zoneName;
    std::string label;
    std::array<float, kSeverityCount> hotThresholdsC;
    float hysteresisC;
    float scale;
    bool noTripSet;
};

struct SensorState {
    int tzn = -1;
    SensorKind kind = SensorKind::CPU;
    std::string zoneName;
    std::string label;
    float value = 0.0f;
    int32_t severity = 0;  // 0 = NONE .. 6 = SHUTDOWN
    std::array<float, kSeverityCount> hotThresholdsC{};
    std::array<float, kSeverityCount> coldThresholdsC{};
    float hysteresisC = kDefaultHysteresisC;
    float scale = 1000.0f;
    bool noTripSet = true;
};

struct CoolingDeviceState {
    int cdevn = -1;
    CdevKind kind = CdevKind::CPU;
    std::string name;
    int64_t value = 0;
};

struct DualTripTargets {
    int64_t trip0DownMc = kDisableTripTempMc;
    int64_t trip1UpMc = kDisableTripTempMc;
};

using SensorNotifyFn = std::function<void(const SensorState&)>;
using CdevNotifyFn = std::function<void(const CoolingDeviceState&)>;
using VirtualSkinFn = std::function<bool(int64_t& outMc)>;

class ThermalCore {
  public:
    explicit ThermalCore(std::string thermalSysfsRoot = "/sys/class/thermal");

    void setVirtualSkinProvider(VirtualSkinFn provider);
    bool init();
    void refreshSkinInitial();

    bool isInitialized() const;
    int skinZoneId() const;
    // Mark the HAL not initialized after init() succeeded but a dependent component
    // (the governor) could not be set up. Getters then fail with EX_ILLEGAL_STATE.
    void invalidate();
    const std::unordered_map<std::string, int>& discoveredZones() const;
    const std::unordered_map<std::string, int>& discoveredCdevs() const;
    bool hasSensorKind(SensorKind kind) const;
    bool hasCoolingKind(CdevKind kind) const;

    bool readTemperatures(std::vector<SensorState>& out, bool filterKind, SensorKind kind,
                          const SensorNotifyFn& onThrottle = nullptr);
    bool getThresholds(std::vector<SensorState>& out, bool filterKind, SensorKind kind) const;
    bool readCoolingDevices(std::vector<CoolingDeviceState>& out, bool filterKind,
                            CdevKind kind) const;

    void onTripEvent(int tzn, int tripId, const SensorNotifyFn& onThrottle);
    void onSampleEvent(int tzn, int tempMilli, const SensorNotifyFn& onThrottle);
    // Raw kernel sample (netlink). Ignored for the skin zone while a virtual skin
    // provider is set: the governor owns that value, and a raw sample would fight it.
    void onRawSampleEvent(int tzn, int tempMilli, const SensorNotifyFn& onThrottle);
    void onCdevEvent(int cdevn, int64_t state, const CdevNotifyFn& onCdev);

    static int32_t estimateSeverity(const SensorState& s, float value);
    static DualTripTargets computeDualTrips(const SensorState& s, int32_t severity);
    static const std::vector<SensorSpec>& defaultShengSpecs();

  private:
    bool readRawZoneTemp(int tzn, float scale, float& outValue) const;
    bool readZoneTemp(const SensorState& s, float& outValue) const;
    bool readCdevValue(int cdevn, int64_t& outValue) const;
    void armDualTrips(const SensorState& s) const;
    bool applyTempAndUpdateSeverity(SensorState& s, float newValue,
                                    const SensorNotifyFn& onThrottle) const;

    std::string sysfsRoot_;
    VirtualSkinFn virtualSkinFn_;
    mutable std::mutex mutex_;
    std::unordered_map<std::string, int> discoveredZones_;
    std::unordered_map<std::string, int> discoveredCdevs_;
    std::vector<SensorState> sensors_;
    std::unordered_map<int, size_t> tznToIndex_;
    int skinTzn_ = -1;
    std::vector<CoolingDeviceState> cdevs_;
    std::unordered_map<int, size_t> cdevToIndex_;
    bool initialized_ = false;
};

}  // namespace sheng::thermal
