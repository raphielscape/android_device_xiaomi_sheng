// SPDX-License-Identifier: Apache-2.0
// Exhaustive check of the client-composition fallback helpers (client_composition_range.h).
// hwc_display.cpp builds the input vector in the same order as layer_stack_.layers (one entry per
// layer_set_ entry, no early exit) and indexes layer_stack_.layers.at(i), so every returned index
// must be in range. Layers are every combination of {client, blends, protected} up to length 6.
#include "client_composition_range.h"

#include <algorithm>
#include <cassert>
#include <cstdio>

using namespace sdm;

static long checks;
#define CHECK(c) do { ++checks; assert(c); } while (0)

static void checkPromotions(const std::vector<ClientCompositionLayer> &in,
                            const std::vector<size_t> &out, size_t lo, size_t hi,
                            bool anyProtectedBlocks = true) {
  size_t prev = 0;
  bool first = true;
  for (size_t i : out) {
    CHECK(i < in.size());                  // .at() cannot throw
    CHECK(!in[i].client);                  // only hardware layers are promoted
    CHECK(i >= lo && i <= hi);             // inside the affected interval
    CHECK(first || i > prev);              // strictly increasing, no duplicates
    prev = i; first = false;
  }
  // Never move protected content into the client target. Toast and translucent refuse any
  // protected layer in the interval; the interior helper refuses protected hardware layers only.
  if (!out.empty())
    for (size_t i = lo; i <= hi; ++i)
      CHECK(!in[i].protected_content || (!anyProtectedBlocks && in[i].client));
}

int main() {
  for (int n = 0; n <= 6; ++n) {
    long total = 1; for (int i = 0; i < n; ++i) total *= 8;
    for (long code = 0; code < total; ++code) {
      std::vector<ClientCompositionLayer> in;
      long c = code;
      for (int i = 0; i < n; ++i, c /= 8)
        in.push_back({bool(c & 1), bool(c & 2), bool(c & 4)});

      // Translucent: interval [first client, last blending-or-client layer].
      size_t first = in.size(), last = 0;
      for (size_t i = 0; i < in.size(); ++i) {
        if (in[i].client && first == in.size()) first = i;
        if (in[i].blends || in[i].client) last = i;
      }
      auto t = TranslucentClientCompositionPromotions(in);
      if (first >= last) CHECK(t.empty()); else checkPromotions(in, t, first, last);
      // Stability: after promotion the same input must yield no further promotions.
      auto promoted = in;
      for (size_t i : t) promoted[i].client = true;
      CHECK(TranslucentClientCompositionPromotions(promoted).empty());

      // Toast: every position, interval [0, toast].
      for (size_t toast = 0; toast <= in.size() + 1; ++toast) {
        auto r = ToastClientCompositionPromotions(in, toast);
        if (toast >= in.size()) { CHECK(r.empty()); continue; }
        checkPromotions(in, r, 0, toast);
        auto p2 = in;
        for (size_t i : r) p2[i].client = true;
        CHECK(ToastClientCompositionPromotions(p2, toast).empty());
      }

      // Interior promotion helper (client interval, exclusive of its ends).
      auto k = ClientCompositionPromotions(in);
      if (!k.empty()) {
        size_t f = in.size(), l = 0;
        for (size_t i = 0; i < in.size(); ++i) if (in[i].client) { if (f == in.size()) f = i; l = i; }
        checkPromotions(in, k, f + 1, l - 1, false);  // unused in production
      }
    }
  }

  // Mixed dataspace: protected content anywhere disables the fallback; the condition needs two
  // distinct non-zero dataspaces, YUV layers counting as full range, and one blending
  // layer; layer order does not matter. The set covers unspecified, range-only, and two standards
  // each in full and limited range, on RGB and YUV layers.
  const int32_t kFull = 1 << 27, kLimited = 2 << 27, kStd709 = 1 << 16, kStdP3 = 10 << 16;
  const int32_t spaces[] = {0, kFull, kStd709 | kFull, kStd709 | kLimited, kStdP3 | kFull,
                            kStdP3 | kLimited};
  const int kSpaces = sizeof(spaces) / sizeof(spaces[0]), kCodes = kSpaces * 8;
  for (int n = 0; n <= 4; ++n) {
    long total = 1; for (int i = 0; i < n; ++i) total *= kCodes;
    for (long code = 0; code < total; ++code) {
      std::vector<DisplayCompositionInput> in;
      long c = code;
      for (int i = 0; i < n; ++i, c /= kCodes)
        in.push_back({spaces[c % kSpaces], bool((c / kSpaces) & 1), bool((c / kSpaces) & 2),
                      bool((c / kSpaces) & 4)});
      bool prot = false, blend = false; int32_t a = 0; bool mixed = false;
      for (auto &l : in) {
        prot |= l.protected_content; blend |= l.blends;
        // Independent model: a YUV layer with a range bit set is converted to full range.
        const int32_t d = (l.yuv && (l.dataspace & (7 << 27))) ? (l.dataspace & ~(7 << 27)) | (1 << 27)
                                                               : l.dataspace;
        if (d) { if (!a) a = d; mixed |= d != a; }
      }
      CHECK(NeedsMixedDataspaceClientComposition(in) == (!prot && mixed && blend));
      auto rev = in; std::reverse(rev.begin(), rev.end());
      CHECK(NeedsMixedDataspaceClientComposition(rev) == NeedsMixedDataspaceClientComposition(in));
    }
  }

  // Traced stacks. YouTube: opaque limited-range BT.709 video (0x10810000) under the full-range
  // sRGB app window and two blending screen-decoration layers (0x08810000) stays on hardware.
  CHECK(!NeedsMixedDataspaceClientComposition({{0x10810000, false, false, true},
                                               {0x08810000, true, false, false},
                                               {0x08810000, true, false, false},
                                               {0x08810000, true, false, false}}));
  // A translucent Display-P3 layer (0x09c60000) over sRGB still takes the fallback.
  CHECK(NeedsMixedDataspaceClientComposition({{0x08810000, false, false, false},
                                              {0x09c60000, true, false, false}}));
  // An RGB layer gets no range conversion, so limited-range RGB under full-range RGB does too.
  CHECK(NeedsMixedDataspaceClientComposition({{0x10810000, false, false, false},
                                              {0x08810000, true, false, false}}));

  // Toast names: only the two OEM prefixes, and short names must not throw.
  CHECK(IsToastCompositionLayer("VRI[Toast]#12"));
  CHECK(IsToastCompositionLayer("VRI-Toast"));
  CHECK(!IsToastCompositionLayer("VRI[Toas"));
  CHECK(!IsToastCompositionLayer(""));
  CHECK(!IsToastCompositionLayer("Toast"));
  printf("client_composition_range passed %ld checks\n", checks);
  return 0;
}
