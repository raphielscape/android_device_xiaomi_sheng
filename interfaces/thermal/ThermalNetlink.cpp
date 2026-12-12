// SPDX-License-Identifier: Apache-2.0

#include "ThermalNetlink.h"

#include <cerrno>
#include <cstring>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/thermal.h>
#include <poll.h>
#include <string_view>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace sheng::thermal {

namespace {

#ifndef SOL_NETLINK
#define SOL_NETLINK 270
#endif

int openGenlSocket() {
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
    if (fd < 0) {
        return -1;
    }
    sockaddr_nl addr{};
    addr.nl_family = AF_NETLINK;
    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

bool queryThermalMulticastGroups(int fd, int& eventGroup, int& sampleGroup) {
    struct GetFamilyReq {
        nlmsghdr nlh;
        genlmsghdr genl;
        nlattr attr;
        char name[16];
    };
    GetFamilyReq req{};
    const size_t nameLen = sizeof(THERMAL_GENL_FAMILY_NAME);
    const size_t attrLen = NLA_HDRLEN + nameLen;
    req.nlh.nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN + NLA_ALIGN(attrLen));
    req.nlh.nlmsg_type = GENL_ID_CTRL;
    req.nlh.nlmsg_flags = NLM_F_REQUEST;
    req.nlh.nlmsg_seq = 1;
    req.genl.cmd = CTRL_CMD_GETFAMILY;
    req.genl.version = 1;
    req.attr.nla_len = static_cast<uint16_t>(attrLen);
    req.attr.nla_type = CTRL_ATTR_FAMILY_NAME;
    std::memcpy(req.name, THERMAL_GENL_FAMILY_NAME, nameLen);

    if (send(fd, &req, req.nlh.nlmsg_len, 0) < 0) {
        return false;
    }

    std::vector<uint8_t> buf(8192);
    const ssize_t n = recv(fd, buf.data(), buf.size(), 0);
    if (n < static_cast<ssize_t>(NLMSG_HDRLEN + GENL_HDRLEN)) {
        return false;
    }

    const auto* nlh = reinterpret_cast<const nlmsghdr*>(buf.data());
    if (!NLMSG_OK(nlh, static_cast<size_t>(n)) || nlh->nlmsg_type == NLMSG_ERROR) {
        return false;
    }

    const size_t hdrOffset = NLMSG_HDRLEN + GENL_HDRLEN;
    if (nlh->nlmsg_len <= hdrOffset) {
        return false;
    }
    size_t rem = nlh->nlmsg_len - hdrOffset;
    const auto* attr = reinterpret_cast<const nlattr*>(buf.data() + hdrOffset);

    while (rem >= NLA_HDRLEN && attr->nla_len >= NLA_HDRLEN && attr->nla_len <= rem) {
        if ((attr->nla_type & NLA_TYPE_MASK) == CTRL_ATTR_MCAST_GROUPS) {
            size_t grpRem = attr->nla_len - NLA_HDRLEN;
            const auto* grp =
                reinterpret_cast<const nlattr*>(reinterpret_cast<const uint8_t*>(attr) + NLA_HDRLEN);
            while (grpRem >= NLA_HDRLEN && grp->nla_len >= NLA_HDRLEN && grp->nla_len <= grpRem) {
                size_t kvRem = grp->nla_len - NLA_HDRLEN;
                const auto* kv = reinterpret_cast<const nlattr*>(
                    reinterpret_cast<const uint8_t*>(grp) + NLA_HDRLEN);
                std::string_view grpName;
                int grpId = -1;
                while (kvRem >= NLA_HDRLEN && kv->nla_len >= NLA_HDRLEN && kv->nla_len <= kvRem) {
                    const uint16_t t = kv->nla_type & NLA_TYPE_MASK;
                    const uint8_t* valPtr = reinterpret_cast<const uint8_t*>(kv) + NLA_HDRLEN;
                    const size_t valLen = kv->nla_len - NLA_HDRLEN;
                    if (t == CTRL_ATTR_MCAST_GRP_NAME && valLen > 0) {
                        grpName = std::string_view(reinterpret_cast<const char*>(valPtr),
                                                   strnlen(reinterpret_cast<const char*>(valPtr),
                                                           valLen));
                    } else if (t == CTRL_ATTR_MCAST_GRP_ID && valLen >= sizeof(uint32_t)) {
                        uint32_t id = 0;
                        std::memcpy(&id, valPtr, sizeof(id));
                        grpId = static_cast<int>(id);
                    }
                    const size_t step = NLA_ALIGN(kv->nla_len);
                    if (step > kvRem) break;
                    kvRem -= step;
                    kv = reinterpret_cast<const nlattr*>(reinterpret_cast<const uint8_t*>(kv) + step);
                }
                if (grpName == THERMAL_GENL_EVENT_GROUP_NAME) {
                    eventGroup = grpId;
                } else if (grpName == THERMAL_GENL_SAMPLING_GROUP_NAME) {
                    sampleGroup = grpId;
                }
                const size_t step = NLA_ALIGN(grp->nla_len);
                if (step > grpRem) break;
                grpRem -= step;
                grp = reinterpret_cast<const nlattr*>(reinterpret_cast<const uint8_t*>(grp) + step);
            }
        }
        const size_t step = NLA_ALIGN(attr->nla_len);
        if (step > rem) break;
        rem -= step;
        attr = reinterpret_cast<const nlattr*>(reinterpret_cast<const uint8_t*>(attr) + step);
    }

    return eventGroup >= 0 || sampleGroup >= 0;
}

}  // namespace

