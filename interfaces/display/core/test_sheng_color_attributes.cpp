// Host check for the stock color-library ABI shim. The blob (libsdm-color.so, checked with
// llvm-objdump) loads the last 16 bytes of the resource block at attr+0x250 and memcpy()s the
// scalar block from attr+0x260, so its resource block ends at 0x260, not the source 0x268.
#include "sheng_color_attributes.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <new>

struct Native {
  unsigned char bytes[0x588];
};

static Native Pattern() {
  Native n;
  for (size_t i = 0; i < sizeof(n.bytes); ++i) n.bytes[i] = static_cast<unsigned char>(i * 7 + 3);
  return n;
}

int main() {
  using Shim = sheng::StockColorAttributes<Native>;
  const Native src = Pattern();
  unsigned char restored[sizeof(Native)];
  {
    Shim shim(src);
    const unsigned char *s = src.bytes;
    const unsigned char *g = shim.get().bytes;
    // Resource block and its prefix are untouched.
    assert(std::memcmp(g, s, 0x260) == 0);
    // Stock layout: source bytes 0x268.. appear at 0x260.., the 8 removed bytes are gone.
    assert(std::memcmp(g + 0x260, s + 0x268, Shim::kStockBytes - 0x260) == 0);
    // The blob's ColorManager::Init reads dpps_intf at +0x570 (8 bytes) and max_brightness at
    // +0x578 (u32, converted to float). Upstream PPHWAttributes (color_params.h) puts version
    // at 0x550 (9 x u32), dpps_intf at 0x578 and max_brightness at 0x580, size 0x588, so the
    // stock offsets are the source offsets minus 8, as the shim produces.
    assert(std::memcmp(g + 0x570, s + 0x578, 8) == 0);
    assert(std::memcmp(g + 0x578, s + 0x580, 4) == 0);
    // The original is never modified.
    assert(std::memcmp(src.bytes, Pattern().bytes, sizeof(Native)) == 0);
  }
  // Round trip: construct and destroy over an object we can inspect afterwards.
  alignas(Shim) unsigned char buf[sizeof(Shim)];
  Shim *shim = new (buf) Shim(src);
  // storage_ is the first member; compact form is live while the shim exists.
  assert(std::memcmp(&shim->get(), src.bytes, 0x260) == 0);
  unsigned char *raw = reinterpret_cast<unsigned char *>(buf);
  shim->~Shim();
  std::memcpy(restored, raw, sizeof(restored));
  assert(std::memcmp(restored, src.bytes, sizeof(restored)) == 0);
  return 0;
}
