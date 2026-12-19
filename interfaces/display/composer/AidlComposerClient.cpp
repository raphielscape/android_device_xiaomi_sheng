/*
 * Copyright 2022 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * Copyright (c) 2022-2023 Qualcomm Innovation Center, Inc. All rights reserved.
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#include "AidlComposerClient.h"

#include <android/binder_ibinder_platform.h>
#include <cutils/properties.h>
#include <sync/sync.h>
#include <utils/Timers.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>

namespace aidl::vendor::qti::hardware::display::composer3 {
namespace {

inline ScopedAStatus toBinderStatus(int32_t error) {
  return error == HWC2_ERROR_NONE ? ScopedAStatus::ok()
                                  : ScopedAStatus::fromServiceSpecificError(error);
}

// SurfaceFlinger asks an AIDL composer for the panel mounting and ignores
// ro.surface_flinger.primary_display_orientation, which only a HIDL composer
// leaves in effect. Report that property so both composers agree.
Transform primaryDisplayMounting() {
  char value[PROPERTY_VALUE_MAX] = {};
  property_get("ro.surface_flinger.primary_display_orientation", value, "");
  if (strcmp(value, "ORIENTATION_90") == 0) return Transform::ROT_90;
  if (strcmp(value, "ORIENTATION_180") == 0) return Transform::ROT_180;
  if (strcmp(value, "ORIENTATION_270") == 0) return Transform::ROT_270;
  return Transform::NONE;
}

bool isIdentityColorMatrix(const std::vector<float> &matrix) {
  if (matrix.size() != 16) return false;
  for (int row = 0; row < 4; ++row) {
    for (int col = 0; col < 4; ++col) {
      const float expected = (row == col) ? 1.0f : 0.0f;
      if (matrix[row * 4 + col] != expected) return false;
    }
  }
  return true;
}

std::vector<hwc_rect_t> extractRects(const std::vector<Rect> &input) {
  std::vector<hwc_rect_t> rects;
  rects.reserve(input.size());
  for (const auto &r : input) {
    rects.push_back(hwc_rect_t{r.left, r.top, r.right, r.bottom});
  }
  return rects;
}

std::vector<hwc_rect_t> extractRects(const std::vector<std::optional<Rect>> &input) {
  std::vector<hwc_rect_t> rects;
  rects.reserve(input.size());
  for (const auto &r : input) {
    if (r.has_value()) {
      rects.push_back(hwc_rect_t{r->left, r->top, r->right, r->bottom});
    }
  }
  return rects;
}

}  // namespace

static ComposerHandleImporter mHandleImporter;

BufferCacheEntry::BufferCacheEntry() : mHandle(nullptr) {}

BufferCacheEntry::BufferCacheEntry(BufferCacheEntry &&other) noexcept {
  mHandle = other.mHandle;
  other.mHandle = nullptr;
}

BufferCacheEntry &BufferCacheEntry::operator=(buffer_handle_t handle) {
  clear();
  mHandle = handle;
  return *this;
}

BufferCacheEntry::~BufferCacheEntry() { clear(); }

void BufferCacheEntry::clear() {
  if (mHandle) {
    mHandleImporter.freeBuffer(mHandle);
    mHandle = nullptr;
  }
}

bool AidlComposerClient::init() {
  hwc_session_ = HWCSession::GetInstance();
  mHandleImporter.initialize();

  mCommandEngine = std::make_unique<CommandEngine>(*this);
  if (!mCommandEngine || !mCommandEngine->init()) {
    mCommandEngine.reset();
    return false;
  }
  return true;
}

AidlComposerClient::~AidlComposerClient() {
  ALOGW("%s: Destroying composer client", __FUNCTION__);

  EnableCallback(false);

  for (const auto &dpy : mDisplayData) {
    ALOGW("%s: Destroying client resources for display %" PRIu64, __FUNCTION__, dpy.first);

    for (const auto &ly : dpy.second.Layers) {
      hwc_session_->DestroyLayer(dpy.first, ly.first);
    }

    if (dpy.second.IsVirtual) {
      hwc_session_->DestroyVirtualDisplay(dpy.first);
    } else {
      ALOGW("%s: Performing a final presentDisplay", __FUNCTION__);
      mCommandEngine->validateDisplay(static_cast<int64_t>(dpy.first));
      hwc_session_->AcceptDisplayChanges(dpy.first);
      shared_ptr<Fence> presentFence = nullptr;
      mCommandEngine->presentDisplay(static_cast<int64_t>(dpy.first), &presentFence);
    }
  }

  mDisplayData.clear();
  mHandleImporter.cleanup();

  if (mOnClientDestroyed) {
    mOnClientDestroyed();
  }

  ALOGW("%s: Removed composer client", __FUNCTION__);
}

void AidlComposerClient::EnableCallback(bool enable) {
  if (enable) {
    hwc_session_->RegisterCallback(HWC2_CALLBACK_HOTPLUG, this,
                                   reinterpret_cast<hwc2_function_pointer_t>(OnHotplug));
    hwc_session_->RegisterCallback(HWC2_CALLBACK_REFRESH, this,
                                   reinterpret_cast<hwc2_function_pointer_t>(OnRefresh));
    hwc_session_->RegisterCallback(HWC2_CALLBACK_VSYNC_2_4, this,
                                   reinterpret_cast<hwc2_function_pointer_t>(OnVsync_2_4));
    hwc_session_->RegisterCallback(
        HWC2_CALLBACK_VSYNC_PERIOD_TIMING_CHANGED, this,
        reinterpret_cast<hwc2_function_pointer_t>(OnVsyncPeriodTimingChanged));
    hwc_session_->RegisterCallback(HWC2_CALLBACK_SEAMLESS_POSSIBLE, this,
                                   reinterpret_cast<hwc2_function_pointer_t>(OnSeamlessPossible));
  } else {
    hwc_session_->RegisterCallback(HWC2_CALLBACK_HOTPLUG, this, nullptr);
    hwc_session_->RegisterCallback(HWC2_CALLBACK_REFRESH, this, nullptr);
    hwc_session_->RegisterCallback(HWC2_CALLBACK_VSYNC_2_4, this, nullptr);
    hwc_session_->RegisterCallback(HWC2_CALLBACK_VSYNC_PERIOD_TIMING_CHANGED, this, nullptr);
    hwc_session_->RegisterCallback(HWC2_CALLBACK_SEAMLESS_POSSIBLE, this, nullptr);
  }
}

ScopedAStatus AidlComposerClient::createLayer(int64_t in_display, int32_t in_buffer_slot_count,
                                              int64_t *aidl_return) {
  if (in_display < 0 || in_buffer_slot_count < 0) {
    return toBinderStatus(in_display < 0 ? HWC2_ERROR_BAD_DISPLAY : HWC2_ERROR_BAD_PARAMETER);
  }
  hwc2_layer_t layer = 0;
  auto error = hwc_session_->CreateLayer(static_cast<hwc2_display_t>(in_display), &layer);
  if (error == HWC2_ERROR_NONE) {
    std::lock_guard<std::mutex> lock(m_display_data_mutex_);
    auto dpy = mDisplayData.find(static_cast<hwc2_display_t>(in_display));
    if (dpy != mDisplayData.end()) {
      auto ly = dpy->second.Layers.emplace(layer, LayerBuffers()).first;
      ly->second.Buffers.resize(static_cast<size_t>(in_buffer_slot_count));
      *aidl_return = static_cast<int64_t>(layer);
    } else {
      hwc_session_->DestroyLayer(static_cast<hwc2_display_t>(in_display), layer);
      error = HWC2_ERROR_BAD_DISPLAY;
    }
  }
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::createVirtualDisplay(int32_t in_width, int32_t in_height,
                                                       PixelFormat in_format_hint,
                                                       int32_t in_output_buffer_slot_count,
                                                       VirtualDisplay *aidl_return) {
  if (in_width <= 0 || in_height <= 0 || in_output_buffer_slot_count < 0) {
    return toBinderStatus(HWC2_ERROR_BAD_PARAMETER);
  }
  int32_t format = static_cast<int32_t>(in_format_hint);
  hwc2_display_t display = 0;
  auto error = hwc_session_->CreateVirtualDisplay(static_cast<uint32_t>(in_width),
                                                  static_cast<uint32_t>(in_height),
                                                  &format, &display);
  if (error == HWC2_ERROR_NONE) {
    std::lock_guard<std::mutex> lock(m_display_data_mutex_);
    auto dpy = mDisplayData.emplace(display, DisplayData(true)).first;
    dpy->second.OutputBuffers.resize(static_cast<size_t>(in_output_buffer_slot_count));
    aidl_return->display = static_cast<int64_t>(display);
    aidl_return->format = static_cast<PixelFormat>(format);
  }
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::destroyLayer(int64_t in_display, int64_t in_layer) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  auto error = hwc_session_->DestroyLayer(static_cast<hwc2_display_t>(in_display),
                                          static_cast<hwc2_layer_t>(in_layer));
  if (error == HWC2_ERROR_NONE) {
    std::lock_guard<std::mutex> lock(m_display_data_mutex_);
    auto dpy = mDisplayData.find(static_cast<hwc2_display_t>(in_display));
    if (dpy != mDisplayData.end()) {
      dpy->second.Layers.erase(static_cast<hwc2_layer_t>(in_layer));
    }
  }
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::destroyVirtualDisplay(int64_t in_display) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  auto error = hwc_session_->DestroyVirtualDisplay(static_cast<hwc2_display_t>(in_display));
  if (error == HWC2_ERROR_NONE) {
    std::lock_guard<std::mutex> lock(m_display_data_mutex_);
    mDisplayData.erase(static_cast<hwc2_display_t>(in_display));
  }
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::executeCommands(const std::vector<DisplayCommand> &in_commands,
                                                  std::vector<CommandResultPayload> *aidl_return) {
  std::lock_guard<std::mutex> lock(m_command_mutex_);
  std::lock_guard<std::mutex> hwc_lock(hwc_session_->command_seq_mutex_);
  int32_t error = mCommandEngine->execute(in_commands, aidl_return);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getActiveConfig(int64_t in_display, int32_t *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  hwc2_config_t config = 0;
  auto error = hwc_session_->GetActiveConfig(static_cast<hwc2_display_t>(in_display), &config);
  *aidl_return = static_cast<int32_t>(config);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getColorModes(int64_t in_display,
                                                std::vector<ColorMode> *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  uint32_t count = 0;
  auto error = hwc_session_->GetColorModes(static_cast<hwc2_display_t>(in_display), &count, nullptr);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  aidl_return->resize(count);
  error = hwc_session_->GetColorModes(
      static_cast<hwc2_display_t>(in_display), &count,
      reinterpret_cast<std::underlying_type_t<ColorMode> *>(aidl_return->data()));
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getDataspaceSaturationMatrix(Dataspace in_dataspace,
                                                               std::vector<float> *aidl_return) {
  if (in_dataspace != Dataspace::SRGB_LINEAR) {
    return toBinderStatus(HWC2_ERROR_BAD_PARAMETER);
  }
  aidl_return->resize(sdm::kDataspaceSaturationMatrixCount);
  auto error = hwc_session_->GetDataspaceSaturationMatrix(static_cast<int32_t>(in_dataspace),
                                                          aidl_return->data());
  if (error != HWC2_ERROR_NONE) {
    *aidl_return = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
  }
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::getDisplayAttribute(int64_t in_display, int32_t in_config,
                                                      DisplayAttribute in_attribute,
                                                      int32_t *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  // AIDL DisplayAttribute and HIDL 2.4 Attribute use the same values, including
  // CONFIG_GROUP = 7; convert through the underlying value.
  auto error = hwc_session_->GetDisplayAttribute(
      static_cast<hwc2_display_t>(in_display), static_cast<hwc2_config_t>(in_config),
      static_cast<HwcAttribute>(static_cast<int32_t>(in_attribute)), aidl_return);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getDisplayCapabilities(
    int64_t in_display, std::vector<DisplayCapability> *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  {
    std::lock_guard<std::mutex> lock(m_display_data_mutex_);
    if (mDisplayData.find(static_cast<hwc2_display_t>(in_display)) == mDisplayData.end()) {
      return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
    }
  }

  ::android::hardware::hidl_vec<HwcDisplayCapability> hwc_caps;
  auto error = hwc_session_->GetDisplayCapabilities(static_cast<hwc2_display_t>(in_display),
                                                   &hwc_caps);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }

  aidl_return->clear();
  for (const auto cap : hwc_caps) {
    // HIDL 2.4 DisplayCapability values are a prefix of the AIDL values.
    aidl_return->push_back(static_cast<DisplayCapability>(static_cast<int32_t>(cap)));
  }
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::getDisplayConfigs(int64_t in_display,
                                                    std::vector<int32_t> *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  uint32_t count = 0;
  auto error =
      hwc_session_->GetDisplayConfigs(static_cast<hwc2_display_t>(in_display), &count, nullptr);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  aidl_return->resize(count);
  error = hwc_session_->GetDisplayConfigs(static_cast<hwc2_display_t>(in_display), &count,
                                          reinterpret_cast<hwc2_config_t *>(aidl_return->data()));
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getDisplayConnectionType(int64_t in_display,
                                                           DisplayConnectionType *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  HwcDisplayConnectionType type = HwcDisplayConnectionType::INTERNAL;
  auto error =
      hwc_session_->GetDisplayConnectionType(static_cast<hwc2_display_t>(in_display), &type);
  // HIDL 2.4 and AIDL DisplayConnectionType both use INTERNAL = 0, EXTERNAL = 1.
  *aidl_return = static_cast<DisplayConnectionType>(static_cast<int32_t>(type));
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getDisplayIdentificationData(int64_t in_display,
                                                               DisplayIdentification *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  uint8_t port = 0;
  uint32_t size = 0;
  auto error = hwc_session_->GetDisplayIdentificationData(
      static_cast<hwc2_display_t>(in_display), &port, &size, nullptr);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  aidl_return->data.resize(size);
  error = hwc_session_->GetDisplayIdentificationData(
      static_cast<hwc2_display_t>(in_display), &port, &size, aidl_return->data.data());
  aidl_return->port = static_cast<int8_t>(port);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getDisplayName(int64_t in_display, std::string *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  uint32_t count = 0;
  auto error = hwc_session_->GetDisplayName(static_cast<hwc2_display_t>(in_display), &count, nullptr);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  std::vector<char> name(count + 1);
  error = hwc_session_->GetDisplayName(static_cast<hwc2_display_t>(in_display), &count, name.data());
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  aidl_return->assign(name.data(), count);
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::getDisplayVsyncPeriod(int64_t in_display, int32_t *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  VsyncPeriodNanos vsync_period = 0;
  auto error = hwc_session_->GetDisplayVsyncPeriod(static_cast<hwc2_display_t>(in_display),
                                                   &vsync_period);
  *aidl_return = static_cast<int32_t>(vsync_period);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getDisplayedContentSample(int64_t /*in_display*/,
                                                            int64_t /*in_max_frames*/,
                                                            int64_t /*in_timestamp*/,
                                                            DisplayContentSample * /*aidl_return*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::getDisplayedContentSamplingAttributes(
    int64_t /*in_display*/, DisplayContentSamplingAttributes * /*aidl_return*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::getDisplayPhysicalOrientation(int64_t in_display,
                                                                Transform *aidl_return) {
  std::lock_guard<std::mutex> lock(m_display_data_mutex_);
  if (in_display < 0 ||
      mDisplayData.find(static_cast<hwc2_display_t>(in_display)) == mDisplayData.end()) {
    return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  }
  *aidl_return = in_display == HWC_DISPLAY_PRIMARY ? primaryDisplayMounting() : Transform::NONE;
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::getHdrCapabilities(int64_t in_display,
                                                     HdrCapabilities *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  uint32_t count = 0;
  auto error = hwc_session_->GetHdrCapabilities(
      static_cast<hwc2_display_t>(in_display), &count, nullptr, &aidl_return->maxLuminance,
      &aidl_return->maxAverageLuminance, &aidl_return->minLuminance);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  aidl_return->types.resize(count);
  error = hwc_session_->GetHdrCapabilities(
      static_cast<hwc2_display_t>(in_display), &count,
      reinterpret_cast<std::underlying_type_t<Hdr> *>(aidl_return->types.data()),
      &aidl_return->maxLuminance, &aidl_return->maxAverageLuminance, &aidl_return->minLuminance);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getMaxVirtualDisplayCount(int32_t *aidl_return) {
  *aidl_return = static_cast<int32_t>(hwc_session_->GetMaxVirtualDisplayCount());
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::getOverlaySupport(OverlayProperties *aidl_return) {
  aidl_return->combinations.clear();
  aidl_return->supportMixedColorSpaces = false;
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::getHdrConversionCapabilities(
    std::vector<HdrConversionCapability> *aidl_return) {
  aidl_return->clear();
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::setHdrConversionStrategy(
    const HdrConversionStrategy & /*in_conversionStrategy*/, Hdr * /*aidl_return*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::setRefreshRateChangedCallbackDebugEnabled(int64_t /*in_display*/,
                                                                            bool /*in_enabled*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::getPerFrameMetadataKeys(
    int64_t in_display, std::vector<PerFrameMetadataKey> *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  uint32_t count = 0;
  auto error = hwc_session_->GetPerFrameMetadataKeys(static_cast<hwc2_display_t>(in_display),
                                                     &count, nullptr);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  aidl_return->resize(count);
  error = hwc_session_->GetPerFrameMetadataKeys(
      static_cast<hwc2_display_t>(in_display), &count,
      reinterpret_cast<std::underlying_type_t<PerFrameMetadataKey> *>(aidl_return->data()));
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getReadbackBufferAttributes(
    int64_t in_display, ReadbackBufferAttributes *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  int32_t format = -1;
  int32_t dataspace = -1;
  auto error = hwc_session_->GetReadbackBufferAttributes(static_cast<hwc2_display_t>(in_display),
                                                         &format, &dataspace);
  if (error != HWC2_ERROR_NONE) {
    format = -1;
    dataspace = -1;
  }
  aidl_return->format = static_cast<PixelFormat>(format);
  aidl_return->dataspace = static_cast<Dataspace>(dataspace);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getReadbackBufferFence(int64_t in_display,
                                                         ::ndk::ScopedFileDescriptor *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  shared_ptr<Fence> fence = nullptr;
  auto error =
      hwc_session_->GetReadbackBufferFence(static_cast<hwc2_display_t>(in_display), &fence);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  *aidl_return = ::ndk::ScopedFileDescriptor(Fence::Dup(fence));
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::getRenderIntents(int64_t in_display, ColorMode in_mode,
                                                   std::vector<RenderIntent> *aidl_return) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  {
    std::lock_guard<std::mutex> lock(m_display_data_mutex_);
    if (mDisplayData.find(static_cast<hwc2_display_t>(in_display)) == mDisplayData.end()) {
      return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
    }
  }
  uint32_t count = 0;
  auto error = hwc_session_->GetRenderIntents(static_cast<hwc2_display_t>(in_display),
                                              static_cast<int32_t>(in_mode), &count, nullptr);
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }
  aidl_return->resize(count);
  error = hwc_session_->GetRenderIntents(
      static_cast<hwc2_display_t>(in_display), static_cast<int32_t>(in_mode), &count,
      reinterpret_cast<std::underlying_type_t<RenderIntent> *>(aidl_return->data()));
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::getSupportedContentTypes(int64_t in_display,
                                                           std::vector<ContentType> *aidl_return) {
  std::lock_guard<std::mutex> lock(m_display_data_mutex_);
  if (in_display < 0 ||
      mDisplayData.find(static_cast<hwc2_display_t>(in_display)) == mDisplayData.end()) {
    return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  }
  aidl_return->clear();
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::getDisplayDecorationSupport(
    int64_t in_display, std::optional<DisplayDecorationSupport> *aidl_return) {
  std::lock_guard<std::mutex> lock(m_display_data_mutex_);
  if (in_display < 0 ||
      mDisplayData.find(static_cast<hwc2_display_t>(in_display)) == mDisplayData.end()) {
    return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  }
  *aidl_return = std::nullopt;
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::registerCallback(
    const std::shared_ptr<IComposerCallback> &in_callback) {
  callback_ = in_callback;
  EnableCallback(in_callback != nullptr);
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::setActiveConfig(int64_t in_display, int32_t in_config) {
  if (in_display < 0 || in_config < 0) {
    return toBinderStatus(in_display < 0 ? HWC2_ERROR_BAD_DISPLAY : HWC2_ERROR_BAD_CONFIG);
  }
  auto error = hwc_session_->SetActiveConfig(static_cast<hwc2_display_t>(in_display),
                                             static_cast<hwc2_config_t>(in_config));
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::setActiveConfigWithConstraints(
    int64_t in_display, int32_t in_config,
    const VsyncPeriodChangeConstraints &in_vsync_period_change_constraints,
    VsyncPeriodChangeTimeline *aidl_return) {
  if (in_display < 0 || in_config < 0) {
    return toBinderStatus(in_display < 0 ? HWC2_ERROR_BAD_DISPLAY : HWC2_ERROR_BAD_CONFIG);
  }
  // The session takes the HIDL 2.4 types; the unqualified names are the AIDL types here.
  composer_V2_4::IComposerClient::VsyncPeriodChangeConstraints hwc_constraints{};
  hwc_constraints.desiredTimeNanos = in_vsync_period_change_constraints.desiredTimeNanos;
  hwc_constraints.seamlessRequired = in_vsync_period_change_constraints.seamlessRequired;

  composer_V2_4::VsyncPeriodChangeTimeline hwc_timeline{};
  hwc_timeline.newVsyncAppliedTimeNanos = systemTime();
  hwc_timeline.refreshRequired = false;
  hwc_timeline.refreshTimeNanos = 0;

  auto error = hwc_session_->SetActiveConfigWithConstraints(
      static_cast<hwc2_display_t>(in_display), static_cast<hwc2_config_t>(in_config),
      &hwc_constraints, &hwc_timeline);
  aidl_return->newVsyncAppliedTimeNanos = hwc_timeline.newVsyncAppliedTimeNanos;
  aidl_return->refreshRequired = hwc_timeline.refreshRequired;
  aidl_return->refreshTimeNanos = hwc_timeline.refreshTimeNanos;
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::setBootDisplayConfig(int64_t /*in_display*/,
                                                       int32_t /*in_config*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::clearBootDisplayConfig(int64_t /*in_display*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::getPreferredBootDisplayConfig(int64_t /*in_display*/,
                                                                int32_t * /*aidl_return*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::setAutoLowLatencyMode(int64_t in_display, bool /*in_on*/) {
  std::lock_guard<std::mutex> lock(m_display_data_mutex_);
  if (in_display < 0 ||
      mDisplayData.find(static_cast<hwc2_display_t>(in_display)) == mDisplayData.end()) {
    return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  }
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::setClientTargetSlotCount(int64_t in_display,
                                                           int32_t in_client_target_slot_count) {
  if (in_display < 0 || in_client_target_slot_count < 0) {
    return toBinderStatus(in_display < 0 ? HWC2_ERROR_BAD_DISPLAY : HWC2_ERROR_BAD_PARAMETER);
  }
  std::lock_guard<std::mutex> lock(m_display_data_mutex_);
  auto dpy = mDisplayData.find(static_cast<hwc2_display_t>(in_display));
  if (dpy == mDisplayData.end()) {
    return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  }
  dpy->second.ClientTargets.resize(static_cast<size_t>(in_client_target_slot_count));
  return ScopedAStatus::ok();
}

ScopedAStatus AidlComposerClient::setColorMode(int64_t in_display, ColorMode in_mode,
                                               RenderIntent in_intent) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  auto error = hwc_session_->SetColorModeWithRenderIntent(
      static_cast<hwc2_display_t>(in_display), static_cast<int32_t>(in_mode),
      static_cast<int32_t>(in_intent));
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::setContentType(int64_t in_display, ContentType in_type) {
  std::lock_guard<std::mutex> lock(m_display_data_mutex_);
  if (in_display < 0 ||
      mDisplayData.find(static_cast<hwc2_display_t>(in_display)) == mDisplayData.end()) {
    return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  }
  if (in_type == ContentType::NONE) {
    return ScopedAStatus::ok();
  }
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::setDisplayedContentSamplingEnabled(
    int64_t /*in_display*/, bool /*in_enable*/, FormatColorComponent /*in_component_mask*/,
    int64_t /*in_max_frames*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

ScopedAStatus AidlComposerClient::setPowerMode(int64_t in_display, PowerMode in_mode) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  // The display capabilities have no SUSPEND, so both suspend modes are not supported.
  if (in_mode == PowerMode::ON_SUSPEND || in_mode == PowerMode::DOZE_SUSPEND) {
    return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
  }
  auto error = hwc_session_->SetPowerMode(static_cast<hwc2_display_t>(in_display),
                                          static_cast<int32_t>(in_mode));
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::setReadbackBuffer(
    int64_t in_display, const NativeHandle &in_buffer,
    const ::ndk::ScopedFileDescriptor &in_release_fence) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  buffer_handle_t buffer = ::android::makeFromAidl(in_buffer);
  if (buffer == nullptr) return toBinderStatus(HWC2_ERROR_BAD_PARAMETER);

  auto &sfd = const_cast<::ndk::ScopedFileDescriptor &>(in_release_fence);
  int fd = sfd.get();
  if (fd >= 0) *sfd.getR() = -1;
  shared_ptr<Fence> fence = Fence::Create(fd, "read_back");

  const native_handle_t *readback_buffer = nullptr;
  auto error = getDisplayReadbackBuffer(in_display, buffer, &readback_buffer);
  native_handle_delete(const_cast<native_handle_t *>(buffer));
  if (error != HWC2_ERROR_NONE) {
    return toBinderStatus(error);
  }

  error = hwc_session_->SetReadbackBuffer(static_cast<hwc2_display_t>(in_display),
                                          readback_buffer, fence);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::setVsyncEnabled(int64_t in_display, bool in_enabled) {
  if (in_display < 0) return toBinderStatus(HWC2_ERROR_BAD_DISPLAY);
  auto error = hwc_session_->SetVsyncEnabled(static_cast<hwc2_display_t>(in_display),
                                             in_enabled ? HWC2_VSYNC_ENABLE : HWC2_VSYNC_DISABLE);
  return toBinderStatus(error);
}

ScopedAStatus AidlComposerClient::setIdleTimerEnabled(int64_t /*in_display*/,
                                                      int32_t /*in_timeout_ms*/) {
  return toBinderStatus(HWC2_ERROR_UNSUPPORTED);
}

void AidlComposerClient::OnHotplug(hwc2_callback_data_t callback_data, hwc2_display_t display,
                                   int32_t connected) {
  auto *client = reinterpret_cast<AidlComposerClient *>(callback_data);
  if (!client || !client->callback_) {
    ALOGW("%s: Callback not registered or SF is unavailable.", __FUNCTION__);
    return;
  }
  const bool is_connected = (connected == HWC2_CONNECTION_CONNECTED);
  if (is_connected) {
    std::lock_guard<std::mutex> lock_d(client->m_display_data_mutex_);
    client->mDisplayData.emplace(display, DisplayData(false));
  }

  client->callback_->onHotplug(static_cast<int64_t>(display), is_connected);

  if (!is_connected) {
    client->hwc_session_->Refresh(HWC_DISPLAY_PRIMARY);
    uint32_t vsync_period = 0;
    client->hwc_session_->GetVsyncPeriod(HWC_DISPLAY_PRIMARY, &vsync_period);
    usleep(vsync_period * 2 / 1000);

    std::lock_guard<std::mutex> lock(client->m_command_mutex_);
    std::lock_guard<std::mutex> lock_d(client->m_display_data_mutex_);
    client->mDisplayData.erase(display);
  }
}

void AidlComposerClient::OnRefresh(hwc2_callback_data_t callback_data, hwc2_display_t display) {
  auto *client = reinterpret_cast<AidlComposerClient *>(callback_data);
  if (!client || !client->callback_) {
    ALOGW("%s: Callback not registered or SF is unavailable.", __FUNCTION__);
    return;
  }
  client->callback_->onRefresh(static_cast<int64_t>(display));
}

void AidlComposerClient::OnSeamlessPossible(hwc2_callback_data_t callback_data,
                                            hwc2_display_t display) {
  auto *client = reinterpret_cast<AidlComposerClient *>(callback_data);
  if (!client || !client->callback_) {
    ALOGW("%s: Callback not registered or SF is unavailable.", __FUNCTION__);
    return;
  }
  client->callback_->onSeamlessPossible(static_cast<int64_t>(display));
}

void AidlComposerClient::OnVsync_2_4(hwc2_callback_data_t callback_data, hwc2_display_t display,
                                     int64_t timestamp, VsyncPeriodNanos period) {
  auto *client = reinterpret_cast<AidlComposerClient *>(callback_data);
  if (!client || !client->callback_) {
    ALOGW("%s: Callback not registered or SF is unavailable.", __FUNCTION__);
    return;
  }
  client->callback_->onVsync(static_cast<int64_t>(display), timestamp,
                             static_cast<int32_t>(period));
}

void AidlComposerClient::OnVsyncPeriodTimingChanged(
    hwc2_callback_data_t callback_data, hwc2_display_t display,
    hwc_vsync_period_change_timeline_t *updated_timeline) {
  auto *client = reinterpret_cast<AidlComposerClient *>(callback_data);
  if (!client || !client->callback_ || !updated_timeline) {
    ALOGW("%s: Callback not registered or SF is unavailable.", __FUNCTION__);
    return;
  }
  VsyncPeriodChangeTimeline timeline;
  timeline.newVsyncAppliedTimeNanos = updated_timeline->newVsyncAppliedTimeNanos;
  timeline.refreshRequired = static_cast<bool>(updated_timeline->refreshRequired);
  timeline.refreshTimeNanos = updated_timeline->refreshTimeNanos;
  client->callback_->onVsyncPeriodTimingChanged(static_cast<int64_t>(display), timeline);
}

int32_t AidlComposerClient::getDisplayReadbackBuffer(int64_t display,
                                                     const native_handle_t *rawHandle,
                                                     const native_handle_t **outHandle) {
  if (!mHandleImporter.importBuffer(rawHandle)) {
    ALOGE("%s: ImportBuffer failed.", __FUNCTION__);
    return HWC2_ERROR_NO_RESOURCES;
  }

  std::lock_guard<std::mutex> lock(m_display_data_mutex_);
  if (mDisplayData.find(static_cast<hwc2_display_t>(display)) == mDisplayData.end()) {
    mHandleImporter.freeBuffer(rawHandle);
    return HWC2_ERROR_BAD_DISPLAY;
  }

  *outHandle = rawHandle;
  return HWC2_ERROR_NONE;
}

bool AidlComposerClient::CommandEngine::init() {
  mWriter = std::make_unique<ComposerServiceWriter>();
  return mWriter != nullptr;
}

int32_t AidlComposerClient::CommandEngine::execute(const std::vector<DisplayCommand> &commands,
                                                   std::vector<CommandResultPayload> *result) {
  mCommandIndex = 0;

  for (const auto &displayCmd : commands) {
    ExecuteCommand(displayCmd.brightness, &CommandEngine::executeSetDisplayBrightness,
                   static_cast<uint64_t>(displayCmd.display), *displayCmd.brightness);
    for (const auto &layerCmd : displayCmd.layers) {
      ExecuteCommand(layerCmd.bufferSlotsToClear, &CommandEngine::executeClearLayerBufferSlots,
                     displayCmd.display, layerCmd.layer, *layerCmd.bufferSlotsToClear);
      ExecuteCommand(layerCmd.cursorPosition, &CommandEngine::executeSetLayerCursorPosition,
                     displayCmd.display, layerCmd.layer, *layerCmd.cursorPosition);
      ExecuteCommand(layerCmd.buffer, &CommandEngine::executeSetLayerBuffer, displayCmd.display,
                     layerCmd.layer, *layerCmd.buffer);
      ExecuteCommand(layerCmd.damage, &CommandEngine::executeSetLayerSurfaceDamage,
                     displayCmd.display, layerCmd.layer, *layerCmd.damage);
      ExecuteCommand(layerCmd.blendMode, &CommandEngine::executeSetLayerBlendMode,
                     displayCmd.display, layerCmd.layer, *layerCmd.blendMode);
      ExecuteCommand(layerCmd.composition, &CommandEngine::executeSetLayerComposition,
                     displayCmd.display, layerCmd.layer, *layerCmd.composition);
      ExecuteCommand(layerCmd.color, &CommandEngine::executeSetLayerColor, displayCmd.display,
                     layerCmd.layer, *layerCmd.color);
      ExecuteCommand(layerCmd.dataspace, &CommandEngine::executeSetLayerDataspace,
                     displayCmd.display, layerCmd.layer, *layerCmd.dataspace);
      ExecuteCommand(layerCmd.displayFrame, &CommandEngine::executeSetLayerDisplayFrame,
                     displayCmd.display, layerCmd.layer, *layerCmd.displayFrame);
      ExecuteCommand(layerCmd.planeAlpha, &CommandEngine::executeSetLayerPlaneAlpha,
                     displayCmd.display, layerCmd.layer, *layerCmd.planeAlpha);
      ExecuteCommand(layerCmd.sidebandStream, &CommandEngine::executeSetLayerSidebandStream,
                     displayCmd.display, layerCmd.layer, *layerCmd.sidebandStream);
      ExecuteCommand(layerCmd.sourceCrop, &CommandEngine::executeSetLayerSourceCrop,
                     displayCmd.display, layerCmd.layer, *layerCmd.sourceCrop);
      ExecuteCommand(layerCmd.visibleRegion, &CommandEngine::executeSetLayerVisibleRegion,
                     displayCmd.display, layerCmd.layer, *layerCmd.visibleRegion);
      ExecuteCommand(layerCmd.transform, &CommandEngine::executeSetLayerTransform,
                     displayCmd.display, layerCmd.layer, *layerCmd.transform);
      ExecuteCommand(layerCmd.z, &CommandEngine::executeSetLayerZOrder, displayCmd.display,
                     layerCmd.layer, *layerCmd.z);
      ExecuteCommand(layerCmd.brightness, &CommandEngine::executeSetLayerBrightness,
                     displayCmd.display, layerCmd.layer, *layerCmd.brightness);
      ExecuteCommand(layerCmd.perFrameMetadata, &CommandEngine::executeSetLayerPerFrameMetadata,
                     displayCmd.display, layerCmd.layer, *layerCmd.perFrameMetadata);
      ExecuteCommand(layerCmd.perFrameMetadataBlob,
                     &CommandEngine::executeSetLayerPerFrameMetadataBlobs, displayCmd.display,
                     layerCmd.layer, *layerCmd.perFrameMetadataBlob);
      ExecuteCommand(layerCmd.blockingRegion, &CommandEngine::executeSetLayerBlockingRegion,
                     displayCmd.display, layerCmd.layer, *layerCmd.blockingRegion);
    }
    ExecuteCommand(displayCmd.colorTransformMatrix, &CommandEngine::executeSetColorTransform,
                   displayCmd.display, *displayCmd.colorTransformMatrix);
    ExecuteCommand(displayCmd.clientTarget, &CommandEngine::executeSetClientTarget,
                   displayCmd.display, *displayCmd.clientTarget);
    ExecuteCommand(displayCmd.virtualDisplayOutputBuffer, &CommandEngine::executeSetOutputBuffer,
                   static_cast<uint64_t>(displayCmd.display),
                   *displayCmd.virtualDisplayOutputBuffer);
    if (displayCmd.validateDisplay) {
      executeValidateDisplay(displayCmd.display, displayCmd.expectedPresentTime);
    }
    if (displayCmd.acceptDisplayChanges) {
      executeAcceptDisplayChanges(displayCmd.display);
    }
    if (displayCmd.presentDisplay) {
      executePresentDisplay(displayCmd.display);
    }
    if (displayCmd.presentOrValidateDisplay) {
      executePresentOrValidateDisplay(displayCmd.display, displayCmd.expectedPresentTime);
    }

    ++mCommandIndex;
  }

  if (!mCommandIndex) {
    ALOGW("%s: No command found", __FUNCTION__);
  }

  *result = mWriter->getPendingCommandResults();
  reset();

  return mCommandIndex ? HWC2_ERROR_NONE : HWC2_ERROR_BAD_PARAMETER;
}

void AidlComposerClient::CommandEngine::executeClearLayerBufferSlots(
    int64_t display, int64_t layer, const std::vector<int32_t> &slots) {
  for (const int32_t slot : slots) {
    if (slot < 0) {
      writeError(__FUNCTION__, HWC2_ERROR_BAD_PARAMETER);
      return;
    }
    auto err = updateBuffer(display, layer, BufferCache::LAYER_BUFFERS,
                            static_cast<uint32_t>(slot), false, nullptr);
    if (err != HWC2_ERROR_NONE) {
      writeError(__FUNCTION__, err);
      return;
    }
  }
}

void AidlComposerClient::CommandEngine::executeSetColorTransform(int64_t display,
                                                                 const std::vector<float> &matrix) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  if (matrix.size() != 16) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_PARAMETER);
    return;
  }
  const int32_t hint = isIdentityColorMatrix(matrix) ? HAL_COLOR_TRANSFORM_IDENTITY
                                                     : HAL_COLOR_TRANSFORM_ARBITRARY_MATRIX;
  auto err = mClient.hwc_session_->SetColorTransform(static_cast<hwc2_display_t>(display),
                                                     matrix.data(), hint);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetClientTarget(int64_t display,
                                                               const ClientTarget &command) {
  if (display < 0 || command.buffer.slot < 0) {
    writeError(__FUNCTION__, display < 0 ? HWC2_ERROR_BAD_DISPLAY : HWC2_ERROR_BAD_PARAMETER);
    return;
  }
  const bool useCache = !command.buffer.handle.has_value();
  buffer_handle_t clientTarget =
      useCache ? nullptr : ::android::makeFromAidl(*command.buffer.handle);
  auto *clientTargetClone = const_cast<native_handle_t *>(clientTarget);

  auto &sfd = const_cast<::ndk::ScopedFileDescriptor &>(command.buffer.fence);
  int fd = sfd.get();
  if (fd >= 0) *sfd.getR() = -1;
  shared_ptr<Fence> fence = Fence::Create(fd, "fbt");
  if (fence == nullptr && fd >= 0) {
    sync_wait(fd, -1);
    close(fd);
  }

  auto rects = extractRects(command.damage);
  hwc_region_t region = {rects.size(), rects.data()};
  auto err = lookupBuffer(display, -1, BufferCache::CLIENT_TARGETS,
                          static_cast<uint32_t>(command.buffer.slot), useCache, clientTarget,
                          &clientTarget);
  if (err == HWC2_ERROR_NONE) {
    err = mClient.hwc_session_->SetClientTarget(static_cast<hwc2_display_t>(display), clientTarget,
                                                fence, static_cast<int32_t>(command.dataspace),
                                                region);
    auto updateBufErr = updateBuffer(display, -1, BufferCache::CLIENT_TARGETS,
                                     static_cast<uint32_t>(command.buffer.slot), useCache,
                                     clientTarget);
    if (updateBufErr != HWC2_ERROR_NONE && !useCache && clientTarget) {
      mHandleImporter.freeBuffer(clientTarget);
    }
    if (err == HWC2_ERROR_NONE) {
      err = updateBufErr;
    }
  }

  if (clientTargetClone) native_handle_delete(clientTargetClone);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetDisplayBrightness(
    uint64_t display, const DisplayBrightness &command) {
  if (std::isnan(command.brightness) || command.brightness > 1.0f ||
      (command.brightness < 0.0f && command.brightness != -1.0f)) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_PARAMETER);
    return;
  }

  auto err = mClient.hwc_session_->SetDisplayBrightness(display, command.brightness);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetOutputBuffer(uint64_t display,
                                                               const Buffer &buffer) {
  if (buffer.slot < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_PARAMETER);
    return;
  }
  const bool useCache = !buffer.handle.has_value();
  buffer_handle_t outputBuffer = useCache ? nullptr : ::android::makeFromAidl(*buffer.handle);
  auto *outputBufferClone = const_cast<native_handle_t *>(outputBuffer);

  auto &sfd = const_cast<::ndk::ScopedFileDescriptor &>(buffer.fence);
  int fd = sfd.get();
  if (fd >= 0) *sfd.getR() = -1;
  shared_ptr<Fence> fence = Fence::Create(fd, "outbuf");
  if (fence == nullptr && fd >= 0) {
    sync_wait(fd, -1);
    close(fd);
  }

  auto err = lookupBuffer(static_cast<int64_t>(display), -1, BufferCache::OUTPUT_BUFFERS,
                          static_cast<uint32_t>(buffer.slot), useCache, outputBuffer,
                          &outputBuffer);
  if (err == HWC2_ERROR_NONE) {
    err = mClient.hwc_session_->SetOutputBuffer(display, outputBuffer, fence);
    auto updateBufErr = updateBuffer(static_cast<int64_t>(display), -1, BufferCache::OUTPUT_BUFFERS,
                                     static_cast<uint32_t>(buffer.slot), useCache, outputBuffer);
    if (updateBufErr != HWC2_ERROR_NONE && !useCache && outputBuffer) {
      mHandleImporter.freeBuffer(outputBuffer);
    }
    if (err == HWC2_ERROR_NONE) {
      err = updateBufErr;
    }
  }

  if (outputBufferClone) native_handle_delete(outputBufferClone);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeValidateDisplay(
    int64_t display, const std::optional<ClockMonotonicTimestamp> & /*expectedPresentTime*/) {
  auto err = validateDisplay(display);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executePresentOrValidateDisplay(
    int64_t display, const std::optional<ClockMonotonicTimestamp> & /*expectedPresentTime*/) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  bool needsCommit = false;
  shared_ptr<Fence> presentFence = nullptr;
  uint32_t typesCount = 0;
  uint32_t reqsCount = 0;
  const bool validateOnly = false;
  auto status = mClient.hwc_session_->CommitOrPrepare(
      static_cast<hwc2_display_t>(display), validateOnly, &presentFence, &typesCount, &reqsCount,
      &needsCommit);
  if (status != ::HWC2::Error::None && status != ::HWC2::Error::HasChanges) {
    ALOGE("%s: CommitOrPrepare failed %d", __FUNCTION__, INT32(status));
    writeError(__FUNCTION__, INT32(status));
    return;
  }
  if (needsCommit) {
    postValidateDisplay(display, typesCount, reqsCount);
    mWriter->setPresentOrValidateResult(display, PresentOrValidate::Result::Validated);
  } else {
    if (status == ::HWC2::Error::HasChanges) {
      auto error = postValidateDisplay(display, typesCount, reqsCount);
      if (error == HWC2_ERROR_NONE) {
        mClient.hwc_session_->AcceptDisplayChanges(static_cast<hwc2_display_t>(display));
      }
      mWriter->setPresentOrValidateResult(display, PresentOrValidate::Result::Validated);
    } else {
      mWriter->setPresentOrValidateResult(display, PresentOrValidate::Result::Presented);
    }
    postPresentDisplay(display, &presentFence);
  }
}

