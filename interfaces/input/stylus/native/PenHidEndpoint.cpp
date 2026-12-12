// SPDX-License-Identifier: Apache-2.0
#include "PenHidEndpoint.h"
#include "PenController.h"
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <unistd.h>
#include <vector>

// The ROM's glibc 2.17 host sysroot predates this Linux hidraw request.
// Match bionic's UAPI value while retaining the native header on Android.
#ifndef HIDIOCGRAWUNIQ
#define HIDIOCGRAWUNIQ(len) _IOC(_IOC_READ, 'H', 0x08, len)
#endif

namespace sheng::stylus {
namespace {
// Actual Pro descriptor read back in the successful 2026-11-14 trial. The
// vendor report uses fourteen payload bytes; no ordinary layout is inferred.
constexpr char kProDescriptor[] =
    "05010902a1010901a1008501050919012908150025019508750181020501093009311580257f750895028106"
    "09381580257f750895018106c0c0052009200903a1018506150026ff00750895148102c005010906a1018502"
    "0507194b296e154b256e750895018100c00957a101850515002600407510950409578106150025ff75089506"
    "09578106c0";
constexpr char kFocusDescriptor[] =
    "05010902a1010901a1008501050919012908150025019508750181020501093009311580257f750895028106"
    "09381580257f750895018106c0c005010906a10185020507194b296e154b256e750895018100c00957a10185"
    "0515002600407510950409578106150025ff7508950609578106c0";
bool verifiedLayout(int fd, int type) {
    const char* expected = type == 8 ? kProDescriptor : kFocusDescriptor;
    int size = 0;
    if (ioctl(fd, HIDIOCGRDESCSIZE, &size) < 0 || size < 0
            || static_cast<size_t>(size) != strlen(expected) / 2) return false;
    hidraw_report_descriptor descriptor{};
    descriptor.size = static_cast<uint32_t>(size);
    if (ioctl(fd, HIDIOCGRDESC, &descriptor) < 0) return false;
    constexpr char hex[] = "0123456789abcdef";
    for (int i = 0; i < size; ++i) {
        if (expected[2 * i] != hex[descriptor.value[i] >> 4]
                || expected[2 * i + 1] != hex[descriptor.value[i] & 15]) return false;
    }
    return true;
}
bool validAddress(const std::string& address) {
    if (address.size() != 17 || address == "00:00:00:00:00:00" || address == "02:00:00:00:00:00") return false;
    for (size_t i = 0; i < address.size(); ++i) {
        if (i % 3 == 2 ? address[i] != ':' : !std::isxdigit(static_cast<unsigned char>(address[i]))) return false;
    }
    return true;
}
int penType(int product) {
    switch (product) {
        case 0x4d80: case 0x3280: return 3;
        case 0x5081: case 0x3281: return 8;
        default: return 0;
    }
}
bool eventNode(const std::string& name) {
    return name.size() > 5 && name.compare(0, 5, "event") == 0
            && std::all_of(name.begin() + 5, name.end(), [](unsigned char c) { return std::isdigit(c); });
}
enum class Identity { Different, Match, Unknown };
Identity evdevIdentity(int fd, int product, const std::string& address) {
    input_id identity{};
    if (ioctl(fd, EVIOCGID, &identity) < 0) return Identity::Unknown;
    if (identity.bustype != BUS_BLUETOOTH || identity.vendor != 34 || identity.product != product)
        return Identity::Different;
    char unique[128]{};
    if (ioctl(fd, EVIOCGUNIQ(sizeof(unique) - 1), unique) < 0 || !unique[0])
        return Identity::Unknown;
    return strcasecmp(unique, address.c_str()) == 0 ? Identity::Match : Identity::Different;
}
bool hasBit(const uint8_t* bits, int value) {
    return (bits[value / 8] & (1u << (value % 8))) != 0;
}
bool hasMouse(const uint8_t* keys, const uint8_t* relative) {
    return hasBit(keys, BTN_LEFT) && hasBit(relative, REL_X) && hasBit(relative, REL_Y);
}
bool hasOtherKeys(const uint8_t* keys) {
    for (int key = 0; key <= KEY_MAX; ++key)
        if ((key < BTN_MOUSE || key >= BTN_JOYSTICK) && hasBit(keys, key)) return true;
    return false;
}
bool disconnected(int fd) {
    pollfd node{fd, 0, 0};
    return poll(&node, 1, 0) == 1 && (node.revents & (POLLERR | POLLHUP | POLLNVAL));
}
enum class Companion { None, Keyboard, Mouse, Mixed, Other };
bool classifyCompanion(int fd, bool pro, Companion& role) {
    uint8_t events[(EV_MAX + 8) / 8]{}, props[(INPUT_PROP_MAX + 8) / 8]{};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(events)), events) < 0
            || ioctl(fd, EVIOCGPROP(sizeof(props)), props) < 0) return false;
    role = Companion::None;
    if (!hasBit(events, EV_KEY) || hasBit(events, EV_ABS) || hasBit(props, INPUT_PROP_DIRECT)) return true;

    uint8_t keys[(KEY_MAX + 8) / 8]{}, relative[(REL_MAX + 8) / 8]{};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0
            || (hasBit(events, EV_REL) && ioctl(fd, EVIOCGBIT(EV_REL, sizeof(relative)), relative) < 0))
        return false;
    const bool hasKeys = hasOtherKeys(keys);
    const bool mouse = !hasBit(events, EV_SW) && hasMouse(keys, relative);
    role = Companion::Other;
    if (pro) {
        char name[128]{};
        if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0) return false;
        if (mouse && (!strcmp(name, "Xiaomi Focus Pen Pro Mouse")
                || (hasKeys && !strcmp(name, "Xiaomi Focus Pen Pro")))) {
            role = hasKeys ? Companion::Mixed : Companion::Mouse;
        } else if (!mouse && hasKeys && !strcmp(name, "Xiaomi Focus Pen Pro Keyboard")) {
            role = Companion::Keyboard;
        }
    } else if (mouse) {
        role = hasKeys ? Companion::Mixed : Companion::Mouse;
    } else if (hasKeys) {
        role = Companion::Keyboard;
    }
    return true;
}
bool exposesMouse(Companion role, int policy) {
    return (policy != 0 && role == Companion::Mouse) || (policy == 2 && role == Companion::Mixed);
}
void closeGrabs(std::map<std::string, int>& fds) {
    for (const auto& entry : fds) close(entry.second);
}
}  // namespace
PenHidEndpoint::~PenHidEndpoint() {
    setMouseButton(false);
    if (mouseFd_ >= 0) close(mouseFd_);
    closeGrabs(grabbed_);
    close(fd_);
}

