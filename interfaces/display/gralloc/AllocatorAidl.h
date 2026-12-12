// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <aidl/android/hardware/graphics/allocator/BnAllocator.h>

#include "QtiAllocator.h"

namespace sheng::graphics {

using QtiAllocator =
    vendor::qti::hardware::display::allocator::V4_0::implementation::QtiAllocator;

class AllocatorAidl final : public aidl::android::hardware::graphics::allocator::BnAllocator {
 public:
  explicit AllocatorAidl(android::sp<QtiAllocator> allocator);

  ndk::ScopedAStatus allocate(
      const std::vector<uint8_t>& descriptor, int32_t count,
      aidl::android::hardware::graphics::allocator::AllocationResult* out) override;

 private:
  const android::sp<QtiAllocator> allocator_;
};

}  // namespace sheng::graphics
