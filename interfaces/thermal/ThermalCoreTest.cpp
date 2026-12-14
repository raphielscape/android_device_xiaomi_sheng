// SPDX-License-Identifier: Apache-2.0

#include "ThermalCore.h"
#include "ThermalGovernor.h"
#include "ThermalNetlink.h"
#include "ThermalSic.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/thermal.h>
#include <string>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using namespace sheng::thermal;

namespace {

void writeFile(const fs::path& p, const std::string& v) {
    std::ofstream out(p, std::ios::trunc);
    assert(out.is_open());
    out << v << "\n";
    out.flush();
    assert(out.good());
}

std::string readFile(const fs::path& p) {
    std::ifstream in(p);
    assert(in.is_open());
    std::string line;
    std::getline(in, line);
    return line;
}

void addZone(const fs::path& root, int tzn, const std::string& type, int tempMc,
             bool withTrips = true) {
    const fs::path z = root / ("thermal_zone" + std::to_string(tzn));
    fs::create_directories(z);
    writeFile(z / "type", type);
    writeFile(z / "temp", std::to_string(tempMc));
    if (withTrips) {
        writeFile(z / "trip_point_0_temp", "125000");
        writeFile(z / "trip_point_1_temp", "125000");
    }
}

void addCdev(const fs::path& root, int cdevn, const std::string& type, int curState) {
    const fs::path c = root / ("cooling_device" + std::to_string(cdevn));
    fs::create_directories(c);
    writeFile(c / "type", type);
    writeFile(c / "cur_state", std::to_string(curState));
}

fs::path setupShengMockSysfs(int skinTempMc) {
    const fs::path root =
        fs::temp_directory_path() / ("sheng-thermal-test-" + std::to_string(::getpid()));
    fs::remove_all(root);
    fs::create_directories(root);

    addZone(root, 5, "cpu-1-0", 42000);
    addZone(root, 7, "cpu-1-2", 42500);
    addZone(root, 9, "cpu-1-4", 43000);
    addZone(root, 11, "cpu-1-6", 44000);
    addZone(root, 14, "cpu-1-9", 58000);
    addZone(root, 17, "cpu-0-0", 41000);
    addZone(root, 18, "cpu-0-1", 41500);
    addZone(root, 19, "cpu-0-2", 42000);

    for (int i = 0; i < 4; ++i) {
        addZone(root, 20 + i, "nspss-" + std::to_string(i), 43000);
    }
    for (int i = 0; i < 8; ++i) {
        addZone(root, 33 + i, "gpuss-" + std::to_string(i), 40500);
    }
    addZone(root, 44, "pm8550b-ibat-lvl0", 937);
    addZone(root, 51, "quiet_therm", skinTempMc);
    addZone(root, 52, "flash_therm", 34800);
    addZone(root, 53, "cpu_therm", 38257);
    addZone(root, 55, "wifi_therm", 36470);
    addZone(root, 56, "charger_therm0", 37078);
    addZone(root, 57, "conn_therm", 34100);
    addZone(root, 67, "battery", 33600, false);

    const fs::path msg = root / "thermal_message";
    fs::create_directories(msg);
    writeFile(msg / "board_sensor_temp", "0");
    writeFile(msg / "thermal_max_brightness", "0");
    writeFile(msg / "wifi_limit", "0");
    writeFile(msg / "temp_state", "0");
    writeFile(msg / "screen_state", "1");
    writeFile(msg / "usb_online", "1");

    const fs::path cpufreq = root / "cpufreq";
    fs::create_directories(cpufreq / "policy0");
    fs::create_directories(cpufreq / "policy3");
    fs::create_directories(cpufreq / "policy7");
    writeFile(cpufreq / "policy0/scaling_available_frequencies",
              "307200 441600 556800 672000 787200 902400 1017600 1113600 1228800 1344000 1459200 "
              "1555200 1670400 1785600 1900800 2016000");
    writeFile(cpufreq / "policy3/scaling_available_frequencies",
              "499200 614400 729600 844800 940800 1056000 1171200 1286400 1401600 1536000 1651200 "
              "1785600 1920000 2054400 2188800 2323200 2457600 2592000 2707200");
    writeFile(cpufreq / "policy7/scaling_available_frequencies",
              "595200 729600 864000 998400 1132800 1248000 1363200 1478400 1593600 1708800 1843200 "
              "1977600 2092800 2227200 2342400 2476800 2592000 2726400 2841600 2956800");
    writeFile(root / "battery_capacity", "80");

    auto addCdevMax = [&](int cdevn, const std::string& type, int curState, int maxState) {
        addCdev(root, cdevn, type, curState);
        writeFile(root / ("cooling_device" + std::to_string(cdevn)) / "max_state",
                  std::to_string(maxState));
    };
    addCdevMax(39, "battery", 0, 16);
    addCdevMax(36, "gpu", 0, 7);
    addCdevMax(35, "kgsl", 0, 7);
    addCdevMax(33, "display-fps", 0, 16);
    addCdevMax(32, "cpu7", 0, 20);
    addCdevMax(31, "cpu3", 0, 19);
    addCdevMax(30, "cpu0", 0, 15);
    addCdevMax(2, "cpufreq-cpu7", 0, 20);
    addCdevMax(1, "cpufreq-cpu3", 0, 19);
    addCdevMax(0, "cpufreq-cpu0", 0, 15);

    return root;
}

std::vector<uint8_t> buildGenlMsg(uint8_t cmd, int attrType1, uint32_t val1, int attrType2,
                                  uint32_t val2) {
    struct Msg {
        nlmsghdr nlh;
        genlmsghdr genl;
        nlattr a1;
        uint32_t v1;
        nlattr a2;
        uint32_t v2;
    } msg{};
    msg.nlh.nlmsg_len = sizeof(msg);
    msg.nlh.nlmsg_type = 25;
    msg.nlh.nlmsg_seq = 1;
    msg.genl.cmd = cmd;
    msg.genl.version = THERMAL_GENL_VERSION;
    msg.a1.nla_len = NLA_HDRLEN + sizeof(uint32_t);
    msg.a1.nla_type = static_cast<uint16_t>(attrType1);
    msg.v1 = val1;
    msg.a2.nla_len = NLA_HDRLEN + sizeof(uint32_t);
    msg.a2.nla_type = static_cast<uint16_t>(attrType2);
    msg.v2 = val2;
    std::vector<uint8_t> out(sizeof(msg));
    std::memcpy(out.data(), &msg, sizeof(msg));
    return out;
}

void testBootInitAndThresholds() {
    // Boot at 46 C on quiet_therm (SEVERE = 45 C) -> must NOT lose initial severity.
    const fs::path root = setupShengMockSysfs(46000);
    ThermalCore core(root.string());
    assert(core.init());
    assert(core.hasSensorKind(SensorKind::SKIN));
    assert(core.hasSensorKind(SensorKind::USB_PORT));
    assert(core.hasSensorKind(SensorKind::CPU));
    assert(core.hasSensorKind(SensorKind::GPU));
    assert(core.hasSensorKind(SensorKind::NPU));
    assert(core.hasSensorKind(SensorKind::BATTERY));
    assert(core.hasSensorKind(SensorKind::BCL_CURRENT));

    std::vector<SensorState> skin;
    assert(core.getThresholds(skin, true, SensorKind::SKIN));
    assert(skin.size() == 1);
    assert(skin[0].label == "skin");
    assert(skin[0].severity == 3);  // SEVERE preserved at boot!
    for (size_t i = 2; i < kSeverityCount; ++i) {
        assert(!std::isnan(skin[0].hotThresholdsC[i]));
        assert(skin[0].hotThresholdsC[i] > skin[0].hotThresholdsC[i - 1]);
    }
    // Dual trips armed for SEVERE (45 C, hyst 2 C -> down 44000, up CRITICAL 49000)
    assert(readFile(root / "thermal_zone51/trip_point_0_temp") == "44000");
    assert(readFile(root / "thermal_zone51/trip_point_1_temp") == "49000");
    // step_wise CPU zone must NOT have its trips overwritten
    assert(readFile(root / "thermal_zone14/trip_point_1_temp") == "125000");

    // BATTERY thresholds must align with ThermalGovernor (48 C) & platform shutdown (58 C)
    std::vector<SensorState> bat;
    assert(core.getThresholds(bat, true, SensorKind::BATTERY) && bat.size() == 1);
    for (size_t i = 2; i < kSeverityCount; ++i) {
        assert(!std::isnan(bat[0].hotThresholdsC[i]));
        assert(bat[0].hotThresholdsC[i] > bat[0].hotThresholdsC[i - 1]);
    }
    assert(bat[0].hotThresholdsC[1] == 42.0f && bat[0].hotThresholdsC[3] == 48.0f &&
           bat[0].hotThresholdsC[6] == 58.0f && bat[0].hysteresisC == kDefaultHysteresisC);

    // Verify deterministic sorted cooling devices (0, 1, 2, 30, 31, 32, 33, 35, 36, 39)
    std::vector<CoolingDeviceState> cdevs;
    assert(core.readCoolingDevices(cdevs, false, CdevKind::CPU));
    assert(cdevs.size() == 10);
    for (size_t i = 1; i < cdevs.size(); ++i) {
        assert(cdevs[i].cdevn > cdevs[i - 1].cdevn);
    }

    fs::remove_all(root);
}

void testDualTripHysteresisAndNetlink() {
    const fs::path root = setupShengMockSysfs(36000);
    ThermalCore core(root.string());
    assert(core.init());

    std::vector<SensorState> events;
    auto onThrottle = [&](const SensorState& s) { events.push_back(s); };
    std::vector<CoolingDeviceState> cdevEvents;
    auto onCdev = [&](const CoolingDeviceState& c) { cdevEvents.push_back(c); };

    ThermalNetlink nl(
        [&](int tzn, int tripId) { core.onTripEvent(tzn, tripId, onThrottle); },
        [&](int tzn, int tempMilli) { core.onSampleEvent(tzn, tempMilli, onThrottle); },
        [&](int cdevn, int64_t st) { core.onCdevEvent(cdevn, st, onCdev); });

    // Initial state NONE: trip0 disabled (125000), trip1 = LIGHT (38000)
    assert(readFile(root / "thermal_zone51/trip_point_0_temp") == "125000");
    assert(readFile(root / "thermal_zone51/trip_point_1_temp") == "38000");

    // Cross LIGHT (38 C) via TRIP_UP netlink packet
    writeFile(root / "thermal_zone51/temp", "38200");
    auto up1 = buildGenlMsg(THERMAL_GENL_EVENT_TZ_TRIP_UP, THERMAL_GENL_ATTR_TZ_ID, 51,
                            THERMAL_GENL_ATTR_TZ_TRIP_ID, 1);
    nl.handleNetlinkMessage(up1.data(), up1.size());
    assert(events.size() == 1 && events.back().severity == 1);
    assert(readFile(root / "thermal_zone51/trip_point_0_temp") == "37000");  // 38 - 2 + 1
    assert(readFile(root / "thermal_zone51/trip_point_1_temp") == "41000");  // MODERATE

    // Jump to SEVERE (45.5 C) via sampling netlink packet
    auto samp = buildGenlMsg(THERMAL_GENL_SAMPLING_TEMP, THERMAL_GENL_ATTR_TZ_ID, 51,
                             THERMAL_GENL_ATTR_TZ_TEMP, 45500);
    nl.handleNetlinkMessage(samp.data(), samp.size());
    assert(events.size() == 2 && events.back().severity == 3);
    assert(readFile(root / "thermal_zone51/trip_point_0_temp") == "44000");
    assert(readFile(root / "thermal_zone51/trip_point_1_temp") == "49000");

    // Cool down to 42 C -> drops to MODERATE (not trapped in SEVERE!)
    writeFile(root / "thermal_zone51/temp", "42000");
    auto dn0 = buildGenlMsg(THERMAL_GENL_EVENT_TZ_TRIP_DOWN, THERMAL_GENL_ATTR_TZ_ID, 51,
                            THERMAL_GENL_ATTR_TZ_TRIP_ID, 0);
    nl.handleNetlinkMessage(dn0.data(), dn0.size());
    assert(events.size() == 3 && events.back().severity == 2);
    assert(readFile(root / "thermal_zone51/trip_point_0_temp") == "40000");  // 41 - 2 + 1
    assert(readFile(root / "thermal_zone51/trip_point_1_temp") == "45000");  // SEVERE

    // Cool down to 35 C -> drops all the way to NONE
    writeFile(root / "thermal_zone51/temp", "35000");
    nl.handleNetlinkMessage(dn0.data(), dn0.size());
    assert(events.size() == 4 && events.back().severity == 0);
    assert(readFile(root / "thermal_zone51/trip_point_0_temp") == "125000");
    assert(readFile(root / "thermal_zone51/trip_point_1_temp") == "38000");

    // USB_PORT (conn_therm, tz57) EMERGENCY at 65 C
    writeFile(root / "thermal_zone57/temp", "65500");
    auto usbUp = buildGenlMsg(THERMAL_GENL_EVENT_TZ_TRIP_UP, THERMAL_GENL_ATTR_TZ_ID, 57,
                              THERMAL_GENL_ATTR_TZ_TRIP_ID, 1);
    nl.handleNetlinkMessage(usbUp.data(), usbUp.size());
    assert(events.size() == 5 && events.back().kind == SensorKind::USB_PORT &&
           events.back().severity == 5);

    // Cooling device update
    auto cdMsg = buildGenlMsg(THERMAL_GENL_EVENT_CDEV_STATE_UPDATE, THERMAL_GENL_ATTR_CDEV_ID, 33,
                              THERMAL_GENL_ATTR_CDEV_CUR_STATE, 3);
    nl.handleNetlinkMessage(cdMsg.data(), cdMsg.size());
    assert(cdevEvents.size() == 1 && cdevEvents.back().name == "display-fps" &&
           cdevEvents.back().value == 3);

    // Stop without start() must be safe
    nl.stop();
    fs::remove_all(root);
}

void testThermalGovernor() {
    // Use exact live tablet thermistors: batt=33600, quiet=36046, chg=37078, wifi=36470, cpu=38257
    const fs::path root = setupShengMockSysfs(36046);
    ThermalCore core(root.string());
    ThermalGovernor gov(root.string(), (root / "cpufreq").string(),
                        (root / "battery_capacity").string());
    core.setVirtualSkinProvider([&](int64_t& outMc) { return gov.computeVirtualSkinMc(outMc); });
    assert(core.init());
    gov.init(core.discoveredZones(), core.discoveredCdevs());

    int64_t skinMc = 0;
    assert(gov.computeVirtualSkinMc(skinMc));
    assert(skinMc == 35266);  // Exact match to live board_sensor_temp formula

    // Idle/warm 35.3 C: only charging step 7 (34 C), CPU/GPU/Wi-Fi unthrottled (0)
    GovernorOutputs o1 = gov.stepOnce();
    assert(o1.skinMc == 35266);
    assert(o1.batteryCdev == 7);
    assert(o1.cpu0Cdev == 0 && o1.cpu3Cdev == 0 && o1.cpu7Cdev == 0 && o1.gpuCdev == 0);
    assert(readFile(root / "thermal_message/board_sensor_temp") == "35266");
    assert(readFile(root / "cooling_device39/cur_state") == "7");

    // Heat quiet_therm to 46.5 C -> skinMc ~ 45.7 C: CPU3/7, GPU=4, Wi-Fi=2, temp_state=110100000
    writeFile(root / "thermal_zone51/temp", "46500");
    GovernorOutputs o2 = gov.stepOnce();
    assert(o2.skinMc > 45000);
    assert(o2.batteryCdev == 15);
    assert(o2.cpu3Cdev > 0 && o2.cpu7Cdev > 0);
    assert(o2.gpuCdev == 4);
    assert(o2.wifiLimit == 2);
    assert(o2.tempState == 110100000);
    assert(readFile(root / "thermal_message/wifi_limit") == "2");
    assert(readFile(root / "thermal_message/temp_state") == "110100000");

    // USB overheat (conn_therm >= 60 C) forces the highest battery level the charger accepts
    // (15; the driver reports max_state 16 but rejects 16)
    writeFile(root / "thermal_zone57/temp", "60500");
    GovernorOutputs o3 = gov.stepOnce();
    assert(o3.batteryCdev == 15);
    assert(readFile(root / "cooling_device39/cur_state") == "15");
    writeFile(root / "thermal_zone57/temp", "34100");

    // Heat further to 52 C -> skin > 51 C: backlight capped (160), cpu0 capped, display-fps=3 (120 Hz)
    writeFile(root / "thermal_zone51/temp", "52000");
    GovernorOutputs o4 = gov.stepOnce();
    assert(o4.cpu0Cdev > 0 && o4.displayFpsCdev == 3 && o4.maxBrightness == 160 &&
           o4.tempState == 112300001);

    // Extreme heat 55 C -> skin > 53 C: display-fps=8 (60 Hz)
    writeFile(root / "thermal_zone51/temp", "55000");
    GovernorOutputs o4b = gov.stepOnce();
    assert(o4b.displayFpsCdev == 8 && o4b.tempState == 112520001);

    // Charger thermistor spike (charger_therm0 >= 58 C) forces battery level 15,
    // holds across the 2 C hysteresis band (57.5 C), and releases below 56 C.
    writeFile(root / "thermal_zone51/temp", "34000");
    writeFile(root / "thermal_zone56/temp", "58500");
    GovernorOutputs o4c = gov.stepOnce();
    assert(o4c.batteryCdev == 15);
    writeFile(root / "thermal_zone56/temp", "57500");
    GovernorOutputs o4d = gov.stepOnce();
    assert(o4d.batteryCdev == 15);
    writeFile(root / "thermal_zone56/temp", "37078");

    // Cool down to 28 C -> all cooling levels release cleanly to 0
    writeFile(root / "thermal_zone51/temp", "28000");
    GovernorOutputs o5 = gov.stepOnce();
    assert(o5.batteryCdev == 0 && o5.cpu0Cdev == 0 && o5.cpu3Cdev == 0 && o5.cpu7Cdev == 0 &&
           o5.gpuCdev == 0 && o5.displayFpsCdev == 0 && o5.maxBrightness == 0 &&
           o5.wifiLimit == 0 && o5.tempState == 0);

    // Offset-compensated dual-trip anti-storm: raw=38300 while virtual=37520 -> trip1 > raw (38800+)
    writeFile(root / "thermal_zone51/temp", "38300");
    core.refreshSkinInitial();
    core.onTripEvent(51, 1, [&](const SensorState&) {});
    assert(std::stoll(readFile(root / "thermal_zone51/trip_point_1_temp")) > 38300);

    // Low battery BCL (SOC <= 5%) caps CPU3 & CPU7, clears at >= 6%
    writeFile(root / "battery_capacity", "5");
    GovernorOutputs o6 = gov.stepOnce();
    assert(o6.cpu3Cdev > 0 && o6.cpu7Cdev > 0);
    writeFile(root / "battery_capacity", "6");
    GovernorOutputs o7 = gov.stepOnce();
    assert(o7.cpu3Cdev == 0 && o7.cpu7Cdev == 0);

    // Worker thread start/stop must exit cleanly without leak or hang
    int cbCount = 0;
    assert(gov.start([&](int64_t) { ++cbCount; }));
    usleep(30000);
    gov.stop();
    assert(cbCount >= 1);

    fs::remove_all(root);
}

// A governor on a mock sysfs tree; quiet_therm drives the virtual skin (skin = quiet - 780 mC
// with the default zones).
struct ModeRig {
    fs::path root;
    ThermalCore core;
    ThermalGovernor gov;
    explicit ModeRig(const char* sconfig)
        : root(setupShengMockSysfs(30000)),
          core(root.string()),
          gov(root.string(), (root / "cpufreq").string(), (root / "battery_capacity").string()) {
        if (sconfig) writeFile(root / "thermal_message/sconfig", sconfig);
        core.setVirtualSkinProvider([&](int64_t& outMc) { return gov.computeVirtualSkinMc(outMc); });
        assert(core.init());
        gov.init(core.discoveredZones(), core.discoveredCdevs());
    }
    ~ModeRig() { fs::remove_all(root); }
    GovernorOutputs at(int64_t skinMc) {
        writeFile(root / "thermal_zone51/temp", std::to_string(skinMc + 780));
        return gov.stepOnce();
    }
};

// The mock tree path depends only on the process, so the rigs must not overlap.
std::vector<GovernorOutputs> risingSweep(const char* sconfig) {
    ModeRig rig(sconfig);
    std::vector<GovernorOutputs> out;
    // 0.1 C steps. Rising from cold gives the same levels as a cold start.
    for (int64_t skin = 30000; skin <= 60000; skin += 100) out.push_back(rig.at(skin));
    return out;
}

void testPerformanceModeTables() {
    const std::vector<GovernorOutputs> normal = risingSweep(nullptr);
    const std::vector<GovernorOutputs> mode = risingSweep("19");
    assert(normal.size() == mode.size() && normal.size() == 301);
    for (size_t i = 0; i < normal.size(); ++i) {
        const int64_t skin = 30000 + 100 * static_cast<int64_t>(i);
        const GovernorOutputs& n = normal[i];
        const GovernorOutputs& m = mode[i];
        assert(!n.performanceMode && m.performanceMode && n.skinMc == skin && m.skinMc == skin);
        // Mode 19 is never more severe than normal (a higher cooling state is more severe).
        assert(m.cpu3Cdev <= n.cpu3Cdev && m.cpu7Cdev <= n.cpu7Cdev);
        assert(m.gpuCdev <= n.gpuCdev && m.wifiLimit <= n.wifiLimit);
        // From 48 C up it is exactly normal.
        if (skin >= 48000) {
            assert(m.cpu3Cdev == n.cpu3Cdev && m.cpu7Cdev == n.cpu7Cdev);
            assert(m.gpuCdev == n.gpuCdev && m.wifiLimit == n.wifiLimit);
        }
        // These never depend on the mode.
        assert(m.cpu0Cdev == n.cpu0Cdev && m.displayFpsCdev == n.displayFpsCdev &&
               m.maxBrightness == n.maxBrightness && m.tempState == n.tempState);
        // Mode 19 has no battery steps: the SIC controller limits charging, and the skin
        // clamp at 46.5 C stays.
        if (i > 0) assert(m.batteryCdev == (skin >= 46500 ? 15 : 0));
        // The tuned tables' own breakpoints.
        if (skin < 46000) assert(m.cpu3Cdev == 0 && m.cpu7Cdev == 0 && m.gpuCdev == 0);
        if (skin >= 46000) assert(m.cpu3Cdev > 0 && m.cpu7Cdev > 0);
        assert(m.wifiLimit == (skin < 48000 ? 0 : 3));
        assert(m.gpuCdev == (skin < 46000 ? 0 : skin < 48000 ? 2 : skin < 49000 ? 4 : 6));
    }
    // Normal mode throttles earlier, so the sweep above is not vacuous: 41 C is index 110.
    assert(normal[110].cpu3Cdev > 0 && normal[110].gpuCdev > 0);
    assert(mode[110].cpu3Cdev == 0 && mode[110].gpuCdev == 0);
}

void testPerformanceModeSwitch() {
    // Hot in normal mode, then Battery Modes selects profile 19 while the tablet is at 49 C.
    ModeRig rig(nullptr);
    const GovernorOutputs hot = rig.at(49000);
    assert(hot.cpu3Cdev > 0 && !hot.performanceMode);
    writeFile(rig.root / "thermal_message/sconfig", "19");
    const GovernorOutputs switched = rig.at(49000);
    assert(switched.performanceMode);
    // At or above 48 C no protection is lost by the switch, and none is added.
    assert(switched.cpu3Cdev == hot.cpu3Cdev && switched.cpu7Cdev == hot.cpu7Cdev &&
           switched.gpuCdev == hot.gpuCdev && switched.wifiLimit == hot.wifiLimit);
    // The first CPU tier holds until 45 C, then mode 19 releases all CPU limits.
    assert(rig.at(45500).cpu3Cdev > 0);
    assert(rig.at(44900).cpu3Cdev == 0 && rig.at(44900).cpu7Cdev == 0);
    // Back to normal mode: a stale or different value restores the normal tiers.
    for (const char* other : {"0", "1", "-1", "18", "190", "junk", ""}) {
        writeFile(rig.root / "thermal_message/sconfig", other);
        const GovernorOutputs o = rig.at(45500);
        assert(!o.performanceMode && o.cpu3Cdev > 0);
    }
    fs::remove(rig.root / "thermal_message/sconfig");
    assert(!rig.at(45500).performanceMode);
}

// The charger accepts battery levels 0..15 only, although the cooling device reports max_state
// 16. No temperature, mode or overheat input may ask for more.
void testBatteryLevelWithinChargerRange() {
    for (const char* sconfig : {static_cast<const char*>(nullptr), "19"}) {
        for (const char* usb : {"34100", "60500"}) {
            ModeRig rig(sconfig);
            writeFile(rig.root / "thermal_zone57/temp", usb);
            for (int64_t skin = 30000; skin <= 60000; skin += 100) {
                const GovernorOutputs o = rig.at(skin);
                assert(o.batteryCdev >= 0 && o.batteryCdev <= 15);
                if (skin >= 46500) assert(o.batteryCdev == 15);
            }
        }
    }
}

void testPerformanceModeKeepsOverheatCeiling() {
    ModeRig rig("19");
    writeFile(rig.root / "thermal_zone57/temp", "60500");
    assert(rig.at(34000).batteryCdev == 15);
}

std::string chargeNode(const ModeRig& rig) { return (rig.root / "constant_charge_current").string(); }

void testSicControllerMath() {
    // Level selection, hysteresis (clear at <=) and the PID step, normal profile.
    SicController c;
    const auto on = [&](int64_t t, int64_t cur, int64_t off = 0) {
        return c.step(SicProfile::Normal, true, off, t, cur);
    };
    {
        SicController cold;
        assert(cold.step(SicProfile::Normal, true, 0, 14000, 5000000) == SicController::kDefaultUa &&
               cold.level() == -1);
    }
    assert(on(36000, 22000000) == 22000000 && c.level() == 2);  // e = 0, clamped to max
    // 1 C step up: derivative -1000*10650000 and integral -1000*670000, in uA after /1000.
    assert(on(37000, 22000000) == 22000000 - 11320000 && c.level() == 2);
    // Steady 37 C: only the integral acts.
    assert(on(37000, 10000000) == 10000000 - 670000);
    // The clamp holds at the band's minimum (7.3 A in level 2).
    for (int i = 0; i < 40; ++i) (void)on(37000, 7300000);
    assert(on(37000, 7300000) == 7300000);
    {
        // At the setpoint nothing moves, so only the clamp acts, to the exact band edge.
        SicController edge;
        assert(edge.step(SicProfile::Normal, true, 0, 36000, 7299999) == 7300000);
        assert(edge.step(SicProfile::Normal, true, 0, 36000, 7300001) == 7300001);
    }
    // Level 3 trigger is 38.5 C and clears at 37.5 C (inclusive).
    (void)on(38500, 9000000);
    assert(c.level() == 3);
    (void)on(37600, 9000000);
    assert(c.level() == 3);
    (void)on(37500, 9000000);
    assert(c.level() == 2);
    // Offline: default current, whatever the temperature.
    assert(c.step(SicProfile::Normal, false, 0, 45600, 1000000) == SicController::kDefaultUa);
    // Hottest level: capped at 0.3 A.
    assert(on(45600, 22000000) == 300000 && c.level() == 8);
    // A profile switch clears the level state.
    assert(c.step(SicProfile::Mgame, true, 0, 20000, 22000000) == 22000000 && c.level() == 0);
}

void testSicOffsetBands() {
    const auto& m = SicController::rows(SicProfile::Mgame);
    // Offset 0 is the profile.
    const auto id = SicController::adjust(m, 0);
    for (size_t i = 0; i < m.size(); ++i) {
        assert(id[i].maxMa == m[i].maxMa && id[i].minMa == m[i].minMa);
    }
    // Offset 8 C widens levels 3..6 to the full 22 A and level 7 to [2, 22] A.
    const auto w = SicController::adjust(m, 8000);
    for (size_t i = 0; i <= 6; ++i) assert(w[i].maxMa == 22000 && w[i].minMa == 22000);
    assert(w[7].maxMa == 22000 && w[7].minMa == 2000);
    assert(w[8].maxMa == m[8].maxMa && w[9].maxMa == m[9].maxMa);
    // Bigger offsets never narrow a band, and setpoints and gains never change.
    for (SicProfile p : {SicProfile::Normal, SicProfile::Mgame}) {
        const auto& rows = SicController::rows(p);
        for (int64_t off = 0; off < 8000; off += 1000) {
            const auto a = SicController::adjust(rows, off);
            const auto b = SicController::adjust(rows, off + 1000);
            for (size_t i = 0; i < rows.size(); ++i) {
                assert(a[i].maxMa <= b[i].maxMa && a[i].minMa <= b[i].minMa);
                assert(b[i].minMa <= b[i].maxMa && b[i].maxMa <= 22000);
                assert(b[i].targetMc == rows[i].targetMc && b[i].ki == rows[i].ki &&
                       b[i].ks == rows[i].ks && b[i].kc == rows[i].kc &&
                       b[i].trigMc == rows[i].trigMc && b[i].clrMc == rows[i].clrMc);
            }
        }
    }
    // charger_temp: clamped to 0..8 C. Screen on gives no offset (profile proportion 0).
    assert(SicController::offsetMc(-3, false) == 0 && SicController::offsetMc(5, false) == 5000 &&
           SicController::offsetMc(99, false) == 8000);
    assert(SicController::offsetMc(8, true) == 0);
    // Mgame level 5 at 39 C: normal cap 18 A, 22 A with the 8 C offset.
    SicController a;
    SicController b;
    assert(a.step(SicProfile::Mgame, true, 0, 39000, 22000000) == 18000000 && a.level() == 5);
    assert(b.step(SicProfile::Mgame, true, 8000, 39000, 22000000) == 22000000);
    assert(SicController::applyCeiling(true, 500000, 22000000) == 500000);
    assert(SicController::applyCeiling(true, 500000, 300000) == 300000);
    assert(SicController::applyCeiling(false, 500000, 22000000) == 22000000);
}

void testSicGovernorWrites() {
    ModeRig rig("19");
    writeFile(rig.root / "thermal_message/usb_online", "1");
    writeFile(rig.root / "thermal_message/screen_state", "0");
    writeFile(rig.root / "constant_charge_current", "22000000");
    // 39 C in mode 19 with the screen off and no offset: level 5 caps at 18 A.
    GovernorOutputs o = rig.at(39000);
    assert(o.chargeCurrentUa == 18000000 && readFile(chargeNode(rig)) == "18000000");
    // charger_temp 8 with the screen off widens level 5 to [22, 22] A.
    writeFile(rig.root / "thermal_message/charger_temp", "8");
    o = rig.at(39000);
    assert(o.chargeCurrentUa == 22000000 && readFile(chargeNode(rig)) == "22000000");
    // Screen on cancels the offset again.
    writeFile(rig.root / "thermal_message/screen_state", "1");
    writeFile(rig.root / "constant_charge_current", "22000000");
    assert(rig.at(39000).chargeCurrentUa == 18000000);
    // Unplugged: default current.
    writeFile(rig.root / "thermal_message/usb_online", "0");
    assert(rig.at(39000).chargeCurrentUa == 22000000);
    writeFile(rig.root / "thermal_message/usb_online", "1");
    // Overheat ceiling caps the request at 0.5 A.
    writeFile(rig.root / "thermal_zone57/temp", "60500");
    o = rig.at(30000);
    assert(o.chargeCurrentUa == 500000 && readFile(chargeNode(rig)) == "500000");
}

void testSicNodeUnwritableKeepsBatterySteps() {
    ModeRig rig("19");
    // A directory in place of the node: it can be neither read nor written.
    fs::create_directories(rig.root / "constant_charge_current");
    for (int i = 0; i < 3; ++i) {
        const GovernorOutputs o = rig.at(42000);
        assert(o.performanceMode && o.batteryCdev > 0);
    }
}

void testSicNormalModeKeepsBatterySteps() {
    ModeRig rig(nullptr);
    writeFile(rig.root / "constant_charge_current", "22000000");
    for (int i = 0; i < 3; ++i) {
        const GovernorOutputs o = rig.at(42000);
        assert(!o.performanceMode && o.batteryCdev > 0 && o.chargeCurrentUa > 0);
    }
}

}  // namespace