Result PenHidEndpoint::setInputPolicy(int policy) {
    if (policy < 0 || policy > 2) return Result::Invalid;
    const int previousPolicy = pointerPolicy_;
    pointerPolicy_ = 0;
    if ((policy == 0 || previousPolicy != policy) && !setMouseButton(false)) return Result::Deferred;
    for (auto it = grabbed_.begin(); it != grabbed_.end();) {
        if (disconnected(it->second)) {
            close(it->second);
            it = grabbed_.erase(it);
        } else ++it;
    }

    DIR* directory = opendir("/dev/input");
    if (!directory) return Result::Error;
    std::map<std::string, int> added;
    std::vector<decltype(grabbed_)::iterator> release;
    Result result = Result::Applied;
    unsigned keyboards = 0, mice = 0, mixed = 0;
    const bool pro = type_ == 8;
    for (;;) {
        errno = 0;
        const dirent* entry = readdir(directory);
        if (!entry) {
            if (errno) result = Result::Deferred;
            break;
        }
        if (!eventNode(entry->d_name)) continue;
        auto held = grabbed_.find(entry->d_name);
        const int fd = held != grabbed_.end() ? held->second :
                open((std::string("/dev/input/") + entry->d_name).c_str(),
                     O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) {
            if (errno == ENOENT || errno == ENODEV) continue;
            result = Result::Deferred;
            break;
        }
        const bool known = held != grabbed_.end();
        if (!known) {
            const Identity identity = evdevIdentity(fd, product_, address_);
            if (identity != Identity::Match) {
                close(fd);
                if (identity == Identity::Different) continue;
                result = Result::Deferred;
                break;
            }
        }

        Companion role;
        if (!classifyCompanion(fd, pro, role)) {
            if (!known) close(fd);
            result = Result::Deferred;
            break;
        }
        keyboards += role == Companion::Keyboard;
        mice += role == Companion::Mouse;
        mixed += role == Companion::Mixed;
        if (role == Companion::None || exposesMouse(role, policy)) {
            if (known) release.push_back(held);
            else close(fd);
            continue;
        }
        if (known) continue;
        added.emplace(entry->d_name, fd);
    }
    closedir(directory);
    if (result == Result::Applied && (keyboards + mixed == 0
            || (pro && (keyboards + mixed != 1 || mice + mixed > 1))))
        result = Result::Deferred;
    if (result == Result::Applied) {
        for (const auto& entry : added) {
            // A held key needs to deliver its release before we grab its node.
            const int fd = entry.second;
            uint8_t down[(KEY_MAX + 8) / 8]{};
            if (ioctl(fd, EVIOCGKEY(sizeof(down)), down) < 0
                    || std::any_of(std::begin(down), std::end(down), [](uint8_t byte) { return byte != 0; })) {
                result = Result::Deferred;
                break;
            }
            if (ioctl(fd, EVIOCGRAB, 1) < 0) {
                result = errno == EBUSY || errno == ENODEV ? Result::Deferred : Result::Error;
                break;
            }
        }
    }
    if (result != Result::Applied) {
        closeGrabs(added);
        return result;
    }
    for (auto it : release) {
        close(it->second);
        grabbed_.erase(it);
    }
    grabbed_.merge(added);
    pointerPolicy_ = policy;
    return Result::Applied;
}

