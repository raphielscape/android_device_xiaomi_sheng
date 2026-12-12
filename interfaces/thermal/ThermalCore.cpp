// SPDX-License-Identifier: Apache-2.0

#include "ThermalCore.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <string_view>

namespace sheng::thermal {

namespace {

std::array<float, kSeverityCount> makeThresholds(float light, float moderate, float severe,
                                                 float critical, float emergency, float shutdown) {
    return {
        kUnknownThreshold,
        light,
        moderate,
        severe,
        critical,
        emergency,
        shutdown,
    };
}

bool readTrimmedLine(const std::string& path, std::string& out) {
    std::ifstream in(path);
    if (!in.is_open()) {
        return false;
    }
    if (!std::getline(in, out)) {
        return false;
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) {
        out.pop_back();
    }
    return true;
}

bool writeStringToFile(const std::string& path, const std::string& value) {
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    out << value;
    out.flush();
    return out.good();
}

bool parseInt64(const std::string& s, int64_t& out) {
    if (s.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    long long v = std::strtoll(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str() || *end != '\0') {
        return false;
    }
    out = static_cast<int64_t>(v);
    return true;
}

const std::unordered_map<std::string, CdevKind>& coolingTypeMap() {
    static const std::unordered_map<std::string, CdevKind> kMap = {
        {"cpufreq-cpu0", CdevKind::CPU},
        {"cpufreq-cpu3", CdevKind::CPU},
        {"cpufreq-cpu7", CdevKind::CPU},
        {"thermal-cpufreq-0", CdevKind::CPU},
        {"thermal-cpufreq-3", CdevKind::CPU},
        {"thermal-cpufreq-7", CdevKind::CPU},
        {"cpu0", CdevKind::CPU},
        {"cpu3", CdevKind::CPU},
        {"cpu7", CdevKind::CPU},
        {"qcom,apc1-cluster", CdevKind::CPU},
        {"pause-cpu1", CdevKind::CPU},
        {"pause-cpu2", CdevKind::CPU},
        {"pause-cpu3", CdevKind::CPU},
        {"pause-cpu4", CdevKind::CPU},
        {"pause-cpu5", CdevKind::CPU},
        {"pause-cpu6", CdevKind::CPU},
        {"pause-cpu7", CdevKind::CPU},
        {"thermal-pause-2", CdevKind::CPU},
        {"thermal-pause-4", CdevKind::CPU},
        {"thermal-pause-8", CdevKind::CPU},
        {"thermal-pause-10", CdevKind::CPU},
        {"thermal-pause-20", CdevKind::CPU},
        {"thermal-pause-38", CdevKind::CPU},
        {"thermal-pause-40", CdevKind::CPU},
        {"thermal-pause-80", CdevKind::CPU},
        {"thermal-pause-C0", CdevKind::CPU},
        {"thermal-pause-F8", CdevKind::CPU},
        {"cpu-hotplug1", CdevKind::CPU},
        {"cpu-hotplug2", CdevKind::CPU},
        {"cpu-hotplug3", CdevKind::CPU},
        {"cpu-hotplug4", CdevKind::CPU},
        {"cpu-hotplug5", CdevKind::CPU},
        {"cpu-hotplug6", CdevKind::CPU},
        {"cpu-hotplug7", CdevKind::CPU},
        {"gpu", CdevKind::GPU},
        {"kgsl", CdevKind::GPU},
        {"cdsp", CdevKind::NPU},
        {"cdsp_hw", CdevKind::NPU},
        {"battery", CdevKind::BATTERY},
        {"display-fps", CdevKind::DISPLAY},
        {"panel0-backlight", CdevKind::DISPLAY},
    };
    return kMap;
}

}  // namespace

const std::vector<SensorSpec>& ThermalCore::defaultShengSpecs() {
    static const auto kCpuThresh = makeThresholds(kUnknownThreshold, kUnknownThreshold, 95.0f,
                                                  kUnknownThreshold, kUnknownThreshold, 115.0f);
    static const auto kGpuThresh = makeThresholds(kUnknownThreshold, kUnknownThreshold, 95.0f,
                                                  kUnknownThreshold, kUnknownThreshold, 115.0f);
    static const auto kNpuThresh = makeThresholds(kUnknownThreshold, kUnknownThreshold, 100.0f,
                                                  kUnknownThreshold, kUnknownThreshold, 115.0f);
    static const auto kSkinThresh = makeThresholds(38.0f, 41.0f, 45.0f, 49.0f, 53.0f, 65.0f);
    static const auto kUsbThresh = makeThresholds(45.0f, 50.0f, 55.0f, 60.0f, 65.0f, 75.0f);
    static const auto kBatThresh = makeThresholds(42.0f, 45.0f, 48.0f, 52.0f, 55.0f, 58.0f);
    static const auto kIbatThresh = makeThresholds(kUnknownThreshold, kUnknownThreshold, 9.0f,
                                                   kUnknownThreshold, kUnknownThreshold, 10.0f);

    static const std::vector<SensorSpec> kSpecs = {
        {SensorKind::CPU, "cpu-0-0", "CPU0", kCpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::CPU, "cpu-0-1", "CPU1", kCpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::CPU, "cpu-0-2", "CPU2", kCpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::CPU, "cpu-1-0", "CPU3", kCpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::CPU, "cpu-1-2", "CPU4", kCpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::CPU, "cpu-1-4", "CPU5", kCpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::CPU, "cpu-1-6", "CPU6", kCpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::CPU, "cpu-1-9", "CPU7", kCpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},

        {SensorKind::GPU, "gpuss-0", "GPU0", kGpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::GPU, "gpuss-1", "GPU1", kGpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::GPU, "gpuss-2", "GPU2", kGpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::GPU, "gpuss-3", "GPU3", kGpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::GPU, "gpuss-4", "GPU4", kGpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::GPU, "gpuss-5", "GPU5", kGpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::GPU, "gpuss-6", "GPU6", kGpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::GPU, "gpuss-7", "GPU7", kGpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},

        {SensorKind::NPU, "nspss-0", "nsp0", kNpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::NPU, "nspss-1", "nsp1", kNpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::NPU, "nspss-2", "nsp2", kNpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},
        {SensorKind::NPU, "nspss-3", "nsp3", kNpuThresh, kDefaultOtherHysteresisC, 1000.0f, true},

        {SensorKind::SKIN, "quiet_therm", "skin", kSkinThresh, kDefaultHysteresisC, 1000.0f, false},
        {SensorKind::USB_PORT, "conn_therm", "usb_port", kUsbThresh, kDefaultHysteresisC, 1000.0f,
         false},
        {SensorKind::BATTERY, "battery", "battery", kBatThresh, kDefaultHysteresisC, 1000.0f,
         true},
        {SensorKind::BCL_CURRENT, "pm8550b-ibat-lvl0", "ibat", kIbatThresh, kIbatHysteresisC,
         1000.0f, true},
    };
    return kSpecs;
}

ThermalCore::ThermalCore(std::string thermalSysfsRoot)
    : sysfsRoot_(std::move(thermalSysfsRoot)) {}

void ThermalCore::setVirtualSkinProvider(VirtualSkinFn provider) {
    std::lock_guard<std::mutex> lock(mutex_);
    virtualSkinFn_ = std::move(provider);
}

bool ThermalCore::init() {
    std::lock_guard<std::mutex> lock(mutex_);
    sensors_.clear();
    tznToIndex_.clear();
    cdevs_.clear();
    cdevToIndex_.clear();
    discoveredZones_.clear();
    discoveredCdevs_.clear();
    skinTzn_ = -1;
    initialized_ = false;

    DIR* dir = opendir(sysfsRoot_.c_str());
    if (dir == nullptr) {
        return false;
    }

    std::unordered_map<std::string, int> zoneByType;
    std::unordered_map<std::string, int> allCdevByType;
    std::vector<CoolingDeviceState> foundCdevs;

    while (struct dirent* ent = readdir(dir)) {
        std::string_view name(ent->d_name);
        if (name.rfind("thermal_zone", 0) == 0) {
            int64_t tzn = -1;
            if (!parseInt64(std::string(name.substr(12)), tzn) || tzn < 0) {
                continue;
            }
            std::string type;
            if (readTrimmedLine(sysfsRoot_ + "/" + std::string(name) + "/type", type) &&
                !type.empty()) {
                zoneByType.emplace(type, static_cast<int>(tzn));
            }
        } else if (name.rfind("cooling_device", 0) == 0) {
            int64_t cdevn = -1;
            if (!parseInt64(std::string(name.substr(14)), cdevn) || cdevn < 0) {
                continue;
            }
            std::string type;
            if (!readTrimmedLine(sysfsRoot_ + "/" + std::string(name) + "/type", type)) {
                continue;
            }
            if (!type.empty()) {
                allCdevByType.emplace(type, static_cast<int>(cdevn));
            }
            auto it = coolingTypeMap().find(type);
            if (it == coolingTypeMap().end()) {
                continue;
            }
            int64_t val = 0;
            readCdevValue(static_cast<int>(cdevn), val);
            CoolingDeviceState cdev;
            cdev.cdevn = static_cast<int>(cdevn);
            cdev.kind = it->second;
            cdev.name = type;
            cdev.value = val;
            foundCdevs.push_back(std::move(cdev));
        }
    }
    closedir(dir);

    discoveredZones_ = zoneByType;
    discoveredCdevs_ = std::move(allCdevByType);

    std::sort(foundCdevs.begin(), foundCdevs.end(),
              [](const CoolingDeviceState& a, const CoolingDeviceState& b) {
                  return a.cdevn < b.cdevn;
              });
    for (size_t i = 0; i < foundCdevs.size(); ++i) {
        cdevToIndex_[foundCdevs[i].cdevn] = i;
    }
    cdevs_ = std::move(foundCdevs);

    for (const SensorSpec& spec : defaultShengSpecs()) {
        auto it = zoneByType.find(spec.zoneName);
        if (it == zoneByType.end()) {
            continue;
        }
        SensorState s;
        s.tzn = it->second;
        s.kind = spec.kind;
        s.zoneName = spec.zoneName;
        s.label = spec.label;
        s.hotThresholdsC = spec.hotThresholdsC;
        s.coldThresholdsC.fill(kUnknownThreshold);
        s.hysteresisC = spec.hysteresisC;
        s.scale = spec.scale;
        s.noTripSet = spec.noTripSet;

        float initialValue = 0.0f;
        if (readZoneTemp(s, initialValue)) {
            s.value = initialValue;
            s.severity = estimateSeverity(s, initialValue);
        }
        if (!s.noTripSet) {
            armDualTrips(s);
        }
        if (s.kind == SensorKind::SKIN) {
            skinTzn_ = s.tzn;
        }
        tznToIndex_[s.tzn] = sensors_.size();
        sensors_.push_back(std::move(s));
    }

    initialized_ = !sensors_.empty();
    return initialized_;
}

void ThermalCore::invalidate() {
    std::lock_guard<std::mutex> lock(mutex_);
    initialized_ = false;
}

int ThermalCore::skinZoneId() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return skinTzn_;
}

const std::unordered_map<std::string, int>& ThermalCore::discoveredZones() const {
    return discoveredZones_;
}

const std::unordered_map<std::string, int>& ThermalCore::discoveredCdevs() const {
    return discoveredCdevs_;
}

bool ThermalCore::isInitialized() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return initialized_;
}

