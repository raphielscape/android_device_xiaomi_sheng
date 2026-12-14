// SPDX-License-Identifier: Apache-2.0

#include "ThermalGovernor.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <poll.h>
#include <sstream>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>

namespace sheng::thermal {

namespace {

bool readTrimmed(const std::string& path, std::string& out) {
    std::ifstream in(path);
    if (!in.is_open() || !std::getline(in, out)) {
        return false;
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) {
        out.pop_back();
    }
    return !out.empty();
}

bool readInt64(const std::string& path, int64_t& out) {
    std::string line;
    if (!readTrimmed(path, line)) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    long long v = std::strtoll(line.c_str(), &end, 10);
    if (errno != 0 || end == line.c_str() || *end != '\0') {
        return false;
    }
    out = static_cast<int64_t>(v);
    return true;
}

bool writeInt64(const std::string& path, int64_t value) {
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    out << value;
    out.flush();
    return out.good();
}

int findZone(const std::unordered_map<std::string, int>& zones, const char* name) {
    auto it = zones.find(name);
    return (it != zones.end()) ? it->second : -1;
}

// The highest battery cooling level the charger accepts. qti_battery_charger reports max_state 16
// (num_thermal_levels) but rejects levels >= 16 with -EINVAL, so a write of 16 changes nothing.
// Stock thermal profiles use at most level 15.
constexpr int64_t kBatteryMaxLevel = 15;

const std::vector<StepRule>& batteryStepRules() {
    static const std::vector<StepRule> kRules = {
        {33000, 31000, 3},
        {34000, 33000, 7},
        {37000, 35000, 8},
        {38500, 37000, 9},
        {39000, 38500, 10},
        {41000, 40000, 11},
        {42000, 41000, 13},
        {43000, 42000, 14},
        {45000, 43500, 15},
        {46500, 45000, kBatteryMaxLevel},
    };
    return kRules;
}

const std::vector<StepRule>& cpu0FreqRules() {
    static const std::vector<StepRule> kRules = {
        {48000, 45000, 1017600},
    };
    return kRules;
}

const std::vector<StepRule>& cpu3FreqRules() {
    static const std::vector<StepRule> kRules = {
        {39000, 37000, 2188800},
        {40500, 39000, 1651200},
        {43000, 41000, 1536000},
        {44000, 43000, 1401600},
        {45000, 44000, 1286400},
        {46000, 45000, 1171200},
        {47000, 46000, 844800},
        {48000, 47000, 614400},
    };
    return kRules;
}

const std::vector<StepRule>& cpu7FreqRules() {
    static const std::vector<StepRule> kRules = {
        {39000, 37000, 2092800},
        {40500, 39000, 1593600},
        {43000, 41000, 1478400},
        {44000, 43000, 1363200},
        {45000, 44000, 1248000},
        {46000, 45000, 1132800},
        {47000, 46000, 998400},
        {48000, 47000, 729600},
    };
    return kRules;
}

const std::vector<StepRule>& gpuStepRules() {
    static const std::vector<StepRule> kRules = {
        {39000, 37000, 1},
        {42000, 40000, 2},
        {45000, 42500, 4},
        {49000, 46000, 6},
    };
    return kRules;
}

const std::vector<StepRule>& displayFpsRules() {
    static const std::vector<StepRule> kRules = {
        {49000, 47000, 3},  // 120 Hz cap at CRITICAL
        {53000, 51000, 8},  // 60 Hz cap at EMERGENCY
    };
    return kRules;
}

const std::vector<StepRule>& backlightRules() {
    static const std::vector<StepRule> kRules = {
        {51000, 49000, 160},
    };
    return kRules;
}

const std::vector<StepRule>& wifiRules() {
    static const std::vector<StepRule> kRules = {
        {42000, 40000, 1},
        {44000, 42000, 2},
        {46000, 44000, 3},
    };
    return kRules;
}

const std::vector<StepRule>& tempStateSkinRules() {
    static const std::vector<StepRule> kRules = {
        {45000, 43000, 110100000},
        {48000, 46000, 110100004},
        {51000, 49000, 112300001},
        {53000, 51000, 112520001},
    };
    return kRules;
}

const std::vector<StepRule>& tempStateFlashRules() {
    static const std::vector<StepRule> kRules = {
        {65000, 60000, 110100004},
    };
    return kRules;
}

// Battery Modes writes this value to thermal_message/sconfig. The stock thermal-map-gl.conf
// maps it to thermal-gl-mgame.conf. These tables are tuned from that profile and proven in
// sheng-thermal-mgame.lean:
//  - Below 48 C each limit is never more severe than normal or than stock mgame.
//  - From 48 C up each limit equals normal. The HAL has no CCC hotplug (50 C) or boost_limit
//    (48 C) control, so the CPU clamps carry that protection.
// CPU0, display-fps, backlight, temp_state and charging use the normal rules in both modes.
constexpr int64_t kMgameSconfig = 19;

// While an overheat ceiling is active the charge current is capped at this value.
constexpr int64_t kCeilingChargeUa = 500000;

const std::vector<StepRule>& mgameCpu3Rules() {
    static const std::vector<StepRule> kRules = {
        {46000, 45000, 1171200},
        {47000, 46000, 844800},
        {48000, 47000, 614400},
    };
    return kRules;
}

const std::vector<StepRule>& mgameCpu7Rules() {
    static const std::vector<StepRule> kRules = {
        {46000, 45000, 1132800},
        {47000, 46000, 998400},
        {48000, 47000, 729600},
    };
    return kRules;
}

const std::vector<StepRule>& mgameGpuRules() {
    static const std::vector<StepRule> kRules = {
        {46000, 44000, 2},
        {48000, 46000, 4},
        {49000, 46000, 6},
    };
    return kRules;
}

const std::vector<StepRule>& mgameWifiRules() {
    static const std::vector<StepRule> kRules = {
        {48000, 46000, 3},
    };
    return kRules;
}

}  // namespace

ThermalGovernor::ThermalGovernor(std::string sysfsRoot, std::string cpufreqRoot,
                                 std::string batteryCapPath)
    : sysfsRoot_(std::move(sysfsRoot)),
      cpufreqRoot_(std::move(cpufreqRoot)),
      batteryCapPath_(std::move(batteryCapPath)) {
    const size_t slash = batteryCapPath_.rfind('/');
    chargeCurrentPath_ = (slash == std::string::npos ? std::string()
                                                     : batteryCapPath_.substr(0, slash + 1)) +
                         "constant_charge_current";
}

ThermalGovernor::~ThermalGovernor() {
    stop();
}

void ThermalGovernor::resolveCdev(const std::unordered_map<std::string, int>& cdevByType,
                                  const char* primary, const char* fallback,
                                  CdevHandle& out) const {
    out = CdevHandle{};
    auto it = cdevByType.find(primary);
    if (it == cdevByType.end() && fallback != nullptr) {
        it = cdevByType.find(fallback);
    }
    if (it == cdevByType.end()) {
        return;
    }
    out.cdevn = it->second;
    int64_t maxSt = 0;
    if (readInt64(sysfsRoot_ + "/cooling_device" + std::to_string(out.cdevn) + "/max_state",
                  maxSt) &&
        maxSt > 0) {
        out.maxState = maxSt;
    }
}

std::vector<int64_t> ThermalGovernor::readAvailableFreqs(const char* policyName) const {
    std::vector<int64_t> freqs;
    std::string line;
    if (!readTrimmed(cpufreqRoot_ + "/" + policyName + "/scaling_available_frequencies", line)) {
        return freqs;
    }
    std::istringstream iss(line);
    int64_t f = 0;
    while (iss >> f) {
        if (f > 0) {
            freqs.push_back(f);
        }
    }
    std::sort(freqs.begin(), freqs.end());
    freqs.erase(std::unique(freqs.begin(), freqs.end()), freqs.end());
    return freqs;
}

void ThermalGovernor::init(const std::unordered_map<std::string, int>& zoneByType,
                           const std::unordered_map<std::string, int>& cdevByType) {
    tzQuiet_ = findZone(zoneByType, "quiet_therm");
    tzBattery_ = findZone(zoneByType, "battery");
    tzCharger0_ = findZone(zoneByType, "charger_therm0");
    tzWifi_ = findZone(zoneByType, "wifi_therm");
    tzCpu_ = findZone(zoneByType, "cpu_therm");
    tzConn_ = findZone(zoneByType, "conn_therm");
    tzFlash_ = findZone(zoneByType, "flash_therm");

    resolveCdev(cdevByType, "battery", nullptr, cdevBattery_);
    resolveCdev(cdevByType, "cpu0", "cpufreq-cpu0", cdevCpu0_);
    resolveCdev(cdevByType, "cpu3", "cpufreq-cpu3", cdevCpu3_);
    resolveCdev(cdevByType, "cpu7", "cpufreq-cpu7", cdevCpu7_);
    resolveCdev(cdevByType, "gpu", "kgsl", cdevGpu_);
    resolveCdev(cdevByType, "display-fps", nullptr, cdevDisplayFps_);

    freqs0_ = readAvailableFreqs("policy0");
    freqs3_ = readAvailableFreqs("policy3");
    freqs7_ = readAvailableFreqs("policy7");

    state_ = GovernorStepState{};
    lastMaxBrightness_ = -1;
    lastWifiLimit_ = -1;
    lastTempState_ = -1;
    lastBoardTemp_ = INT64_MIN;
}

bool ThermalGovernor::readZoneMc(int tzn, int64_t& outMc) const {
    if (tzn < 0) {
        return false;
    }
    return readInt64(sysfsRoot_ + "/thermal_zone" + std::to_string(tzn) + "/temp", outMc);
}

bool ThermalGovernor::computeVirtualSkinMc(int64_t& outSkinMc) const {
    int64_t quiet = 0;
    if (!readZoneMc(tzQuiet_, quiet)) {
        return false;
    }
    int64_t batt = 0;
    int64_t chg = 0;
    int64_t wifi = 0;
    int64_t cpu = 0;
    if (readZoneMc(tzBattery_, batt) && readZoneMc(tzCharger0_, chg) &&
        readZoneMc(tzWifi_, wifi) && readZoneMc(tzCpu_, cpu)) {
        const int64_t weighted =
            (373 * batt + 1000 * quiet + 66 * chg - 716 * wifi + 248 * cpu) / 1000 + 865;
        // Sanity-clamp against implausible thermistor drift
        outSkinMc = std::clamp<int64_t>(weighted, -40000, 125000);
        return true;
    }
    // An extra zone failed. Report a failed read instead of guessing: the caller
    // keeps the last cooling states (as the AOSP reference HAL does) and logs it.
    return false;
}

std::vector<std::string> ThermalGovernor::missingInputs() const {
    std::vector<std::string> missing;
    const std::pair<const char*, int> zones[] = {
        {"quiet_therm", tzQuiet_}, {"battery", tzBattery_}, {"charger_therm0", tzCharger0_},
        {"wifi_therm", tzWifi_},   {"cpu_therm", tzCpu_},   {"conn_therm", tzConn_}};
    for (const auto& z : zones) {
        if (z.second < 0) missing.push_back(std::string("zone ") + z.first);
    }
    const std::pair<const char*, const CdevHandle*> cdevs[] = {
        {"battery", &cdevBattery_}, {"cpu0", &cdevCpu0_}, {"cpu3", &cdevCpu3_},
        {"cpu7", &cdevCpu7_},       {"gpu", &cdevGpu_},   {"display-fps", &cdevDisplayFps_}};
    for (const auto& c : cdevs) {
        if (c.second->cdevn < 0) missing.push_back(std::string("cooling device ") + c.first);
    }
    const std::pair<const char*, const CdevHandle*> cpuCdevs[] = {
        {"cpu0", &cdevCpu0_}, {"cpu3", &cdevCpu3_}, {"cpu7", &cdevCpu7_}};
    for (const auto& c : cpuCdevs) {
        if (c.second->cdevn >= 0 && c.second->maxState <= 0) {
            missing.push_back(std::string("max_state of ") + c.first);
        }
    }
    const std::pair<const char*, const std::vector<int64_t>*> tables[] = {
        {"policy0", &freqs0_}, {"policy3", &freqs3_}, {"policy7", &freqs7_}};
    for (const auto& t : tables) {
        if (t.second->empty()) missing.push_back(std::string("OPP table ") + t.first);
    }
    return missing;
}

std::vector<std::string> ThermalGovernor::degradedInputs() const {
    std::vector<std::string> degraded;
    const std::pair<const char*, const CdevHandle*> cdevs[] = {
        {"battery", &cdevBattery_}, {"gpu", &cdevGpu_}, {"display-fps", &cdevDisplayFps_}};
    for (const auto& c : cdevs) {
        if (c.second->cdevn >= 0 && c.second->maxState <= 0) {
            degraded.push_back(std::string("max_state of ") + c.first);
        }
    }
    return degraded;
}

size_t ThermalGovernor::evalSteps(const std::vector<StepRule>& rules, size_t prevLevel,
                                  int64_t value) {
    for (size_t i = rules.size(); i > 0; --i) {
        const size_t lvl = i;
        const StepRule& r = rules[i - 1];
        const int64_t bound = (lvl <= prevLevel) ? r.clrMc : r.trigMc;
        if (value >= bound) {
            return lvl;
        }
    }
    return 0;
}

int64_t ThermalGovernor::freqKhzToCdevState(const std::vector<int64_t>& freqsAsc, int64_t maxState,
                                            int64_t targetKhz) {
    if (freqsAsc.empty() || maxState <= 0) {
        return 0;
    }
    // Find highest available frequency <= targetKhz (fallback to index 0).
    size_t idx = 0;
    for (size_t i = 0; i < freqsAsc.size(); ++i) {
        if (freqsAsc[i] <= targetKhz) {
            idx = i;
        } else {
            break;
        }
    }
    const int64_t state = maxState - static_cast<int64_t>(idx);
    return std::clamp<int64_t>(state, 0, maxState);
}

void ThermalGovernor::writeCdevIfChanged(CdevHandle& h, int64_t state) {
    if (h.cdevn < 0) {
        return;
    }
    const int64_t clamped = (h.maxState > 0) ? std::clamp<int64_t>(state, 0, h.maxState) : state;
    if (clamped == h.lastWritten) {
        return;
    }
    if (writeInt64(sysfsRoot_ + "/cooling_device" + std::to_string(h.cdevn) + "/cur_state",
                   clamped)) {
        h.lastWritten = clamped;
    }
}

void ThermalGovernor::writeMessageIfChanged(const char* node, int64_t& lastVal, int64_t value,
                                            bool always) {
    if (!always && value == lastVal) {
        return;
    }
    if (writeInt64(sysfsRoot_ + "/thermal_message/" + node, value)) {
        lastVal = value;
    }
}

GovernorOutputs ThermalGovernor::stepOnce() {
    GovernorOutputs out;
    int64_t skinMc = 0;
    if (!computeVirtualSkinMc(skinMc)) {
        return out;
    }
    out.skinMc = skinMc;
    out.skinValid = true;

    // A missing or unreadable node, or any other value, selects the normal profile.
    // Charging protection, the overheat ceiling and the low-battery limits use the same rules
    // in both modes.
    int64_t sconfig = 0;
    out.performanceMode =
        readInt64(sysfsRoot_ + "/thermal_message/sconfig", sconfig) && sconfig == kMgameSconfig;
    const bool mgame = out.performanceMode;
    const auto& cpu0Rules = cpu0FreqRules();
    const auto& cpu3Rules = mgame ? mgameCpu3Rules() : cpu3FreqRules();
    const auto& cpu7Rules = mgame ? mgameCpu7Rules() : cpu7FreqRules();
    const auto& gpuRules = mgame ? mgameGpuRules() : gpuStepRules();
    const auto& wifiSteps = mgame ? mgameWifiRules() : wifiRules();
    const auto& tempStateRules = tempStateSkinRules();

    if (lastBoardTemp_ == INT64_MIN || std::abs(skinMc - lastBoardTemp_) >= 50) {
        writeMessageIfChanged("board_sensor_temp", lastBoardTemp_, skinMc, true);
    }

    int64_t usbMc = 0;
    int64_t battMc = 0;
    int64_t chg0Mc = 0;
    // Read every zone on each pass; a logical && would skip the later reads.
    const bool usbReadable = readZoneMc(tzConn_, usbMc);
    const bool battReadable = readZoneMc(tzBattery_, battMc);
    const bool chg0Readable = readZoneMc(tzCharger0_, chg0Mc);
    const bool inputsReadable = usbReadable && battReadable && chg0Readable;

    // 1. Battery charging throttling + USB/Battery/Charger overheat ceiling (2 C hysteresis).
    // An unreadable input stays 0 and may still miss a trigger, but it must not clear an
    // active ceiling: the clear needs all three zones read and below their clear thresholds.
    // Stock mgame has no battery cooling-device steps: the SIC controller below limits the
    // charge current instead. Keep the steps if the SIC node cannot be written.
    if (mgame && sicWriteOk_) {
        state_.batteryLevel = 0;
        out.batteryCdev = 0;
    } else {
        state_.batteryLevel = evalSteps(batteryStepRules(), state_.batteryLevel, skinMc);
        out.batteryCdev = (state_.batteryLevel > 0)
                              ? batteryStepRules()[state_.batteryLevel - 1].target
                              : 0;
    }
    if (usbMc >= 60000 || battMc >= 48000 || chg0Mc >= 58000) {
        state_.batteryCeilingActive = true;
    } else if (state_.batteryCeilingActive && inputsReadable &&
               usbMc < 58000 && battMc < 46000 && chg0Mc < 56000) {
        state_.batteryCeilingActive = false;
    }
    if (state_.batteryCeilingActive || skinMc >= 46500) {
        out.batteryCdev = (cdevBattery_.maxState > 0)
                              ? std::min(cdevBattery_.maxState, kBatteryMaxLevel)
                              : kBatteryMaxLevel;
    }
    writeCdevIfChanged(cdevBattery_, out.batteryCdev);

    // 1b. SIC charge-current controller (stock mi_thermald algorithm).
    {
        int64_t online = 0;
        int64_t screen = 1;
        int64_t chargerTemp = 0;
        int64_t current = 0;
        const bool usbOnline =
            readInt64(sysfsRoot_ + "/thermal_message/usb_online", online) && online != 0;
        (void)readInt64(sysfsRoot_ + "/thermal_message/screen_state", screen);
        (void)readInt64(sysfsRoot_ + "/thermal_message/charger_temp", chargerTemp);
        const bool haveCurrent = readInt64(chargeCurrentPath_, current);
        if (!haveCurrent) {
            current = (lastChargeUa_ > 0) ? lastChargeUa_ : SicController::kDefaultUa;
        }
        const int64_t request = SicController::applyCeiling(
            state_.batteryCeilingActive, kCeilingChargeUa,
            sic_.step(mgame ? SicProfile::Mgame : SicProfile::Normal, usbOnline,
                      SicController::offsetMc(chargerTemp, screen != 0), skinMc, current));
        out.chargeCurrentUa = request;
        if (haveCurrent && current == request) {
            sicWriteOk_ = true;
        } else {
            sicWriteOk_ = writeInt64(chargeCurrentPath_, request);
        }
        lastChargeUa_ = request;
    }

    // 2. Low-battery BCL check (SOC <= 5% triggers, >= 6% clears)
    int64_t soc = 100;
    if (readInt64(batteryCapPath_, soc)) {
        if (state_.lowBatteryActive) {
            if (soc >= 6) {
                state_.lowBatteryActive = false;
            }
        } else if (soc <= 5) {
            state_.lowBatteryActive = true;
        }
    }

    // 3. CPU0 / CPU3 / CPU7 frequency QoS cooling devices
    state_.cpu0Level = evalSteps(cpu0Rules, state_.cpu0Level, skinMc);
    if (state_.cpu0Level > 0) {
        out.cpu0Cdev = freqKhzToCdevState(freqs0_, cdevCpu0_.maxState,
                                          cpu0Rules[state_.cpu0Level - 1].target);
    }
    writeCdevIfChanged(cdevCpu0_, out.cpu0Cdev);

    state_.cpu3Level = evalSteps(cpu3Rules, state_.cpu3Level, skinMc);
    if (state_.cpu3Level > 0) {
        out.cpu3Cdev = freqKhzToCdevState(freqs3_, cdevCpu3_.maxState,
                                          cpu3Rules[state_.cpu3Level - 1].target);
    }
    if (state_.lowBatteryActive) {
        out.cpu3Cdev = std::max(out.cpu3Cdev,
                                freqKhzToCdevState(freqs3_, cdevCpu3_.maxState, 1286400));
    }
    writeCdevIfChanged(cdevCpu3_, out.cpu3Cdev);

    state_.cpu7Level = evalSteps(cpu7Rules, state_.cpu7Level, skinMc);
    if (state_.cpu7Level > 0) {
        out.cpu7Cdev = freqKhzToCdevState(freqs7_, cdevCpu7_.maxState,
                                          cpu7Rules[state_.cpu7Level - 1].target);
    }
    if (state_.lowBatteryActive) {
        out.cpu7Cdev = std::max(out.cpu7Cdev,
                                freqKhzToCdevState(freqs7_, cdevCpu7_.maxState, 1248000));
    }
    writeCdevIfChanged(cdevCpu7_, out.cpu7Cdev);

    // 4. GPU & display-fps thermal levels
    state_.gpuLevel = evalSteps(gpuRules, state_.gpuLevel, skinMc);
    out.gpuCdev = (state_.gpuLevel > 0) ? gpuRules[state_.gpuLevel - 1].target : 0;
    writeCdevIfChanged(cdevGpu_, out.gpuCdev);

    state_.displayFpsLevel = evalSteps(displayFpsRules(), state_.displayFpsLevel, skinMc);
    out.displayFpsCdev =
        (state_.displayFpsLevel > 0) ? displayFpsRules()[state_.displayFpsLevel - 1].target : 0;
    writeCdevIfChanged(cdevDisplayFps_, out.displayFpsCdev);

    // 5. Backlight, Wi-Fi, Camera flash/temp_state
    state_.backlightLevel = evalSteps(backlightRules(), state_.backlightLevel, skinMc);
    out.maxBrightness =
        (state_.backlightLevel > 0) ? backlightRules()[state_.backlightLevel - 1].target : 0;
    writeMessageIfChanged("thermal_max_brightness", lastMaxBrightness_, out.maxBrightness);

    state_.wifiLevel = evalSteps(wifiSteps, state_.wifiLevel, skinMc);
    out.wifiLimit = (state_.wifiLevel > 0) ? wifiSteps[state_.wifiLevel - 1].target : 0;
    writeMessageIfChanged("wifi_limit", lastWifiLimit_, out.wifiLimit);

    state_.tempStateSkinLevel =
        evalSteps(tempStateRules, state_.tempStateSkinLevel, skinMc);
    int64_t flashMc = 0;
    if (readZoneMc(tzFlash_, flashMc)) {
        state_.tempStateFlashLevel =
            evalSteps(tempStateFlashRules(), state_.tempStateFlashLevel, flashMc);
    }
    const int64_t skinTs =
        (state_.tempStateSkinLevel > 0)
            ? tempStateRules[state_.tempStateSkinLevel - 1].target
            : 0;
    const int64_t flashTs =
        (state_.tempStateFlashLevel > 0)
            ? tempStateFlashRules()[state_.tempStateFlashLevel - 1].target
            : 0;
    out.tempState = std::max(skinTs, flashTs);
    writeMessageIfChanged("temp_state", lastTempState_, out.tempState);

    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        lastOutputs_ = out;
    }
    return out;
}

