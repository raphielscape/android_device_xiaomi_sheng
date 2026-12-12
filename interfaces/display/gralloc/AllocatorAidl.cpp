// SPDX-License-Identifier: Apache-2.0
#include "AllocatorAidl.h"

#include <aidl/android/hardware/graphics/allocator/AllocationError.h>
#include <aidlcommonsupport/NativeHandle.h>

#include <limits>
#include <utility>

namespace sheng::graphics {
namespace {
using aidl::android::hardware::graphics::allocator::AllocationError;
using aidl::android::hardware::graphics::allocator::AllocationResult;
using android::hardware::graphics::mapper::V4_0::Error;
using android::hardware::hidl_handle;
using android::hardware::hidl_vec;
using ndk::ScopedAStatus;

// Bound peer-controlled allocation work before the QTI implementation reserves a vector.
constexpr int32_t kMaxBufferCount = 1024;

ScopedAStatus fail(AllocationError error) {
  return ScopedAStatus::fromServiceSpecificError(static_cast<int32_t>(error));
}
}  // namespace

AllocatorAidl::AllocatorAidl(android::sp<QtiAllocator> allocator)
    : allocator_(std::move(allocator)) {}

ScopedAStatus AllocatorAidl::allocate(const std::vector<uint8_t>& descriptor, int32_t count,
                                      AllocationResult* out) {
  *out = {};
  if (descriptor.empty() || count < 0) return fail(AllocationError::BAD_DESCRIPTOR);
  if (count > kMaxBufferCount) return fail(AllocationError::NO_RESOURCES);

  hidl_vec<uint8_t> input;
  input.setToExternal(const_cast<uint8_t*>(descriptor.data()), descriptor.size());

  // QtiAllocator invokes this callback synchronously, then releases its handles.
  // Duplicate each handle inside the callback; only publish a complete result.
  AllocationResult result;
  auto status = fail(AllocationError::NO_RESOURCES);
  const auto transport = allocator_->allocate(
      input, static_cast<uint32_t>(count),
      [&](Error error, uint32_t stride, const hidl_vec<hidl_handle>& buffers) {
        switch (error) {
          case Error::NONE:
            break;
          case Error::BAD_DESCRIPTOR:
            status = fail(AllocationError::BAD_DESCRIPTOR);
            return;
          case Error::UNSUPPORTED:
            status = fail(AllocationError::UNSUPPORTED);
            return;
          default:
            return;
        }
        if (buffers.size() != static_cast<size_t>(count) ||
            stride > std::numeric_limits<int32_t>::max()) {
          return;
        }
        result.buffers.reserve(buffers.size());
        for (const auto& buffer : buffers) {
          const native_handle_t* handle = buffer.getNativeHandle();
          if (handle == nullptr) return;
          auto copy = android::dupToAidl(handle);
          for (const auto& fd : copy.fds) {
            if (fd.get() < 0) return;
          }
          result.buffers.emplace_back(std::move(copy));
        }
        result.stride = static_cast<int32_t>(stride);
        status = ScopedAStatus::ok();
      });
  if (!transport.isOk()) return fail(AllocationError::NO_RESOURCES);
  if (status.isOk()) *out = std::move(result);
  return status;
}

}  // namespace sheng::graphics