bool ThermalCore::hasSensorKind(SensorKind kind) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) {
        return false;
    }
    for (const SensorState& s : sensors_) {
        if (s.kind == kind) {
            return true;
        }
    }
    return false;
}

bool ThermalCore::hasCoolingKind(CdevKind kind) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) {
        return false;
    }
    for (const CoolingDeviceState& c : cdevs_) {
        if (c.kind == kind) {
            return true;
        }
    }
    return false;
}

bool ThermalCore::readRawZoneTemp(int tzn, float scale, float& outValue) const {
    std::string line;
    const std::string path =
        sysfsRoot_ + "/thermal_zone" + std::to_string(tzn) + "/temp";
    if (!readTrimmedLine(path, line)) {
        return false;
    }
    int64_t raw = 0;
    if (!parseInt64(line, raw)) {
        return false;
    }
    outValue = static_cast<float>(raw) / scale;
    return true;
}

bool ThermalCore::readZoneTemp(const SensorState& s, float& outValue) const {
    if (s.kind == SensorKind::SKIN && virtualSkinFn_) {
        int64_t virtualMc = 0;
        // A failed virtual read is a failed read. Falling back to raw quiet_therm would
        // report a value that is off by the formula offset.
        if (!virtualSkinFn_(virtualMc)) {
            return false;
        }
        outValue = static_cast<float>(virtualMc) / s.scale;
        return true;
    }
    return readRawZoneTemp(s.tzn, s.scale, outValue);
}