void AidlComposerClient::CommandEngine::executeAcceptDisplayChanges(int64_t display) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  auto err = mClient.hwc_session_->AcceptDisplayChanges(static_cast<hwc2_display_t>(display));
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

int32_t AidlComposerClient::CommandEngine::presentDisplay(int64_t display,
                                                          shared_ptr<Fence> *presentFence) {
  if (display < 0) return HWC2_ERROR_BAD_DISPLAY;
  auto err = mClient.hwc_session_->PresentDisplay(static_cast<hwc2_display_t>(display),
                                                  presentFence);
  if (err != HWC2_ERROR_NONE) {
    return err;
  }
  return postPresentDisplay(display, presentFence);
}

void AidlComposerClient::CommandEngine::executePresentDisplay(int64_t display) {
  shared_ptr<Fence> presentFence = nullptr;
  auto err = presentDisplay(display, &presentFence);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerCursorPosition(int64_t display,
                                                                      int64_t layer,
                                                                      const Point &cursorPosition) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  auto err = mClient.hwc_session_->SetCursorPosition(static_cast<hwc2_display_t>(display),
                                                     static_cast<hwc2_layer_t>(layer),
                                                     cursorPosition.x, cursorPosition.y);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerBuffer(int64_t display, int64_t layer,
                                                              const Buffer &buffer) {
  if (display < 0 || buffer.slot < 0) {
    writeError(__FUNCTION__, display < 0 ? HWC2_ERROR_BAD_DISPLAY : HWC2_ERROR_BAD_PARAMETER);
    return;
  }
  const bool useCache = !buffer.handle.has_value();
  buffer_handle_t layerBuffer = useCache ? nullptr : ::android::makeFromAidl(*buffer.handle);
  auto *layerBufferClone = const_cast<native_handle_t *>(layerBuffer);

  auto &sfd = const_cast<::ndk::ScopedFileDescriptor &>(buffer.fence);
  int fd = sfd.get();
  if (fd >= 0) *sfd.getR() = -1;
  shared_ptr<Fence> fence = Fence::Create(fd, "layer");
  if (fence == nullptr && fd >= 0) {
    sync_wait(fd, -1);
    close(fd);
  }

  auto error = lookupBuffer(display, layer, BufferCache::LAYER_BUFFERS,
                            static_cast<uint32_t>(buffer.slot), useCache, layerBuffer,
                            &layerBuffer);
  if (error == HWC2_ERROR_NONE) {
    error = mClient.hwc_session_->SetLayerBuffer(static_cast<hwc2_display_t>(display),
                                                 static_cast<hwc2_layer_t>(layer), layerBuffer,
                                                 fence);
    auto updateBufErr = updateBuffer(display, layer, BufferCache::LAYER_BUFFERS,
                                     static_cast<uint32_t>(buffer.slot), useCache, layerBuffer);
    if (updateBufErr != HWC2_ERROR_NONE && !useCache && layerBuffer) {
      mHandleImporter.freeBuffer(layerBuffer);
    }
    if (error == HWC2_ERROR_NONE) {
      error = updateBufErr;
    }
  }

  if (layerBufferClone) native_handle_delete(layerBufferClone);
  if (error != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, error);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerSurfaceDamage(
    int64_t display, int64_t layer, const std::vector<std::optional<Rect>> &damage) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  auto rects = extractRects(damage);
  hwc_region_t region = {rects.size(), rects.data()};
  auto err = mClient.hwc_session_->SetLayerSurfaceDamage(static_cast<hwc2_display_t>(display),
                                                         static_cast<hwc2_layer_t>(layer), region);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerBlendMode(
    int64_t display, int64_t layer, const ParcelableBlendMode &blendMode) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  auto err = mClient.hwc_session_->SetLayerBlendMode(static_cast<hwc2_display_t>(display),
                                                     static_cast<hwc2_layer_t>(layer),
                                                     static_cast<int32_t>(blendMode.blendMode));
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerColor(int64_t display, int64_t layer,
                                                             const FColor &color) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  const auto toByte = [](float val) -> uint8_t {
    return static_cast<uint8_t>(std::clamp(std::round(255.0f * val), 0.0f, 255.0f));
  };
  hwc_color_t int_color{toByte(color.r), toByte(color.g), toByte(color.b), toByte(color.a)};
  auto err = mClient.hwc_session_->SetLayerColor(static_cast<hwc2_display_t>(display),
                                                 static_cast<hwc2_layer_t>(layer), int_color);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerComposition(
    int64_t display, int64_t layer, const ParcelableComposition &composition) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  // getDisplayDecorationSupport returns nothing: there is no decoration hardware.
  if (composition.composition == Composition::DISPLAY_DECORATION) {
    writeError(__FUNCTION__, HWC2_ERROR_UNSUPPORTED);
    return;
  }
  auto err = mClient.hwc_session_->SetLayerCompositionType(
      static_cast<hwc2_display_t>(display), static_cast<hwc2_layer_t>(layer),
      static_cast<int32_t>(composition.composition));
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerDataspace(
    int64_t display, int64_t layer, const ParcelableDataspace &dataspace) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  auto err = mClient.hwc_session_->SetLayerDataspace(static_cast<hwc2_display_t>(display),
                                                     static_cast<hwc2_layer_t>(layer),
                                                     static_cast<int32_t>(dataspace.dataspace));
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerDisplayFrame(int64_t display, int64_t layer,
                                                                    const Rect &rect) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  hwc_rect_t frame{rect.left, rect.top, rect.right, rect.bottom};
  auto err = mClient.hwc_session_->SetLayerDisplayFrame(static_cast<hwc2_display_t>(display),
                                                        static_cast<hwc2_layer_t>(layer), frame);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerPlaneAlpha(int64_t display, int64_t layer,
                                                                  const PlaneAlpha &planeAlpha) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  auto err = mClient.hwc_session_->SetLayerPlaneAlpha(static_cast<hwc2_display_t>(display),
                                                      static_cast<hwc2_layer_t>(layer),
                                                      planeAlpha.alpha);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerSidebandStream(
    int64_t /*display*/, int64_t /*layer*/, const NativeHandle & /*sidebandStream*/) {}

void AidlComposerClient::CommandEngine::executeSetLayerSourceCrop(int64_t display, int64_t layer,
                                                                  const FRect &sourceCrop) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  hwc_frect_t crop{sourceCrop.left, sourceCrop.top, sourceCrop.right, sourceCrop.bottom};
  auto err = mClient.hwc_session_->SetLayerSourceCrop(static_cast<hwc2_display_t>(display),
                                                      static_cast<hwc2_layer_t>(layer), crop);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerTransform(
    int64_t display, int64_t layer, const ParcelableTransform &transform) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  int32_t layer_transform = static_cast<int32_t>(transform.transform);
  if (layer_transform == 128) layer_transform = 0;

  auto err = mClient.hwc_session_->SetLayerTransform(static_cast<hwc2_display_t>(display),
                                                     static_cast<hwc2_layer_t>(layer),
                                                     layer_transform);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerVisibleRegion(
    int64_t display, int64_t layer, const std::vector<std::optional<Rect>> &visibleRegion) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  auto rects = extractRects(visibleRegion);
  hwc_region_t region = {rects.size(), rects.data()};
  auto err = mClient.hwc_session_->SetLayerVisibleRegion(static_cast<hwc2_display_t>(display),
                                                         static_cast<hwc2_layer_t>(layer), region);
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerZOrder(int64_t display, int64_t layer,
                                                              const ZOrder &zOrder) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  auto err = mClient.hwc_session_->SetLayerZOrder(static_cast<hwc2_display_t>(display),
                                                  static_cast<hwc2_layer_t>(layer),
                                                  static_cast<uint32_t>(zOrder.z));
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerPerFrameMetadata(
    int64_t display, int64_t layer,
    const std::vector<std::optional<PerFrameMetadata>> &perFrameMetadata) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  std::vector<int32_t> keys;
  std::vector<float> values;
  keys.reserve(perFrameMetadata.size());
  values.reserve(perFrameMetadata.size());

  for (const auto &m : perFrameMetadata) {
    if (!m.has_value()) continue;
    keys.push_back(static_cast<int32_t>(m->key));
    values.push_back(m->value);
  }

  auto err = mClient.hwc_session_->SetLayerPerFrameMetadata(
      static_cast<hwc2_display_t>(display), static_cast<hwc2_layer_t>(layer),
      static_cast<uint32_t>(keys.size()), keys.data(), values.data());
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerColorTransform(
    int64_t display, int64_t layer, const std::vector<float> &colorTransform) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  if (colorTransform.size() != 16) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_PARAMETER);
    return;
  }
  auto err = mClient.hwc_session_->SetLayerColorTransform(
      static_cast<hwc2_display_t>(display), static_cast<hwc2_layer_t>(layer),
      colorTransform.data());
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerPerFrameMetadataBlobs(
    int64_t display, int64_t layer,
    const std::vector<std::optional<PerFrameMetadataBlob>> &perFrameMetadataBlob) {
  if (display < 0) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_DISPLAY);
    return;
  }
  std::vector<int32_t> keys;
  std::vector<uint32_t> sizes;
  std::vector<uint8_t> blobs;

  for (const auto &m : perFrameMetadataBlob) {
    if (!m.has_value()) continue;
    keys.push_back(static_cast<int32_t>(m->key));
    sizes.push_back(static_cast<uint32_t>(m->blob.size()));
    blobs.insert(blobs.end(), m->blob.begin(), m->blob.end());
  }

  auto err = mClient.hwc_session_->SetLayerPerFrameMetadataBlobs(
      static_cast<hwc2_display_t>(display), static_cast<hwc2_layer_t>(layer),
      static_cast<uint32_t>(keys.size()), keys.data(), sizes.data(), blobs.data());
  if (err != HWC2_ERROR_NONE) {
    writeError(__FUNCTION__, err);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerBrightness(
    int64_t /*display*/, int64_t /*layer*/, const LayerBrightness &brightness) {
  if (std::isnan(brightness.brightness) || brightness.brightness < 0.0f ||
      brightness.brightness > 1.0f) {
    writeError(__FUNCTION__, HWC2_ERROR_BAD_PARAMETER);
  }
}

void AidlComposerClient::CommandEngine::executeSetLayerBlockingRegion(
    int64_t /*display*/, int64_t /*layer*/,
    const std::vector<std::optional<Rect>> & /*blockingRegion*/) {}

int32_t AidlComposerClient::CommandEngine::validateDisplay(int64_t display) {
  if (display < 0) return HWC2_ERROR_BAD_DISPLAY;
  bool needsCommit = false;
  uint32_t types_count = 0;
  uint32_t reqs_count = 0;
  shared_ptr<Fence> presentFence = nullptr;

  auto err = mClient.hwc_session_->CommitOrPrepare(
      static_cast<hwc2_display_t>(display), true, &presentFence, &types_count, &reqs_count,
      &needsCommit);
  if (err != ::HWC2::Error::None && err != ::HWC2::Error::HasChanges) {
    return INT32(err);
  }

  return postValidateDisplay(display, types_count, reqs_count);
}

int32_t AidlComposerClient::CommandEngine::postPresentDisplay(int64_t display,
                                                              shared_ptr<Fence> *presentFence) {
  uint32_t count = 0;
  auto err = mClient.hwc_session_->GetReleaseFences(static_cast<hwc2_display_t>(display), &count,
                                                    nullptr, nullptr);
  if (err != HWC2_ERROR_NONE) {
    ALOGW("%s: Failed to get release fences", __FUNCTION__);
    return HWC2_ERROR_NONE;
  }

  std::vector<hwc2_layer_t> layers(count);
  std::vector<shared_ptr<Fence>> releaseFences(count);
  err = mClient.hwc_session_->GetReleaseFences(static_cast<hwc2_display_t>(display), &count,
                                               layers.data(), &releaseFences);
  if (err != HWC2_ERROR_NONE) {
    ALOGW("%s: Failed to get release fences", __FUNCTION__);
    return HWC2_ERROR_NONE;
  }

  std::vector<int64_t> aidlLayers;
  aidlLayers.reserve(count);
  std::vector<::ndk::ScopedFileDescriptor> aidlReleaseFences;
  aidlReleaseFences.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    aidlLayers.push_back(static_cast<int64_t>(layers[i]));
    aidlReleaseFences.emplace_back(::ndk::ScopedFileDescriptor(Fence::Dup(releaseFences[i])));
  }

  mWriter->setPresentFence(display, ::ndk::ScopedFileDescriptor(Fence::Dup(*presentFence)));
  mWriter->setReleaseFences(display, aidlLayers, std::move(aidlReleaseFences));
  return HWC2_ERROR_NONE;
}

