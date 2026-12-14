// SPDX-License-Identifier: Apache-2.0
#include "BatteryHealth.h"

#include <cassert>
#include <cstdio>
#include <random>

using namespace sheng::health;

namespace {

constexpr int64_t kH = 60LL * 60 * 1000;

void value() {
    assert(smartBattValue(true, false, false) == 0);
    assert(smartBattValue(true, false, true) == 15);
    assert(smartBattValue(true, true, false) == 20);
    assert(smartBattValue(true, true, true) == 20);
    for (bool p : {false, true})
        for (bool l : {false, true}) assert(smartBattValue(false, p, l) == 0);
}

void peak() {
    // Ten consecutive hot samples turn it on, nine do not.
    {
        PeakDetector d;
        for (int i = 0; i < 9; ++i) d.sample(450, 14);
        assert(!d.on());
        d.sample(450, 14);
        assert(d.on() && d.hotRun() == 0 && d.coolRun() == 0);
    }
    // Stock counterexample 1: ten hot samples spread over nineteen must not turn it on.
    {
        PeakDetector d;
        for (int i = 0; i < 9; ++i) {
            d.sample(450, 14);
            d.sample(400, 10);
        }
        d.sample(450, 14);
        assert(!d.on());
    }
    // Stock counterexample 2: after on, more hot samples, then off; one hot sample must not
    // turn it on again.
    {
        PeakDetector d;
        for (int i = 0; i < 19; ++i) d.sample(450, 14);
        for (int i = 0; i < 10; ++i) d.sample(350, 5);
        assert(!d.on());
        d.sample(450, 14);
        assert(!d.on());
    }
    // Stock counterexample 3: 48 °C at the highest thermal level counts as hot.
    {
        PeakDetector d;
        for (int i = 0; i < 10; ++i) d.sample(480, 16);
        assert(d.on());
    }
    // Off needs ten consecutive cool samples; a warm sample restarts the count.
    {
        PeakDetector d;
        for (int i = 0; i < 10; ++i) d.sample(450, 14);
        for (int i = 0; i < 9; ++i) d.sample(350, 5);
        d.sample(400, 10);
        for (int i = 0; i < 9; ++i) d.sample(350, 5);
        assert(d.on());
        d.sample(350, 5);
        assert(!d.on());
    }
    // Hot and cool never overlap.
    for (int t = 200; t <= 600; ++t)
        for (int l = 0; l <= 16; ++l) assert(!(PeakDetector::hot(t, l) && PeakDetector::cool(t, l)));
    // reset() clears everything.
    {
        PeakDetector d;
        for (int i = 0; i < 10; ++i) d.sample(450, 14);
        d.reset();
        assert(!d.on() && d.hotRun() == 0 && d.coolRun() == 0);
    }
}

// Runs `days` days with `hotHours` at 39 °C and the rest at 30 °C, one sample per hour.
void runDays(LongTermDetector& d, int days, int hotHours) {
    for (int day = 0; day < days; ++day)
        for (int h = 0; h < 24; ++h) {
            d.observe(h < hotHours ? 390 : 300, 60);
            d.advance(kH);
        }
}

void longTerm() {
    // 13 h a day at >= 38 °C: 91 h in 7 days, over the 90 h limit, but only after 7 days.
    {
        LongTermDetector d;
        runDays(d, 6, 13);
        assert(!d.on() && d.days().size() == 6);
        runDays(d, 1, 13);
        assert(d.on() && d.days().empty());
        // Stays on for the next 6 days even when cool, then turns off on day 7.
        runDays(d, 6, 0);
        assert(d.on());
        runDays(d, 1, 0);
        assert(!d.on() && d.days().size() == 6);
    }
    // 12 h a day is 84 h: never on, and the window slides.
    {
        LongTermDetector d;
        runDays(d, 20, 12);
        assert(!d.on() && d.days().size() == 6);
    }
    // 100 h at >= 99 %.
    {
        LongTermDetector d;
        for (int i = 0; i < 7 * 24; ++i) {
            d.observe(300, i < 100 ? 100 : 80);
            d.advance(kH);
        }
        assert(d.on());
    }
    // A long gap counts as at most 6 h.
    {
        LongTermDetector d;
        d.observe(450, 60);
        d.advance(48 * kH);
        assert(d.todayMs() == 6 * kH && d.today().at43Ms == 6 * kH);
    }
}

void persistence() {
    LongTermDetector d;
    runDays(d, 3, 5);
    d.observe(450, 100);
    d.advance(2 * kH);
    const auto copy = LongTermDetector::parse(d.serialize());
    assert(copy && copy->serialize() == d.serialize() && copy->days() == d.days());
    // Damaged or inconsistent files are refused.
    for (const char* bad : {"", "v2 0 0 0 0 0 0", "v1 2 0 0 0 0 0", "v1 0 -1 0 0 0 0",
                            "v1 0 100 0 50 60 0", "v1 0 100 0 200 0 0", "v1 0 100 1 0 0 0",
                            "v1 0 100 0 0 0 0 extra", "v1 0 100 7 0 0 0"}) {
        assert(!LongTermDetector::parse(bad));
    }
}

// Invariants of sheng-charging-invariants.lean sections 6 and 7 on random inputs.
void randomized() {
    std::mt19937 rng(7);
    for (int run = 0; run < 300; ++run) {
        PeakDetector p;
        LongTermDetector l;
        int hotStreak = 0;
        for (int i = 0; i < 3000; ++i) {
            const int t = 250 + static_cast<int>(rng() % 300);
            const int lvl = static_cast<int>(rng() % 17);
            const bool wasOn = p.on();
            p.sample(t, lvl);
            hotStreak = PeakDetector::hot(t, lvl) ? hotStreak + 1 : 0;
            // On only after ten consecutive hot samples.
            if (!wasOn && p.on()) assert(hotStreak >= PeakDetector::kSamples);
            assert(p.hotRun() < PeakDetector::kSamples && p.coolRun() < PeakDetector::kSamples);
            assert(p.on() ? p.hotRun() == 0 : p.coolRun() == 0);

            l.observe(t, static_cast<int>(rng() % 101));
            l.advance(static_cast<int64_t>(rng() % (8 * kH)));
            assert(l.days().size() < LongTermDetector::kDays);
            const auto& d = l.today();
            assert(d.at43Ms <= d.at38Ms && d.at38Ms <= l.todayMs() && d.fullMs <= l.todayMs());
            assert(l.todayMs() < LongTermDetector::kDayMs);
            if (i % 97 == 0) assert(LongTermDetector::parse(l.serialize()).has_value());
        }
    }
}

}  // namespace

int main() {
    value();
    peak();
    longTerm();
    persistence();
    randomized();
    std::puts("PASS battery health detectors");
    return 0;
}