GovernorOutputs ThermalGovernor::lastOutputs() const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return lastOutputs_;
}

bool ThermalGovernor::start(SkinUpdateCb onSkinUpdate, SkinHealthCb onSkinHealth) {
    if (worker_.joinable()) {
        return true;
    }
    onSkinUpdate_ = std::move(onSkinUpdate);
    onSkinHealth_ = std::move(onSkinHealth);
    stopping_.store(false);
    wakeFd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wakeFd_ < 0) {
        return false;
    }
    inotifyFd_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (inotifyFd_ >= 0) {
        const std::string screenPath = sysfsRoot_ + "/thermal_message/screen_state";
        const std::string usbPath = sysfsRoot_ + "/thermal_message/usb_online";
        const std::string modePath = sysfsRoot_ + "/thermal_message/sconfig";
        (void)inotify_add_watch(inotifyFd_, modePath.c_str(), IN_MODIFY | IN_CLOSE_WRITE);
        (void)inotify_add_watch(inotifyFd_, screenPath.c_str(), IN_MODIFY | IN_CLOSE_WRITE);
        (void)inotify_add_watch(inotifyFd_, usbPath.c_str(), IN_MODIFY | IN_CLOSE_WRITE);
    }
    worker_ = std::thread(&ThermalGovernor::runLoop, this);
    return true;
}

