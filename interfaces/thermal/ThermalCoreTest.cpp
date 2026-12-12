// SPDX-License-Identifier: Apache-2.0

#include "ThermalCore.h"
#include "ThermalNetlink.h"

#include <cassert>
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
    addZone(root, 57, "conn_therm", 34100);
    addZone(root, 67, "battery", 33600, false);

    addCdev(root, 39, "battery", 0);
    addCdev(root, 35, "kgsl", 0);
    addCdev(root, 33, "display-fps", 0);
    addCdev(root, 2, "cpufreq-cpu7", 0);
    addCdev(root, 1, "cpufreq-cpu3", 0);
    addCdev(root, 0, "cpufreq-cpu0", 0);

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

    // Verify deterministic sorted cooling devices (0, 1, 2, 33, 35, 39)
    std::vector<CoolingDeviceState> cdevs;
    assert(core.readCoolingDevices(cdevs, false, CdevKind::CPU));
    assert(cdevs.size() == 6);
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

}  // namespace

int main() {
    testBootInitAndThresholds();
    testDualTripHysteresisAndNetlink();
    std::cout << "ThermalCoreTest passed.\n";
    return 0;
}