ThermalNetlink::ThermalNetlink(TripCb tripCb, SampleCb sampleCb, CdevCb cdevCb)
    : tripCb_(std::move(tripCb)),
      sampleCb_(std::move(sampleCb)),
      cdevCb_(std::move(cdevCb)) {}

ThermalNetlink::~ThermalNetlink() {
    stop();
}

bool ThermalNetlink::openSocketsAndSubscribe() {
    wakeFd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wakeFd_ < 0) {
        return false;
    }

    eventFd_ = openGenlSocket();
    if (eventFd_ < 0) {
        return false;
    }

    if (!queryThermalMulticastGroups(eventFd_, eventGroup_, sampleGroup_)) {
        return false;
    }

    if (eventGroup_ >= 0) {
        if (setsockopt(eventFd_, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, &eventGroup_,
                       sizeof(eventGroup_)) < 0) {
            close(eventFd_);
            eventFd_ = -1;
        }
    } else {
        close(eventFd_);
        eventFd_ = -1;
    }

    if (sampleGroup_ >= 0) {
        sampleFd_ = openGenlSocket();
        if (sampleFd_ >= 0 &&
            setsockopt(sampleFd_, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, &sampleGroup_,
                       sizeof(sampleGroup_)) < 0) {
            close(sampleFd_);
            sampleFd_ = -1;
        }
    }

    return eventFd_ >= 0 || sampleFd_ >= 0;
}

bool ThermalNetlink::start() {
    if (worker_.joinable()) {
        return true;
    }
    stopping_.store(false);
    if (!openSocketsAndSubscribe()) {
        stop();
        return false;
    }
    worker_ = std::thread(&ThermalNetlink::runLoop, this);
    return true;
}