void testFastDropKeepsDownTripReachable() {
    // USB port (zone 57) at SEVERE, then one fast drop. The kernel fires a
    // falling event only for a trip at or below the current temperature.
    const fs::path root = setupShengMockSysfs(36000);
    ThermalCore core(root.string());
    assert(core.init());
    auto ignore = [](const SensorState&) {};
    core.onSampleEvent(57, 56000, ignore);
    core.onSampleEvent(57, 48500, ignore);
    const int trip0 = std::stoi(readFile(root / "thermal_zone57/trip_point_0_temp"));
    assert(trip0 <= 48500);
    fs::remove_all(root);
}

void testNetlinkUnalignedLengthStaysInBounds() {
    const fs::path root = setupShengMockSysfs(36000);
    ThermalCore core(root.string());
    assert(core.init());
    int samples = 0;
    ThermalNetlink nl([](int, int) {}, [&](int, int) { ++samples; }, [](int, int64_t) {});
    auto msg = buildGenlMsg(THERMAL_GENL_SAMPLING_TEMP, THERMAL_GENL_ATTR_TZ_ID, 57,
                            THERMAL_GENL_ATTR_TZ_TEMP, 40000);
    // One trailing byte makes nlmsg_len unaligned. The vector is exactly that
    // long, so a read past it is caught by ASan.
    msg.push_back(0);
    reinterpret_cast<nlmsghdr*>(msg.data())->nlmsg_len = static_cast<uint32_t>(msg.size());
    nl.handleNetlinkMessage(msg.data(), msg.size());
    assert(samples == 1);
    fs::remove_all(root);
}

