// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace sheng::gatekeeper {

struct AuthToken {
    int64_t challenge;
    int64_t userId;
    int64_t authenticatorId;
    uint32_t authenticatorType;
    int64_t timestamp;
    std::array<uint8_t, 32> mac;
};

inline int64_t readWord(const uint8_t* bytes, bool bigEndian) {
    uint64_t bits = 0;
    for (size_t i = 0; i < 8; ++i) {
        bits = (bits << 8) | bytes[bigEndian ? i : 7 - i];
    }
    int64_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// Packed gatekeeper::password_handle_t from AOSP, also expected by gatekeeperd's HIDL client.
inline constexpr size_t kPasswordHandleSize = 58;

inline bool readSecureUserId(const uint8_t* handle, size_t size, int64_t* userId) {
    if (size != kPasswordHandleSize) return false;
    *userId = readWord(handle + 1, false);
    return true;
}

inline bool readAuthToken(const uint8_t* bytes, size_t size, AuthToken* token) {
    // hw_auth_token_t: IDs use native (LE) order, type and timestamp use network order.
    if (size != 69 || bytes[0] != 0) return false;
    token->challenge = readWord(bytes + 1, false);
    token->userId = readWord(bytes + 9, false);
    token->authenticatorId = readWord(bytes + 17, false);
    token->authenticatorType = static_cast<uint32_t>(bytes[25]) << 24 |
                               static_cast<uint32_t>(bytes[26]) << 16 |
                               static_cast<uint32_t>(bytes[27]) << 8 | bytes[28];
    token->timestamp = readWord(bytes + 29, true);
    std::memcpy(token->mac.data(), bytes + 37, token->mac.size());
    return true;
}

}  // namespace sheng::gatekeeper
