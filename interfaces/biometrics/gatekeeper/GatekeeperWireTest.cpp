// SPDX-License-Identifier: Apache-2.0
#include "GatekeeperWire.h"

#include <cassert>

using namespace sheng::gatekeeper;

int main() {
    const uint8_t handle[kPasswordHandleSize] = {2, 0x21, 0x43, 0x65, 0x87, 0xA9, 0xCB, 0xED, 0x01};
    int64_t sid = 0;
    assert(!readSecureUserId(handle, sizeof(handle) - 1, &sid));
    assert(!readSecureUserId(handle, sizeof(handle) + 1, &sid));
    assert(sid == 0);
    assert(readSecureUserId(handle, sizeof(handle), &sid));
    assert(sid == 0x01EDCBA987654321);

    uint8_t wire[70] = {};
    wire[1] = 4;
    wire[8] = 0x80;
    wire[9] = 7;
    wire[17] = 9;
    wire[28] = 1;
    wire[35] = 0x12;
    wire[36] = 0x34;
    for (size_t i = 0; i < 32; ++i) wire[i + 37] = static_cast<uint8_t>(i * 7);

    AuthToken token{};
    assert(!readAuthToken(wire, 68, &token));
    assert(!readAuthToken(wire, 70, &token));
    wire[0] = 1;
    assert(!readAuthToken(wire, 69, &token));
    wire[0] = 0;
    assert(readAuthToken(wire, 69, &token));
    assert(static_cast<uint64_t>(token.challenge) == 0x8000000000000004ULL);
    assert(token.userId == 7 && token.authenticatorId == 9);
    assert(token.authenticatorType == 1 && token.timestamp == 0x1234);
    for (size_t i = 0; i < token.mac.size(); ++i) assert(token.mac[i] == wire[i + 37]);
}