void testHysteresisBelowThresholdGap() {
    // A hysteresis at or above the gap to the next threshold makes a level sticky:
    // leaving it needs a value below the previous level's own entry bound.
    for (const SensorSpec& spec : ThermalCore::defaultShengSpecs()) {
        float prev = std::numeric_limits<float>::quiet_NaN();
        for (float t : spec.hotThresholdsC) {
            if (std::isnan(t)) continue;
            if (!std::isnan(prev)) assert(t - prev > spec.hysteresisC);
            prev = t;
        }
    }
}

void testSkinReadFailureHoldsStatesAndOmitsSensor() {
    const fs::path root = setupShengMockSysfs(46500);
    ThermalCore core(root.string());
    ThermalGovernor gov(root.string(), (root / "cpufreq").string(),
                        (root / "battery_capacity").string());
    core.setVirtualSkinProvider([&](int64_t& outMc) { return gov.computeVirtualSkinMc(outMc); });
    assert(core.init());
    gov.init(core.discoveredZones(), core.discoveredCdevs());
    const GovernorOutputs hot = gov.stepOnce();
    assert(hot.skinValid && hot.cpu3Cdev > 0);
    const std::string cpu3State = readFile(root / "cooling_device31/cur_state");

    // wifi_therm becomes unreadable: no guessed value, states hold, sensor is omitted.
    fs::remove(root / "thermal_zone55/temp");
    int64_t skinMc = 0;
    assert(!gov.computeVirtualSkinMc(skinMc));
    writeFile(root / "thermal_zone51/temp", "30000");  // would unthrottle if it were used
    const GovernorOutputs failed = gov.stepOnce();
    assert(!failed.skinValid);
    assert(readFile(root / "cooling_device31/cur_state") == cpu3State);
    std::vector<SensorState> temps;
    assert(core.readTemperatures(temps, true, SensorKind::SKIN));
    assert(temps.empty());
    fs::remove_all(root);
}

