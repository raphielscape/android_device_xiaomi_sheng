// SPDX-License-Identifier: Apache-2.0
#include "ChargePolicyFile.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using sheng::health::HoldState;
using sheng::health::limitPercent;
using sheng::health::parsePolicy;
using sheng::health::serializePolicy;
using Policy = sheng::health::ChargeController::Policy;

#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::fprintf(stderr, "%d: %s\n", __LINE__, #x); \
            std::exit(1); \
        } \
    } while (0)

int main() {
    for (Policy policy : {Policy::kDefault, Policy::kLongLife}) {
        CHECK(parsePolicy(serializePolicy(policy)) == policy);
    }
    for (const char* text : {"", "long_life\n", "LONG_LIFE", "80", "\0"}) {
        CHECK(parsePolicy(text) == Policy::kDefault);
    }

    // The values that the charger firmware receives.
    std::vector<int32_t> written;
    HoldState hold([&](int32_t value) {
        written.push_back(value);
        return true;
    });
    CHECK(hold.setLimit(limitPercent(Policy::kLongLife)));
    CHECK(hold.reported() == 80);
    CHECK(hold.setLimit(limitPercent(Policy::kDefault)));
    CHECK(hold.reported() == 100);
    CHECK((written == std::vector<int32_t>{(80 << 16) | 0x3, 0x2}));
    std::puts("PASS");
}
