// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "ThermalSic.h"

namespace sheng::thermal {

struct StepRule {
    int64_t trigMc;
    int64_t clrMc;
    int64_t target;
};

struct GovernorStepState {
    size_t batteryLevel = 0;
    size_t cpu0Level = 0;
    size_t cpu3Level = 0;
    size_t cpu7Level = 0;
    size_t gpuLevel = 0;
    size_t displayFpsLevel = 0;
    size_t backlightLevel = 0;
    size_t wifiLevel = 0;
    size_t tempStateSkinLevel = 0;
    size_t tempStateFlashLevel = 0;
    bool lowBatteryActive = false;
    bool batteryCeilingActive = false;
};

struct GovernorOutputs {
    int64_t skinMc = 0;
    int64_t batteryCdev = 0;
    int64_t cpu0Cdev = 0;
    int64_t cpu3Cdev = 0;
    int64_t cpu7Cdev = 0;
    int64_t gpuCdev = 0;
    int64_t displayFpsCdev = 0;
    int64_t maxBrightness = 0;  // 0 = uncapped
    int64_t wifiLimit = 0;
    int64_t tempState = 0;
    int64_t chargeCurrentUa = 0;  // SIC request written to constant_charge_current, 0 = none
    bool performanceMode = false;  // thermal_message/sconfig selects the stock mgame profile
    bool skinValid = false;  // false when the skin inputs could not be read this step
};

class ThermalGovernor {
  public:
    using SkinUpdateCb = std::function<void(int64_t skinMc)>;

    ThermalGovernor(std::string sysfsRoot = "/sys/class/thermal",
                    std::string cpufreqRoot = "/sys/devices/system/cpu/cpufreq",
                    std::string batteryCapPath = "/sys/class/power_supply/battery/capacity");
    ~ThermalGovernor();

    ThermalGovernor(const ThermalGovernor&) = delete;
    ThermalGovernor& operator=(const ThermalGovernor&) = delete;

    void init(const std::unordered_map<std::string, int>& zoneByType,
              const std::unordered_map<std::string, int>& cdevByType);

    bool computeVirtualSkinMc(int64_t& outSkinMc) const;
    // Inputs that init() could not resolve and that the governor cannot work without:
    // thermal zones, cooling devices, OPP tables, and the CPU cooling devices'
    // max_state (needed to map a frequency to a state). The caller should treat a
    // non-empty list as an initialization failure, as the AOSP reference HAL does.
    std::vector<std::string> missingInputs() const;
    // Inputs whose absence only loosens clamping (max_state of battery, GPU, display-fps).
    std::vector<std::string> degradedInputs() const;
    GovernorOutputs stepOnce();
    GovernorOutputs lastOutputs() const;

    // onSkinReadFailure(false) fires when reading the skin inputs starts failing and
    // onSkinReadFailure(true) when it recovers. While it fails, cooling states hold.
    using SkinHealthCb = std::function<void(bool ok)>;
    bool start(SkinUpdateCb onSkinUpdate = nullptr, SkinHealthCb onSkinHealth = nullptr);
    void stop();

    static size_t evalSteps(const std::vector<StepRule>& rules, size_t prevLevel, int64_t value);
    static int64_t freqKhzToCdevState(const std::vector<int64_t>& freqsAsc, int64_t maxState,
                                      int64_t targetKhz);

  private:
    struct CdevHandle {
        int cdevn = -1;
        int64_t maxState = 0;
        int64_t lastWritten = -1;
    };

    void runLoop();
    bool readZoneMc(int tzn, int64_t& outMc) const;
    void resolveCdev(const std::unordered_map<std::string, int>& cdevByType, const char* primary,
                     const char* fallback, CdevHandle& out) const;
    std::vector<int64_t> readAvailableFreqs(const char* policyName) const;
    void writeCdevIfChanged(CdevHandle& h, int64_t state);
    void writeMessageIfChanged(const char* node, int64_t& lastVal, int64_t value, bool always = false);

    std::string sysfsRoot_;
    std::string cpufreqRoot_;
    std::string batteryCapPath_;
    std::string chargeCurrentPath_;

    // Thermal zone IDs (-1 if absent)
    int tzQuiet_ = -1;
    int tzBattery_ = -1;
    int tzCharger0_ = -1;
    int tzWifi_ = -1;
    int tzCpu_ = -1;
    int tzConn_ = -1;
    int tzFlash_ = -1;

    // Cooling devices
    CdevHandle cdevBattery_;
    CdevHandle cdevCpu0_;
    CdevHandle cdevCpu3_;
    CdevHandle cdevCpu7_;
    CdevHandle cdevGpu_;
    CdevHandle cdevDisplayFps_;

    // Dynamic OPP tables for policy0 / policy3 / policy7
    std::vector<int64_t> freqs0_;
    std::vector<int64_t> freqs3_;
    std::vector<int64_t> freqs7_;

    SicController sic_;
    bool sicWriteOk_ = false;
    int64_t lastChargeUa_ = 0;
    GovernorStepState state_;
    int64_t lastMaxBrightness_ = -1;
    int64_t lastWifiLimit_ = -1;
    int64_t lastTempState_ = -1;
    int64_t lastBoardTemp_ = INT64_MIN;

    int wakeFd_ = -1;
    int inotifyFd_ = -1;
    mutable std::mutex stateMutex_;
    GovernorOutputs lastOutputs_;
    std::atomic<bool> stopping_{false};
    std::thread worker_;
    SkinUpdateCb onSkinUpdate_;
    SkinHealthCb onSkinHealth_;
};

}  // namespace sheng::thermal