int32_t AidlComposerClient::CommandEngine::postValidateDisplay(int64_t display,
                                                               uint32_t &types_count,
                                                               uint32_t &reqs_count) {
  auto err = mClient.hwc_session_->GetChangedCompositionTypes(
      static_cast<hwc2_display_t>(display), &types_count, nullptr, nullptr);
  if (err != HWC2_ERROR_NONE) {
    return err;
  }

  std::vector<hwc2_layer_t> changedLayers(types_count);
  std::vector<int32_t> rawTypes(types_count);
  err = mClient.hwc_session_->GetChangedCompositionTypes(
      static_cast<hwc2_display_t>(display), &types_count, changedLayers.data(), rawTypes.data());
  if (err != HWC2_ERROR_NONE) {
    return err;
  }

  int32_t display_reqs = 0;
  err = mClient.hwc_session_->GetDisplayRequests(static_cast<hwc2_display_t>(display),
                                                 &display_reqs, &reqs_count, nullptr, nullptr);
  if (err != HWC2_ERROR_NONE) {
    return err;
  }

  std::vector<hwc2_layer_t> requestedLayers(reqs_count);
  std::vector<int32_t> requestMasks(reqs_count);
  err = mClient.hwc_session_->GetDisplayRequests(static_cast<hwc2_display_t>(display),
                                                 &display_reqs, &reqs_count,
                                                 requestedLayers.data(), requestMasks.data());
  if (err != HWC2_ERROR_NONE) {
    requestedLayers.clear();
    requestMasks.clear();
  }

  HwcClientTargetProperty hwcTargetProperty{};
  err = mClient.hwc_session_->GetClientTargetProperty(static_cast<hwc2_display_t>(display),
                                                      &hwcTargetProperty);
  if (err != HWC2_ERROR_NONE) {
    return err;
  }

  std::vector<int64_t> aidlChangedLayers;
  std::vector<Composition> compositionTypes;
  aidlChangedLayers.reserve(changedLayers.size());
  compositionTypes.reserve(rawTypes.size());
  for (size_t i = 0; i < changedLayers.size(); ++i) {
    aidlChangedLayers.push_back(static_cast<int64_t>(changedLayers[i]));
    compositionTypes.push_back(static_cast<Composition>(rawTypes[i]));
  }

  std::vector<int64_t> aidlRequestedLayers;
  aidlRequestedLayers.reserve(requestedLayers.size());
  for (hwc2_layer_t id : requestedLayers) {
    aidlRequestedLayers.push_back(static_cast<int64_t>(id));
  }

  ClientTargetProperty clientTargetProperty;
  clientTargetProperty.pixelFormat = static_cast<PixelFormat>(hwcTargetProperty.pixelFormat);
  clientTargetProperty.dataspace = static_cast<Dataspace>(hwcTargetProperty.dataspace);

  mWriter->setChangedCompositionTypes(display, aidlChangedLayers, compositionTypes);
  mWriter->setDisplayRequests(display, display_reqs, aidlRequestedLayers, requestMasks);
  mWriter->setClientTargetProperty(display, clientTargetProperty, 1.0f, DimmingStage::NONE);
  return HWC2_ERROR_NONE;
}