void ThermalCore::refreshSkinInitial() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_ || skinTzn_ < 0) {
        return;
    }
    auto it = tznToIndex_.find(skinTzn_);
    if (it == tznToIndex_.end()) {
        return;
    }
    SensorState& s = sensors_[it->second];
    float val = 0.0f;
    if (readZoneTemp(s, val)) {
        s.value = val;
        s.severity = estimateSeverity(s, val);
    }
    if (!s.noTripSet) {
        armDualTrips(s);
    }
}

bool ThermalCore::readCdevValue(int cdevn, int64_t& outValue) const {
    std::string line;
    const std::string path =
        sysfsRoot_ + "/cooling_device" + std::to_string(cdevn) + "/cur_state";
    if (!readTrimmedLine(path, line)) {
        return false;
    }
    return parseInt64(line, outValue);
}

int32_t ThermalCore::estimateSeverity(const SensorState& s, float value) {
    for (int32_t idx = static_cast<int32_t>(kSeverityCount) - 1; idx >= 1; --idx) {
        float thresh = s.hotThresholdsC[static_cast<size_t>(idx)];
        if (std::isnan(thresh)) {
            continue;
        }
        float bound = (idx <= s.severity) ? (thresh - s.hysteresisC) : thresh;
        if (value >= bound) {
            return idx;
        }
    }
    return 0;
}