void ThermalNetlink::stop() {
    stopping_.store(true);
    if (wakeFd_ >= 0) {
        uint64_t one = 1;
        (void)write(wakeFd_, &one, sizeof(one));
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    if (eventFd_ >= 0) {
        close(eventFd_);
        eventFd_ = -1;
    }
    if (sampleFd_ >= 0) {
        close(sampleFd_);
        sampleFd_ = -1;
    }
    if (wakeFd_ >= 0) {
        close(wakeFd_);
        wakeFd_ = -1;
    }
}

namespace {
// NLMSG_NEXT subtracts the 4-byte aligned length from the remaining count. For a
// final message with an unaligned nlmsg_len that count underflows and the next
// NLMSG_OK check reads past the buffer. Stop instead.
bool advanceNlmsg(const nlmsghdr*& nlh, size_t& remaining) {
    const size_t aligned = NLMSG_ALIGN(nlh->nlmsg_len);
    if (aligned > remaining) {
        return false;
    }
    remaining -= aligned;
    nlh = reinterpret_cast<const nlmsghdr*>(reinterpret_cast<const uint8_t*>(nlh) + aligned);
    return true;
}
}  // namespace

void ThermalNetlink::handleNetlinkMessage(const void* data, size_t len) const {
    if (data == nullptr || len < NLMSG_HDRLEN + GENL_HDRLEN) {
        return;
    }
    size_t msgRem = len;
    const auto* nlh = reinterpret_cast<const nlmsghdr*>(data);

    while (NLMSG_OK(nlh, msgRem)) {
        if (nlh->nlmsg_type == NLMSG_NOOP || nlh->nlmsg_type == NLMSG_ERROR ||
            nlh->nlmsg_type == NLMSG_DONE) {
            if (!advanceNlmsg(nlh, msgRem)) break;
            continue;
        }
        const size_t hdrOffset = NLMSG_HDRLEN + GENL_HDRLEN;
        if (nlh->nlmsg_len < hdrOffset) {
            if (!advanceNlmsg(nlh, msgRem)) break;
            continue;
        }
        const auto* genl =
            reinterpret_cast<const genlmsghdr*>(reinterpret_cast<const uint8_t*>(nlh) + NLMSG_HDRLEN);
        size_t rem = nlh->nlmsg_len - hdrOffset;
        const auto* attr =
            reinterpret_cast<const nlattr*>(reinterpret_cast<const uint8_t*>(nlh) + hdrOffset);

        int tzn = -1;
        int tripId = -1;
        int tempMilli = 0;
        bool hasTemp = false;
        int cdevId = -1;
        int64_t cdevState = -1;

        while (rem >= NLA_HDRLEN && attr->nla_len >= NLA_HDRLEN && attr->nla_len <= rem) {
            const uint16_t t = attr->nla_type & NLA_TYPE_MASK;
            const uint8_t* valPtr = reinterpret_cast<const uint8_t*>(attr) + NLA_HDRLEN;
            const size_t valLen = attr->nla_len - NLA_HDRLEN;

            if (valLen >= sizeof(uint32_t)) {
                uint32_t v = 0;
                std::memcpy(&v, valPtr, sizeof(v));
                switch (t) {
                    case THERMAL_GENL_ATTR_TZ_ID:
                        tzn = static_cast<int>(v);
                        break;
                    case THERMAL_GENL_ATTR_TZ_TRIP_ID:
                        tripId = static_cast<int>(v);
                        break;
                    case THERMAL_GENL_ATTR_TZ_TEMP:
                        tempMilli = static_cast<int>(static_cast<int32_t>(v));
                        hasTemp = true;
                        break;
                    case THERMAL_GENL_ATTR_CDEV_ID:
                        cdevId = static_cast<int>(v);
                        break;
                    case THERMAL_GENL_ATTR_CDEV_CUR_STATE:
                        cdevState = static_cast<int64_t>(v);
                        break;
                    default:
                        break;
                }
            }
            const size_t step = NLA_ALIGN(attr->nla_len);
            if (step > rem) break;
            rem -= step;
            attr = reinterpret_cast<const nlattr*>(reinterpret_cast<const uint8_t*>(attr) + step);
        }

        switch (genl->cmd) {
            case THERMAL_GENL_EVENT_TZ_TRIP_UP:
            case THERMAL_GENL_EVENT_TZ_TRIP_DOWN:
                if (tzn >= 0 && tripId >= 0 && tripCb_) {
                    tripCb_(tzn, tripId);
                }
                break;
            case THERMAL_GENL_SAMPLING_TEMP:
                if (tzn >= 0 && hasTemp && sampleCb_) {
                    sampleCb_(tzn, tempMilli);
                }
                break;
            case THERMAL_GENL_EVENT_CDEV_STATE_UPDATE:
                if (cdevId >= 0 && cdevState >= 0 && cdevCb_) {
                    cdevCb_(cdevId, cdevState);
                }
                break;
            default:
                break;
        }
        if (!advanceNlmsg(nlh, msgRem)) break;
    }
}

void ThermalNetlink::runLoop() {
    std::vector<uint8_t> buf(8192);
    while (!stopping_.load()) {
        pollfd fds[3]{};
        nfds_t count = 0;

        fds[count++] = {wakeFd_, POLLIN, 0};
        const int eventIdx = (eventFd_ >= 0) ? static_cast<int>(count) : -1;
        if (eventFd_ >= 0) {
            fds[count++] = {eventFd_, POLLIN, 0};
        }
        const int sampleIdx = (sampleFd_ >= 0) ? static_cast<int>(count) : -1;
        if (sampleFd_ >= 0) {
            fds[count++] = {sampleFd_, POLLIN, 0};
        }

        const int rc = poll(fds, count, -1);
        if (rc < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (fds[0].revents & POLLIN) {
            break;
        }
        if (eventIdx >= 0 && (fds[eventIdx].revents & POLLIN)) {
            const ssize_t n = recv(eventFd_, buf.data(), buf.size(), 0);
            if (n > 0) {
                handleNetlinkMessage(buf.data(), static_cast<size_t>(n));
            }
        }
        if (sampleIdx >= 0 && (fds[sampleIdx].revents & POLLIN)) {
            const ssize_t n = recv(sampleFd_, buf.data(), buf.size(), 0);
            if (n > 0) {
                handleNetlinkMessage(buf.data(), static_cast<size_t>(n));
            }
        }
    }
}

}  // namespace sheng::thermal