int32_t AidlComposerClient::CommandEngine::lookupBufferCacheEntryLocked(
    int64_t display, int64_t layer, BufferCache cache, uint32_t slot, BufferCacheEntry **outEntry) {
  auto dpy = mClient.mDisplayData.find(static_cast<hwc2_display_t>(display));
  if (dpy == mClient.mDisplayData.end()) {
    return HWC2_ERROR_BAD_DISPLAY;
  }

  BufferCacheEntry *entry = nullptr;
  switch (cache) {
    case BufferCache::CLIENT_TARGETS:
      if (slot < dpy->second.ClientTargets.size()) {
        entry = &dpy->second.ClientTargets[slot];
      }
      break;
    case BufferCache::OUTPUT_BUFFERS:
      if (slot < dpy->second.OutputBuffers.size()) {
        entry = &dpy->second.OutputBuffers[slot];
      }
      break;
    case BufferCache::LAYER_BUFFERS: {
      auto ly = dpy->second.Layers.find(static_cast<hwc2_layer_t>(layer));
      if (ly == dpy->second.Layers.end()) {
        return HWC2_ERROR_BAD_LAYER;
      }
      if (slot < ly->second.Buffers.size()) {
        entry = &ly->second.Buffers[slot];
      }
    } break;
    case BufferCache::LAYER_SIDEBAND_STREAMS: {
      auto ly = dpy->second.Layers.find(static_cast<hwc2_layer_t>(layer));
      if (ly == dpy->second.Layers.end()) {
        return HWC2_ERROR_BAD_LAYER;
      }
      if (slot == 0) {
        entry = &ly->second.SidebandStream;
      }
    } break;
  }

  if (!entry) {
    ALOGW("%s: Invalid buffer slot %" PRIu32, __FUNCTION__, slot);
    return HWC2_ERROR_BAD_PARAMETER;
  }

  *outEntry = entry;
  return HWC2_ERROR_NONE;
}

