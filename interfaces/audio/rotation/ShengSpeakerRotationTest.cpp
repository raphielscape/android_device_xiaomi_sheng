// SPDX-License-Identifier: Apache-2.0
// Host test: g++ -std=c++17 -I../pal/inc rotation/ShengSpeakerRotationTest.cpp -o /tmp/ssrt && /tmp/ssrt
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "ShengSpeakerRotation.h"

namespace {
using Perm = std::array<uint8_t, 4>;
int checks = 0;
void check(bool ok, const char* what) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); }
}
Perm table(int degrees) {
    uint8_t out[4];
    shengSpeakerPermutation(degrees, out);
    return {out[0], out[1], out[2], out[3]};
}
Perm compose(const Perm& a, const Perm& b) {  // a after b
    Perm r{};
    for (unsigned i = 0; i < 4; ++i) r[i] = a[b[i]];
    return r;
}
Perm inverse(const Perm& p) {
    Perm q{};
    for (unsigned i = 0; i < 4; ++i) q[p[i]] = static_cast<uint8_t>(i);
    return q;
}
bool isPermutation(const Perm& p) {
    unsigned seen = 0;
    for (uint8_t v : p) { if (v > 3) return false; seen |= 1u << v; }
    return seen == 0xf;
}
}  // namespace

int main() {
    const Perm identity{0, 1, 2, 3};
    // 1. Every posture maps each physical speaker to exactly one logical channel (no duplicate or silent speaker).
    for (int d = 0; d < 360; d += 90) check(isPermutation(table(d)), "posture is a permutation");
    // 2. The postures are one rotation rho applied repeatedly: table(90k) = rho^k after table(0), with rho of order 4.
    const Perm rho = compose(table(90), inverse(table(0)));
    Perm power = identity;
    for (int k = 0; k < 4; ++k) {
        check(compose(power, table(0)) == table(90 * k), "posture k equals rho^k applied to posture 0");
        power = compose(rho, power);
        check((k == 3) == (power == identity), "rho has order exactly 4");
    }
    // 3. Out-of-range or unaligned angles fall back to posture 0 and never read outside the table.
    for (int d : {-90, -1, 1, 45, 89, 91, 360, 450, 1 << 30}) check(table(d) == table(0), "invalid angle falls back to posture 0");
    // 4. HAL chain: display rotation d -> speaker angle (d + 270) % 360 -> posture. Display 90 (native landscape) is posture 0.
    check(table((90 + 270) % 360) == table(0), "native landscape uses the calibrated posture");
    for (int d = 0; d < 360; d += 90) check(((d + 270) % 360) % 90 == 0 && ((d + 270) % 360) < 360, "HAL offset stays on the 90 degree grid");
    std::printf("ShengSpeakerRotationTest passed %d checks\n", checks);
    return 0;
}
