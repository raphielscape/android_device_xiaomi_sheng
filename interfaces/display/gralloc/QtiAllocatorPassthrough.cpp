// SPDX-License-Identifier: Apache-2.0
#include <aidl/android/hardware/graphics/allocator/AllocationError.h>
#include <aidl/android/hardware/graphics/allocator/AllocationResult.h>
#include <aidl/android/hardware/graphics/allocator/BpAllocator.h>
#include <aidlcommonsupport/NativeHandle.h>
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <cutils/native_handle.h>
#include <log/log.h>
#include <vendor/qti/hardware/display/allocator/4.0/IQtiAllocator.h>

#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace {

using aidl::android::hardware::graphics::allocator::AllocationError;
using aidl::android::hardware::graphics::allocator::AllocationResult;
using aidl::android::hardware::graphics::allocator::BpAllocator;
// Inside a class that derives from IQtiAllocator, the name IAllocator finds the
// HIDL allocator@4.0 base class first, so the AIDL interface needs its own name.
using AidlAllocator = aidl::android::hardware::graphics::allocator::IAllocator;
using android::hardware::Return;
using android::hardware::Void;
using android::hardware::hidl_handle;
using android::hardware::hidl_vec;
using HidlError = android::hardware::graphics::mapper::V4_0::Error;
using vendor::qti::hardware::display::allocator::V4_0::IQtiAllocator;

HidlError mapStatus(const ndk::ScopedAStatus& status) {
  if (status.isOk()) return HidlError::NONE;
  if (status.getExceptionCode() != EX_SERVICE_SPECIFIC) return HidlError::NO_RESOURCES;
  switch (static_cast<AllocationError>(status.getServiceSpecificError())) {
    case AllocationError::BAD_DESCRIPTOR:
      return HidlError::BAD_DESCRIPTOR;
    case AllocationError::UNSUPPORTED:
      return HidlError::UNSUPPORTED;
    default:
      return HidlError::NO_RESOURCES;
  }
}

class QtiAllocatorPassthrough final : public IQtiAllocator {
 public:
  Return<void> allocate(const hidl_vec<uint8_t>& descriptor, uint32_t count,
                        allocate_cb hidl_cb) override {
    if (count > static_cast<uint32_t>(std::numeric_limits<int32_t>::max())) {
      hidl_cb(HidlError::NO_RESOURCES, 0, hidl_vec<hidl_handle>());
      return Void();
    }

    auto allocator = getAidlAllocator();
    if (!allocator) {
      hidl_cb(HidlError::NO_RESOURCES, 0, hidl_vec<hidl_handle>());
      return Void();
    }

    std::vector<uint8_t> raw_desc(descriptor.begin(), descriptor.end());
    AllocationResult result;
    const auto status = allocator->allocate(raw_desc, static_cast<int32_t>(count), &result);
    const HidlError err = mapStatus(status);
    if (err != HidlError::NONE) {
      hidl_cb(err, 0, hidl_vec<hidl_handle>());
      return Void();
    }

    std::vector<native_handle_t*> wrappers;
    std::vector<hidl_handle> handles;
    wrappers.reserve(result.buffers.size());
    handles.reserve(result.buffers.size());
    for (const auto& buf : result.buffers) {
      native_handle_t* h = android::makeFromAidl(buf);
      if (h == nullptr) {
        for (native_handle_t* w : wrappers) native_handle_delete(w);
        hidl_cb(HidlError::NO_RESOURCES, 0, hidl_vec<hidl_handle>());
        return Void();
      }
      wrappers.push_back(h);
      handles.emplace_back(hidl_handle(h));
    }

    hidl_vec<hidl_handle> hidl_buffers;
    hidl_buffers.setToExternal(handles.data(), handles.size());
    hidl_cb(HidlError::NONE, static_cast<uint32_t>(result.stride), hidl_buffers);

    for (native_handle_t* w : wrappers) {
      native_handle_delete(w);
    }
    return Void();
  }

 private:
  std::shared_ptr<AidlAllocator> getAidlAllocator() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (allocator_ && AIBinder_isAlive(allocator_->asBinder().get())) {
      return allocator_;
    }
    const std::string instance = std::string(AidlAllocator::descriptor) + "/default";
    ndk::SpAIBinder binder(AServiceManager_waitForService(instance.c_str()));
    if (binder.get() == nullptr) {
      ALOGE("Cannot connect to %s", instance.c_str());
      allocator_.reset();
      return nullptr;
    }
    allocator_ = ndk::SharedRefBase::make<BpAllocator>(binder);
    return allocator_;
  }

  std::mutex mutex_;
  std::shared_ptr<AidlAllocator> allocator_;
};

}  // namespace

extern "C" IQtiAllocator* HIDL_FETCH_IQtiAllocator(const char* /*name*/) {
  return new QtiAllocatorPassthrough();
}
