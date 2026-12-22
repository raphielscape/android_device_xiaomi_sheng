// SPDX-License-Identifier: Apache-2.0
#include "SmartCharge.h"

#include <cassert>
#include <cstdio>
#include <random>

using namespace sheng::health;

namespace {

// Fake smart_chg node: decodes what was written and can fail on request.
struct Node {
    int32_t held = 55;  // A hold left by a previous instance.
    bool fail = false;
    int writes = 0;
    HoldState::Writer writer() {
        return [this](int32_t v) {
            if (fail) return false;
            ++writes;
            assert((v & 0xFFFF) == kSmartChgRelease || (v & 0xFFFF) == kSmartChgHold);
            held = (v & 0xFFFF) == kSmartChgRelease ? 100 : v >> 16;
            return true;
        };
    }
};

constexpr int64_t kS = kNanosPerSecond;

// The framework's Limit.setChargingLimit: skips the call when the reported max equals the target.
void frameworkLimit(HoldState& h, int32_t target) {
    if (h.reported() != target) h.setLimit(target);
}

void encoding() {
    // The values HyperOS Security Center writes for navigation protection at 80 % and to end it.
    assert(smartChgValue(80) == 0x500003);
    assert(smartChgValue(80) == 5242883);
    // 100 % (the limit off, or adaptive charging finishing) releases the hold.
    assert(smartChgValue(100) == 0x2);
    assert(smartChgValue(150) == 0x2);
    // Requests outside the firmware range are clamped, never encoded as a nonsense percentage.
    assert(smartChgValue(5) == ((20 << 16) | 0x3));
    assert(smartChgValue(-1) == ((20 << 16) | 0x3));
    for (int p = 20; p < 100; ++p) {
        const int v = smartChgValue(p);
        assert((v & 0xFFFF) == 0x3 && (v >> 16) == p);
    }
}

void scenarios() {
    // Start releases a hold that a previous instance left (old HAL: stuck at the old value).
    {
        Node n;
        HoldState h(n.writer());
        assert(h.start() && n.held == 100 && h.reported() == 100);
        frameworkLimit(h, 100);
        assert(n.held == 100);
    }
    // A failed start reports "unknown", so the framework's next request is never skipped.
    {
        Node n;
        n.fail = true;
        HoldState h(n.writer());
        assert(!h.start() && h.reported() == kUnknownPercent);
        n.fail = false;
        frameworkLimit(h, 100);
        assert(n.held == 100);
    }
    // Adaptive hold, then the user switches to Limit and turns it off: the hold is released
    // because the report is the adaptive 80 %, not the last limit request.
    {
        Node n;
        HoldState h(n.writer());
        h.start();
        assert(h.setDeadline(0, 10 * 3600) && n.held == 80);
        assert(h.releaseAtNs() == 8 * 3600 * kS);
        frameworkLimit(h, 100);
        assert(n.held == 100 && !h.releaseAtNs());
        // A late timer expiry does not touch a later user limit.
        frameworkLimit(h, 70);
        assert(h.fire(9 * 3600 * kS) && n.held == 70);
    }
    // Timer before the release time is a no-op; at the release time charging finishes.
    {
        Node n;
        HoldState h(n.writer());
        h.start();
        h.setDeadline(0, 3 * 3600);
        assert(h.fire(3600 * kS - 1) && n.held == 80);
        assert(h.fire(3600 * kS) && n.held == 100 && !h.releaseAtNs());
    }
    // Deadlines inside the finish window, passed, or cancelled (-1) charge normally.
    for (int64_t d : {int64_t{-1}, int64_t{0}, kAdaptiveFinishSeconds}) {
        Node n;
        HoldState h(n.writer());
        h.start();
        h.setLimit(60);
        assert(h.setDeadline(0, d) && n.held == 100 && !h.releaseAtNs());
    }
    // A huge deadline cannot overflow the release time.
    {
        Node n;
        HoldState h(n.writer());
        h.start();
        h.setDeadline(1000 * kS, INT64_MAX);
        assert(*h.releaseAtNs() == 1000 * kS + kMaxHoldSeconds * kS);
    }
    // An ADSP restart clears the firmware hold; reassert() restores it and keeps the release.
    {
        Node n;
        HoldState h(n.writer());
        h.start();
        h.setDeadline(0, 10 * 3600);
        n.held = 100;  // restart
        assert(h.reassert() && n.held == 80 && h.releaseAtNs() == 8 * 3600 * kS);
        h.setLimit(70);
        n.held = 100;
        assert(h.reassert() && n.held == 70 && h.reported() == 70);
    }
    // After a failed start the state is unknown; reassert() releases, as start does.
    {
        Node n;
        n.fail = true;
        HoldState h(n.writer());
        h.start();
        n.fail = false;
        assert(h.reassert() && n.held == 100 && h.reported() == 100);
    }
    // A failed release keeps the pending release, so the retry still happens.
    {
        Node n;
        HoldState h(n.writer());
        h.start();
        h.setDeadline(0, 3 * 3600);
        n.fail = true;
        assert(!h.fire(3600 * kS) && h.releaseAtNs() && h.reported() == 80);
        n.fail = false;
        assert(h.fire(3660 * kS) && n.held == 100);
    }
}

// INV-H1 of sheng-charging-invariants.lean: for random call sequences with random write failures,
// the report equals the firmware (once known), and a pending release exists only for the
// adaptive hold. INV-H2: the framework's Limit leaves the firmware at normPercent(target).
void randomized() {
    std::mt19937 rng(1);
    for (int run = 0; run < 2000; ++run) {
        Node n;
        n.fail = rng() % 4 == 0;
        HoldState h(n.writer());
        h.start();
        int64_t now = 0;
        for (int i = 0; i < 60; ++i) {
            now += static_cast<int64_t>(rng() % 7200) * kS;
            n.fail = rng() % 5 == 0;
            if (rng() % 7 == 0) {
                // ADSP restart: the firmware forgets the hold. The service re-sends it until a
                // write succeeds.
                n.held = 100;
                while (!h.reassert()) n.fail = false;
            }
            switch (rng() % 3) {
                case 0: {
                    const int32_t t = static_cast<int32_t>(rng() % 101);
                    const bool failed = n.fail;
                    frameworkLimit(h, t);
                    if (!failed) assert(n.held == normPercent(t));
                    break;
                }
                case 1:
                    h.setDeadline(now, static_cast<int64_t>(rng() % 40000) - 1);
                    break;
                default:
                    h.fire(now);
            }
            assert(h.reported() == kUnknownPercent || h.reported() == n.held);
            if (h.releaseAtNs()) assert(n.held == kAdaptiveHoldPercent);
        }
    }
}

}  // namespace

int main() {
    encoding();
    scenarios();
    randomized();
    std::puts("PASS smart_chg encoding, hold state, randomized invariants");
    return 0;
}
