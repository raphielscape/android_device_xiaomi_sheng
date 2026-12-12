// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>

namespace sheng::thermal {

class ThermalNetlink {
  public:
    using TripCb = std::function<void(int tzn, int tripId)>;
    using SampleCb = std::function<void(int tzn, int tempMilli)>;
    using CdevCb = std::function<void(int cdevn, int64_t state)>;

    ThermalNetlink(TripCb tripCb, SampleCb sampleCb, CdevCb cdevCb);
    ~ThermalNetlink();

    ThermalNetlink(const ThermalNetlink&) = delete;
    ThermalNetlink& operator=(const ThermalNetlink&) = delete;

    bool start();
    void stop();

    void handleNetlinkMessage(const void* data, size_t len) const;

  private:
    bool openSocketsAndSubscribe();
    void runLoop();

    TripCb tripCb_;
    SampleCb sampleCb_;
    CdevCb cdevCb_;

    int eventFd_ = -1;
    int sampleFd_ = -1;
    int wakeFd_ = -1;
    int eventGroup_ = -1;
    int sampleGroup_ = -1;
    std::atomic<bool> stopping_{false};
    std::thread worker_;
};

}  // namespace sheng::thermal