int32_t AidlComposerClient::CommandEngine::lookupBuffer(int64_t display, int64_t layer,
                                                        BufferCache cache, uint32_t slot,
                                                        bool useCache, buffer_handle_t handle,
                                                        buffer_handle_t *outHandle) {
  if (useCache) {
    std::lock_guard<std::mutex> lock(mClient.m_display_data_mutex_);
    BufferCacheEntry *entry = nullptr;
    auto error = lookupBufferCacheEntryLocked(display, layer, cache, slot, &entry);
    if (error != HWC2_ERROR_NONE) {
      return error;
    }
    *outHandle = entry->getHandle();
    return HWC2_ERROR_NONE;
  }

  {
    // Validate the slot before importing or cloning the handle. Callers pass the result to HWC
    // and only then call updateBuffer. If the slot were checked there, an invalid slot would
    // free a handle that HWC already holds.
    std::lock_guard<std::mutex> lock(mClient.m_display_data_mutex_);
    BufferCacheEntry *entry = nullptr;
    auto error = lookupBufferCacheEntryLocked(display, layer, cache, slot, &entry);
    if (error != HWC2_ERROR_NONE) {
      return error;
    }
  }

  if (cache == BufferCache::LAYER_SIDEBAND_STREAMS) {
    if (handle) {
      *outHandle = native_handle_clone(handle);
      if (*outHandle == nullptr) {
        return HWC2_ERROR_NO_RESOURCES;
      }
    } else {
      *outHandle = nullptr;
    }
  } else {
    if (!mHandleImporter.importBuffer(handle)) {
      return HWC2_ERROR_NO_RESOURCES;
    }
    *outHandle = handle;
  }
  return HWC2_ERROR_NONE;
}

int32_t AidlComposerClient::CommandEngine::updateBuffer(int64_t display, int64_t layer,
                                                        BufferCache cache, uint32_t slot,
                                                        bool useCache, buffer_handle_t handle) {
  if (useCache) {
    return HWC2_ERROR_NONE;
  }

  std::lock_guard<std::mutex> lock(mClient.m_display_data_mutex_);
  BufferCacheEntry *entry = nullptr;
  auto error = lookupBufferCacheEntryLocked(display, layer, cache, slot, &entry);
  if (error != HWC2_ERROR_NONE) {
    return error;
  }

  *entry = handle;
  return HWC2_ERROR_NONE;
}

SpAIBinder AidlComposerClient::createBinder() {
  auto binder = BnComposerClient::createBinder();
  AIBinder_setInheritRt(binder.get(), true);
  return binder;
}

}  // namespace aidl::vendor::qti::hardware::display::composer3