void testOverheatCeilingHoldsWhenInputUnreadable() {
    const fs::path root = setupShengMockSysfs(36046);
    ThermalCore core(root.string());
    ThermalGovernor gov(root.string(), (root / "cpufreq").string(),
                        (root / "battery_capacity").string());
    core.setVirtualSkinProvider([&](int64_t& outMc) { return gov.computeVirtualSkinMc(outMc); });
    assert(core.init());
    gov.init(core.discoveredZones(), core.discoveredCdevs());
    const int normal = gov.stepOnce().batteryCdev;

    // USB port zone (conn_therm, tz57) at 61 C trips the ceiling.
    writeFile(root / "thermal_zone57/temp", "61000");
    const int ceiling = gov.stepOnce().batteryCdev;
    assert(ceiling > normal);

    // Zone unreadable: a missing read is not a cool read. The ceiling must hold.
    fs::remove(root / "thermal_zone57/temp");
    assert(gov.stepOnce().batteryCdev == ceiling);

    // Zone readable and below the 58 C clear threshold: the ceiling clears.
    writeFile(root / "thermal_zone57/temp", "57000");
    assert(gov.stepOnce().batteryCdev == normal);
    fs::remove_all(root);
}

void testUnreadableSensorIsOmittedNotZero() {
    const fs::path root = setupShengMockSysfs(36000);
    ThermalCore core(root.string());
    assert(core.init());
    fs::remove(root / "thermal_zone57/temp");  // USB port
    std::vector<SensorState> temps;
    assert(core.readTemperatures(temps, true, SensorKind::USB_PORT));
    assert(temps.empty());
    assert(core.readTemperatures(temps, true, SensorKind::BATTERY));
    assert(temps.size() == 1 && temps[0].value > 30.0f);
    core.invalidate();
    assert(!core.readTemperatures(temps, false, SensorKind::CPU));
    fs::remove_all(root);
}

