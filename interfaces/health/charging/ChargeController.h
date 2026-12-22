// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <memory>

namespace sheng::health {

// The charge hold and the battery protection of the Xiaomi charger firmware. One thread samples
// the battery and sends the firmware state again, because an ADSP restart clears it.
class ChargeController {
  public:
    // The charge policy of android.hardware.health.
    enum class Policy { kDefault, kLongLife };

    ChargeController();
    ~ChargeController();

    // Applies and stores the policy. Returns false if the firmware node rejects it.
    bool setPolicy(Policy policy);
    Policy policy() const;

    // Applies the stored policy and starts the thread. The thread runs until the process ends.
    void start();

  private:
    struct State;
    const std::shared_ptr<State> state_;
};

}  // namespace sheng::health