DualTripTargets ThermalCore::computeDualTrips(const SensorState& s, int32_t severity) {
    DualTripTargets targets;

    for (size_t idx = static_cast<size_t>(severity) + 1; idx < kSeverityCount; ++idx) {
        if (!std::isnan(s.hotThresholdsC[idx])) {
            targets.trip1UpMc = static_cast<int64_t>(std::llround(s.hotThresholdsC[idx] * s.scale));
            break;
        }
    }

    if (severity > 0 && static_cast<size_t>(severity) < kSeverityCount &&
        !std::isnan(s.hotThresholdsC[static_cast<size_t>(severity)])) {
        const float exitC = s.hotThresholdsC[static_cast<size_t>(severity)] - s.hysteresisC;
        targets.trip0DownMc =
            static_cast<int64_t>(std::llround(exitC * s.scale)) + kKernelTripHystMc;
    }

    return targets;
}

void ThermalCore::armDualTrips(const SensorState& s) const {
    DualTripTargets targets = computeDualTrips(s, s.severity);
    if (targets.trip0DownMc < kDisableTripTempMc) {
        // The kernel reports a falling crossing only for a trip that is already
        // reached (temp >= trip). Never arm the down trip above the current
        // temperature, or a fast drop leaves the severity stuck.
        targets.trip0DownMc = std::min<int64_t>(
            targets.trip0DownMc, static_cast<int64_t>(std::llround(s.value * s.scale)));
    }
    if (s.kind == SensorKind::SKIN && virtualSkinFn_) {
        float rawC = 0.0f;
        int64_t virtualMc = 0;
        if (readRawZoneTemp(s.tzn, s.scale, rawC) && virtualSkinFn_(virtualMc)) {
            const int64_t rawMc = static_cast<int64_t>(std::llround(rawC * s.scale));
            const int64_t offsetMc = rawMc - virtualMc;
            if (targets.trip1UpMc < kDisableTripTempMc) {
                int64_t adjUp = targets.trip1UpMc + offsetMc;
                if (adjUp <= rawMc) {
                    adjUp = rawMc + 500;
                }
                targets.trip1UpMc = std::clamp<int64_t>(adjUp, -40000, kDisableTripTempMc);
            }
            if (targets.trip0DownMc < kDisableTripTempMc) {
                int64_t adjDown = targets.trip0DownMc + offsetMc;
                if (adjDown - kKernelTripHystMc >= rawMc) {
                    adjDown = rawMc - 500;
                }
                targets.trip0DownMc = std::clamp<int64_t>(adjDown, -40000, kDisableTripTempMc);
            }
        }
    }
    const std::string base = sysfsRoot_ + "/thermal_zone" + std::to_string(s.tzn);
    (void)writeStringToFile(base + "/trip_point_0_temp", std::to_string(targets.trip0DownMc));
    (void)writeStringToFile(base + "/trip_point_1_temp", std::to_string(targets.trip1UpMc));
}