void testGovernorMissingInputs() {
    const fs::path root = setupShengMockSysfs(36046);
    ThermalCore core(root.string());
    ThermalGovernor gov(root.string(), (root / "cpufreq").string(),
                        (root / "battery_capacity").string());
    assert(core.init());
    gov.init(core.discoveredZones(), core.discoveredCdevs());
    assert(gov.missingInputs().empty() && gov.degradedInputs().empty());

    // Required: OPP table, CPU max_state, a cooling device. Degraded: other max_state.
    fs::remove(root / "cpufreq/policy3/scaling_available_frequencies");
    fs::remove(root / "cooling_device30/max_state");  // cpu0
    fs::remove(root / "cooling_device39/max_state");  // battery
    gov.init(core.discoveredZones(), core.discoveredCdevs());
    auto has = [](const std::vector<std::string>& v, const std::string& m) {
        return std::find(v.begin(), v.end(), m) != v.end();
    };
    const auto missing = gov.missingInputs();
    assert(has(missing, "OPP table policy3") && has(missing, "max_state of cpu0"));
    assert(missing.size() == 2);
    const auto degraded = gov.degradedInputs();
    assert(degraded.size() == 1 && has(degraded, "max_state of battery"));

    std::unordered_map<std::string, int> cdevs = core.discoveredCdevs();
    cdevs.erase("display-fps");
    gov.init(core.discoveredZones(), cdevs);
    assert(has(gov.missingInputs(), "cooling device display-fps"));
    fs::remove_all(root);
}