bool PenHidEndpoint::setMouseButton(bool pressed) {
    if (mouseFd_ >= 0 && disconnected(mouseFd_)) {
        close(mouseFd_);
        mouseFd_ = -1;
        mousePressed_ = false;
    }
    if (!pressed && !mousePressed_) return true;
    if (pressed && pointerPolicy_ == 0) return false;
    if (type_ != 8 || !pressureSupported_) return false;
    if (mouseFd_ < 0 && pressed) {
        DIR* directory = opendir("/dev/input");
        if (!directory) return false;
        bool ambiguous = false;
        while (dirent* entry = readdir(directory)) {
            const std::string name(entry->d_name);
            if (!eventNode(name) || grabbed_.count(name)) continue;
            const int fd = open(("/dev/input/" + name).c_str(), O_RDWR | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
            if (fd < 0) continue;
            Companion role;
            const bool matches = evdevIdentity(fd, product_, address_) == Identity::Match
                    && classifyCompanion(fd, true, role)
                    && exposesMouse(role, pointerPolicy_);
            if (!matches) { close(fd); continue; }
            if (mouseFd_ >= 0) { close(fd); ambiguous = true; break; }
            mouseFd_ = fd;
        }
        closedir(directory);
        if (ambiguous) { close(mouseFd_); mouseFd_ = -1; }
    }
    if (mouseFd_ < 0) return false;
    if (mousePressed_ == pressed) return true;
    input_event events[2]{};
    events[0].type = EV_KEY; events[0].code = BTN_LEFT; events[0].value = pressed ? 1 : 0;
    events[1].type = EV_SYN; events[1].code = SYN_REPORT;
    const ssize_t count = write(mouseFd_, events, sizeof(events));
    if (count != static_cast<ssize_t>(sizeof(events))) {
        if (pressed && count > 0) mousePressed_ = true;
        if (!mousePressed_) { close(mouseFd_); mouseFd_ = -1; }
        return false;
    }
    mousePressed_ = pressed;
    if (!pressed) { close(mouseFd_); mouseFd_ = -1; }
    return true;
}

std::unique_ptr<PenHidEndpoint> PenHidEndpoint::openVerified(int product, const std::string& address) {
    const int type = penType(product);
    if (type == 0 || !validAddress(address)) return nullptr;
    DIR* directory = opendir("/dev");
    if (!directory) return nullptr;
    std::unique_ptr<PenHidEndpoint> result;
    while (dirent* entry = readdir(directory)) {
        const std::string name(entry->d_name);
        if (name.size() <= 6 || name.compare(0, 6, "hidraw") != 0
                || !std::all_of(name.begin() + 6, name.end(), [](unsigned char c) { return std::isdigit(c); })) continue;
        const int fd = open(("/dev/" + name).c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) continue;
        hidraw_devinfo info{};
        char unique[128]{}, rawName[128]{};
        const bool matches = ioctl(fd, HIDIOCGRAWINFO, &info) >= 0 && info.bustype == 5
                && info.vendor == 34 && info.product == product
                && ioctl(fd, HIDIOCGRAWUNIQ(sizeof(unique) - 1), unique) >= 0
                && strcasecmp(unique, address.c_str()) == 0
                && ioctl(fd, HIDIOCGRAWNAME(sizeof(rawName) - 1), rawName) >= 0
                && !strcmp(rawName, type == 8 ? "Xiaomi Focus Pen Pro" : "Xiaomi Focus Pen");
        if (!matches) { close(fd); continue; }
        const bool pressureSupported = verifiedLayout(fd, type);
        if (type == 8 && !pressureSupported) { close(fd); continue; }
        if (result) { // Ambiguous exact matches must not be chosen by node order.
            close(fd); result.reset(); break;
        }
        result.reset(new PenHidEndpoint(fd, type, pressureSupported, product, address));
    }
    closedir(directory);
    return result;
}

int PenHidEndpoint::duplicatePollFd() const {
    return fcntl(fd_, F_DUPFD_CLOEXEC, 0);
}

PenHidEndpoint::Read PenHidEndpoint::read(std::array<uint8_t, 15>& report) {
    uint8_t bytes[128]{};
    const ssize_t count = ::read(fd_, bytes, sizeof(bytes));
    if (count < 0 && (errno == EAGAIN || errno == EINTR)) return Read::Empty;
    if (count <= 0) return Read::Error;
    if (!pressureSupported_ || bytes[0] != 5) return Read::Other;
    if (count != 15) return Read::Error;
    std::copy_n(bytes, report.size(), report.begin());
    return Read::Pressure;
}
}  // namespace sheng::stylus