bool ThermalCore::applyTempAndUpdateSeverity(SensorState& s, float newValue,
                                             const SensorNotifyFn& onThrottle) const {
    s.value = newValue;
    const int32_t nextSev = estimateSeverity(s, newValue);
    if (nextSev == s.severity) {
        return false;
    }
    s.severity = nextSev;
    if (!s.noTripSet) {
        armDualTrips(s);
    }
    if (onThrottle) {
        onThrottle(s);
    }
    return true;
}

bool ThermalCore::readTemperatures(std::vector<SensorState>& out, bool filterKind, SensorKind kind,
                                   const SensorNotifyFn& onThrottle) {
    std::vector<SensorState> toNotify;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!initialized_) {
            return false;
        }
        out.clear();
        for (SensorState& s : sensors_) {
            if (filterKind && s.kind != kind) {
                continue;
            }
            float val = 0.0f;
            // An unreadable sensor is left out, as in the AOSP reference HAL. Returning
            // its stale or initial 0 C value would make a dead sensor look cold.
            if (!readZoneTemp(s, val)) {
                continue;
            }
            if (applyTempAndUpdateSeverity(s, val, nullptr) && onThrottle) {
                toNotify.push_back(s);
            }
            out.push_back(s);
        }
    }
    for (const SensorState& s : toNotify) {
        onThrottle(s);
    }
    return true;
}

bool ThermalCore::getThresholds(std::vector<SensorState>& out, bool filterKind,
                                SensorKind kind) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) {
        return false;
    }
    out.clear();
    for (const SensorState& s : sensors_) {
        if (!filterKind || s.kind == kind) {
            out.push_back(s);
        }
    }
    return true;
}

bool ThermalCore::readCoolingDevices(std::vector<CoolingDeviceState>& out, bool filterKind,
                                       CdevKind kind) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) {
        return false;
    }
    out.clear();
    for (const CoolingDeviceState& c : cdevs_) {
        if (filterKind && c.kind != kind) {
            continue;
        }
        CoolingDeviceState copy = c;
        int64_t val = 0;
        if (readCdevValue(c.cdevn, val)) {
            copy.value = val;
        }
        out.push_back(std::move(copy));
    }
    return true;
}

void ThermalCore::onTripEvent(int tzn, int tripId, const SensorNotifyFn& onThrottle) {
    if (tripId != 0 && tripId != 1) {
        return;
    }
    SensorState snapshot;
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = tznToIndex_.find(tzn);
        if (it == tznToIndex_.end()) {
            return;
        }
        SensorState& s = sensors_[it->second];
        float val = 0.0f;
        if (!readZoneTemp(s, val)) {
            return;
        }
        if (applyTempAndUpdateSeverity(s, val, nullptr)) {
            snapshot = s;
            notify = true;
        } else if (!s.noTripSet) {
            // Re-arm offset-compensated trips if raw zone crossed while virtual skin did not.
            armDualTrips(s);
        }
    }
    if (notify && onThrottle) {
        onThrottle(snapshot);
    }
}

void ThermalCore::onSampleEvent(int tzn, int tempMilli, const SensorNotifyFn& onThrottle) {
    SensorState snapshot;
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = tznToIndex_.find(tzn);
        if (it == tznToIndex_.end()) {
            return;
        }
        SensorState& s = sensors_[it->second];
        const float val = static_cast<float>(tempMilli) / s.scale;
        if (applyTempAndUpdateSeverity(s, val, nullptr)) {
            snapshot = s;
            notify = true;
        }
    }
    if (notify && onThrottle) {
        onThrottle(snapshot);
    }
}

void ThermalCore::onRawSampleEvent(int tzn, int tempMilli, const SensorNotifyFn& onThrottle) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = tznToIndex_.find(tzn);
        if (it == tznToIndex_.end()) {
            return;
        }
        if (sensors_[it->second].kind == SensorKind::SKIN && virtualSkinFn_) {
            return;
        }
    }
    onSampleEvent(tzn, tempMilli, onThrottle);
}

void ThermalCore::onCdevEvent(int cdevn, int64_t state, const CdevNotifyFn& onCdev) {
    if (state < 0) {
        return;
    }
    CoolingDeviceState snapshot;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = cdevToIndex_.find(cdevn);
        if (it == cdevToIndex_.end()) {
            return;
        }
        CoolingDeviceState& c = cdevs_[it->second];
        c.value = state;
        snapshot = c;
    }
    if (onCdev) {
        onCdev(snapshot);
    }
}

}  // namespace sheng::thermal