void ThermalGovernor::stop() {
    stopping_.store(true);
    if (wakeFd_ >= 0) {
        uint64_t one = 1;
        (void)write(wakeFd_, &one, sizeof(one));
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    if (inotifyFd_ >= 0) {
        close(inotifyFd_);
        inotifyFd_ = -1;
    }
    if (wakeFd_ >= 0) {
        close(wakeFd_);
        wakeFd_ = -1;
    }
}

void ThermalGovernor::runLoop() {
    bool skinHealthy = true;
    while (!stopping_.load()) {
        const GovernorOutputs out = stepOnce();
        if (out.skinValid != skinHealthy) {
            skinHealthy = out.skinValid;
            if (onSkinHealth_) onSkinHealth_(skinHealthy);
        }
        if (onSkinUpdate_ && out.skinValid) {
            onSkinUpdate_(out.skinMc);
        }

        int64_t screenOn = 1;
        int64_t usbOn = 0;
        (void)readInt64(sysfsRoot_ + "/thermal_message/screen_state", screenOn);
        (void)readInt64(sysfsRoot_ + "/thermal_message/usb_online", usbOn);

        const bool activeThrottling = out.batteryCdev > 0 || out.cpu0Cdev > 0 || out.cpu3Cdev > 0 ||
                                      out.cpu7Cdev > 0 || out.gpuCdev > 0 ||
                                      out.displayFpsCdev > 0 || out.maxBrightness > 0 ||
                                      out.wifiLimit > 0 || out.tempState > 0;
        // Retry quickly while the skin inputs are unreadable: the cooling states are held.
        const int timeoutMs =
            (!out.skinValid || screenOn != 0 || usbOn != 0 || activeThrottling) ? 2000 : 30000;

        pollfd pfds[2]{};
        nfds_t count = 0;
        pfds[count++] = {wakeFd_, POLLIN, 0};
        const int inotifyIdx = (inotifyFd_ >= 0) ? static_cast<int>(count) : -1;
        if (inotifyFd_ >= 0) {
            pfds[count++] = {inotifyFd_, POLLIN, 0};
        }
        const int rc = poll(pfds, count, timeoutMs);
        if (rc > 0 && (pfds[0].revents & POLLIN)) {
            break;
        }
        if (inotifyIdx >= 0 && rc > 0 && (pfds[inotifyIdx].revents & POLLIN)) {
            char drain[256];
            while (read(inotifyFd_, drain, sizeof(drain)) > 0) {
            }
        }
    }
}

}  // namespace sheng::thermal
