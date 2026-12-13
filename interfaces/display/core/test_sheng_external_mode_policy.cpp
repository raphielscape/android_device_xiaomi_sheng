#include "sheng_external_mode_policy.h"
#include <cassert>
#include <cstdint>
#include <vector>

struct Mode { uint32_t x_pixels, y_pixels, fps; };

int main() {
  using sdm::ShengPreferExternalMode;
  assert(ShengPreferExternalMode(Mode{1920,1080,60}, Mode{3840,2160,30}));
  assert(!ShengPreferExternalMode(Mode{4096,2160,30}, Mode{1920,1080,60}));
  assert(ShengPreferExternalMode(Mode{3840,2160,60}, Mode{1920,1080,60}));
  assert(ShengPreferExternalMode(Mode{2560,1440,144}, Mode{3840,2160,120}));
  assert(!ShengPreferExternalMode(Mode{0,1080,240}, Mode{1920,1080,60}));
  assert(!ShengPreferExternalMode(Mode{1920,1080,0}, Mode{1920,1080,60}));
  assert(ShengPreferExternalMode(Mode{1920,1080,60}, Mode{}));
  assert(!ShengPreferExternalMode(Mode{1920,1080,60}, Mode{1920,1080,60}));
  assert(ShengPreferExternalMode(Mode{100000,100000,60}, Mode{65536,65536,60}));

  // Exhaustive order laws over boundary values, including invalid (zero) fields and
  // products above 2^32. The mode scan is only correct if "prefer" is a strict weak order.
  const uint32_t dims[] = {0, 1, 2, 65535, 65536, 100000, 0xffffffffu};
  const uint32_t rates[] = {0, 1, 2, 60};
  std::vector<Mode> modes;
  for (uint32_t x : dims)
    for (uint32_t y : dims)
      for (uint32_t f : rates) modes.push_back(Mode{x, y, f});
  auto valid = [](const Mode &m) { return m.x_pixels && m.y_pixels && m.fps; };
  auto P = [](const Mode &a, const Mode &b) { return ShengPreferExternalMode(a, b); };
  long checks = 0;
  for (const Mode &a : modes) {
    assert(!P(a, a));                      // irreflexive
    if (!valid(a)) assert(!P(a, Mode{}));  // invalid never beats the empty selection
    for (const Mode &b : modes) {
      assert(!(P(a, b) && P(b, a)));       // asymmetric
      if (!valid(a)) assert(!P(a, b));     // an invalid candidate never wins
      if (valid(a) && !valid(b)) assert(P(a, b));  // any valid mode beats an invalid one
      checks += 4;
      for (const Mode &c : modes) {
        // transitive, and incomparability is transitive (strict weak order)
        if (P(a, b) && P(b, c)) assert(P(a, c));
        if (!P(a, b) && !P(b, a) && !P(b, c) && !P(c, b)) assert(!P(a, c) && !P(c, a));
        checks += 2;
      }
    }
  }
  // Scan picks the first of the maximal modes, in enumeration order.
  for (size_t i = 0; i < modes.size(); i += 7) {
    Mode sel{};
    size_t selIdx = SIZE_MAX;
    for (size_t j = i; j < modes.size() && j < i + 40; ++j)
      if (P(modes[j], sel)) { sel = modes[j]; selIdx = j; }
    for (size_t j = i; j < modes.size() && j < i + 40; ++j) {
      assert(!P(modes[j], sel));                       // nothing beats the pick
      if (selIdx != SIZE_MAX && !P(sel, modes[j]) && valid(modes[j]))
        assert(selIdx <= j);                           // ties resolve to the earliest
    }
  }
  assert(checks > 1000000);
}