void testRawSkinSampleIgnoredWithVirtualSkin() {
    const fs::path root = setupShengMockSysfs(36000);
    ThermalCore core(root.string());
    core.setVirtualSkinProvider([](int64_t& outMc) {
        outMc = 47250;
        return true;
    });
    assert(core.init());
    core.refreshSkinInitial();
    std::vector<SensorState> events;
    auto onThrottle = [&](const SensorState& s) { events.push_back(s); };
    // A raw sample far below the virtual value must not change the skin severity.
    core.onRawSampleEvent(51, 40000, onThrottle);
    assert(events.empty());
    // Other zones still accept raw samples.
    core.onRawSampleEvent(57, 56000, onThrottle);
    assert(events.size() == 1 && events.back().severity == 3);
    // The governor path (onSampleEvent) still feeds the skin zone.
    core.onSampleEvent(51, 30000, onThrottle);
    assert(events.size() == 2 && events.back().severity == 0);
    fs::remove_all(root);
}

int main() {
    testBootInitAndThresholds();
    testDualTripHysteresisAndNetlink();
    testThermalGovernor();
    testPerformanceModeTables();
    testPerformanceModeSwitch();
    testPerformanceModeKeepsOverheatCeiling();
    testBatteryLevelWithinChargerRange();
    testSicControllerMath();
    testSicOffsetBands();
    testSicGovernorWrites();
    testSicNodeUnwritableKeepsBatterySteps();
    testSicNormalModeKeepsBatterySteps();
    testFastDropKeepsDownTripReachable();
    testRawSkinSampleIgnoredWithVirtualSkin();
    testHysteresisBelowThresholdGap();
    testSkinReadFailureHoldsStatesAndOmitsSensor();
    testOverheatCeilingHoldsWhenInputUnreadable();
    testUnreadableSensorIsOmittedNotZero();
    testGovernorMissingInputs();
    testNetlinkUnalignedLengthStaysInBounds();
    std::cout << "ThermalCoreTest passed.\n";
    return 0;
}
