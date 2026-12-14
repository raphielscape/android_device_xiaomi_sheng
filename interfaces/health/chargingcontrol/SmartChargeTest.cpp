// SPDX-License-Identifier: Apache-2.0
#include "SmartCharge.h"

#include <cassert>
#include <cstdio>

using sheng::health::smartChgValue;

int main() {
    // The value HyperOS Security Center writes for its fixed 80 % limit.
    assert(smartChgValue(80) == 0x500011);
    assert(smartChgValue(80) == 5242897);
    // 100 % (adaptive charging finishing, or the limit off) releases the hold.
    assert(smartChgValue(100) == 0x10);
    assert(smartChgValue(150) == 0x10);
    // Requests outside the firmware range are clamped, never encoded as a nonsense percentage.
    assert(smartChgValue(5) == ((20 << 16) | 0x11));
    assert(smartChgValue(-1) == ((20 << 16) | 0x11));
    for (int p = 20; p < 100; ++p) {
        const int v = smartChgValue(p);
        assert((v & 0xFFFF) == 0x11 && (v >> 16) == p);
    }
    std::puts("PASS smart_chg encoding");
    return 0;
}
