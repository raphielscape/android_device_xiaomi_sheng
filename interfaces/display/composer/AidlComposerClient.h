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

#pragma once

#include <aidl/android/hardware/graphics/composer3/BnComposerClient.h>
#include <aidlcommonsupport/NativeHandle.h>
#include <log/log.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "AidlComposerHandleImporter.h"
#include "AidlComposerServiceWriter.h"
#include "hwc_session.h"

namespace aidl::vendor::qti::hardware::display::composer3 {

using aidl::android::hardware::common::NativeHandle;
using aidl::android::hardware::graphics::common::Dataspace;
using aidl::android::hardware::graphics::common::DisplayDecorationSupport;
using aidl::android::hardware::graphics::common::FRect;
using aidl::android::hardware::graphics::common::Hdr;
using aidl::android::hardware::graphics::common::HdrConversionCapability;
using aidl::android::hardware::graphics::common::HdrConversionStrategy;
using aidl::android::hardware::graphics::common::PixelFormat;
using aidl::android::hardware::graphics::common::Point;
using aidl::android::hardware::graphics::common::Rect;
using aidl::android::hardware::graphics::common::Transform;
using aidl::android::hardware::graphics::composer3::BnComposerClient;
using aidl::android::hardware::graphics::composer3::Buffer;
using aidl::android::hardware::graphics::composer3::ClientTarget;
using aidl::android::hardware::graphics::composer3::ClockMonotonicTimestamp;
using FColor = aidl::android::hardware::graphics::composer3::Color;
using aidl::android::hardware::graphics::composer3::ColorMode;
using aidl::android::hardware::graphics::composer3::CommandResultPayload;
using aidl::android::hardware::graphics::composer3::ContentType;
using aidl::android::hardware::graphics::composer3::DimmingStage;
using aidl::android::hardware::graphics::composer3::DisplayAttribute;
using aidl::android::hardware::graphics::composer3::DisplayBrightness;
using aidl::android::hardware::graphics::composer3::DisplayCapability;
using aidl::android::hardware::graphics::composer3::DisplayCommand;
using aidl::android::hardware::graphics::composer3::DisplayConnectionType;
using aidl::android::hardware::graphics::composer3::DisplayContentSample;
using aidl::android::hardware::graphics::composer3::DisplayContentSamplingAttributes;
using aidl::android::hardware::graphics::composer3::DisplayIdentification;
using aidl::android::hardware::graphics::composer3::FormatColorComponent;
using aidl::android::hardware::graphics::composer3::HdrCapabilities;
using aidl::android::hardware::graphics::composer3::IComposerCallback;
using aidl::android::hardware::graphics::composer3::LayerBrightness;
using aidl::android::hardware::graphics::composer3::OverlayProperties;
using aidl::android::hardware::graphics::composer3::ParcelableBlendMode;
using aidl::android::hardware::graphics::composer3::ParcelableComposition;
using aidl::android::hardware::graphics::composer3::ParcelableDataspace;
using aidl::android::hardware::graphics::composer3::ParcelableTransform;
using aidl::android::hardware::graphics::composer3::PerFrameMetadata;
using aidl::android::hardware::graphics::composer3::PerFrameMetadataBlob;
using aidl::android::hardware::graphics::composer3::PerFrameMetadataKey;
using aidl::android::hardware::graphics::composer3::PlaneAlpha;
using aidl::android::hardware::graphics::composer3::PowerMode;
using aidl::android::hardware::graphics::composer3::ReadbackBufferAttributes;
using aidl::android::hardware::graphics::composer3::RenderIntent;
using aidl::android::hardware::graphics::composer3::VirtualDisplay;
using aidl::android::hardware::graphics::composer3::VsyncPeriodChangeConstraints;
using aidl::android::hardware::graphics::composer3::VsyncPeriodChangeTimeline;
using aidl::android::hardware::graphics::composer3::ZOrder;
using ndk::ScopedAStatus;
using ndk::SpAIBinder;
using sdm::Fence;
using sdm::HWCSession;
using std::shared_ptr;

class BufferCacheEntry {
 public:
  BufferCacheEntry();
  BufferCacheEntry(BufferCacheEntry &&other) noexcept;
  BufferCacheEntry(const BufferCacheEntry &) = delete;
  BufferCacheEntry &operator=(const BufferCacheEntry &) = delete;
  BufferCacheEntry &operator=(buffer_handle_t handle);
  ~BufferCacheEntry();

  buffer_handle_t getHandle() const { return mHandle; }

 private:
  void clear();
  buffer_handle_t mHandle = nullptr;
};

class AidlComposerClient final : public BnComposerClient {
 public:
  AidlComposerClient() = default;
  ~AidlComposerClient() override;
  bool init();

  void setOnClientDestroyed(std::function<void()> onClientDestroyed) {
    mOnClientDestroyed = std::move(onClientDestroyed);
  }

  ScopedAStatus createLayer(int64_t in_display, int32_t in_buffer_slot_count,
                            int64_t *aidl_return) override;
  ScopedAStatus createVirtualDisplay(int32_t in_width, int32_t in_height,
                                     PixelFormat in_format_hint,
                                     int32_t in_output_buffer_slot_count,
                                     VirtualDisplay *aidl_return) override;
  ScopedAStatus destroyLayer(int64_t in_display, int64_t in_layer) override;
  ScopedAStatus destroyVirtualDisplay(int64_t in_display) override;
  ScopedAStatus executeCommands(const std::vector<DisplayCommand> &in_commands,
                                std::vector<CommandResultPayload> *aidl_return) override;
  ScopedAStatus getActiveConfig(int64_t in_display, int32_t *aidl_return) override;
  ScopedAStatus getColorModes(int64_t in_display, std::vector<ColorMode> *aidl_return) override;
  ScopedAStatus getDataspaceSaturationMatrix(Dataspace in_dataspace,
                                             std::vector<float> *aidl_return) override;
  ScopedAStatus getDisplayAttribute(int64_t in_display, int32_t in_config,
                                    DisplayAttribute in_attribute, int32_t *aidl_return) override;
  ScopedAStatus getDisplayCapabilities(int64_t in_display,
                                       std::vector<DisplayCapability> *aidl_return) override;
  ScopedAStatus getDisplayConfigs(int64_t in_display, std::vector<int32_t> *aidl_return) override;
  ScopedAStatus getDisplayConnectionType(int64_t in_display,
                                         DisplayConnectionType *aidl_return) override;
  ScopedAStatus getDisplayIdentificationData(int64_t in_display,
                                             DisplayIdentification *aidl_return) override;
  ScopedAStatus getDisplayName(int64_t in_display, std::string *aidl_return) override;
  ScopedAStatus getDisplayVsyncPeriod(int64_t in_display, int32_t *aidl_return) override;
  ScopedAStatus getDisplayedContentSample(int64_t in_display, int64_t in_max_frames,
                                          int64_t in_timestamp,
                                          DisplayContentSample *aidl_return) override;
  ScopedAStatus getDisplayedContentSamplingAttributes(
      int64_t in_display, DisplayContentSamplingAttributes *aidl_return) override;
  ScopedAStatus getDisplayPhysicalOrientation(int64_t in_display, Transform *aidl_return) override;
  ScopedAStatus getHdrCapabilities(int64_t in_display, HdrCapabilities *aidl_return) override;
  ScopedAStatus getMaxVirtualDisplayCount(int32_t *aidl_return) override;
  ScopedAStatus getOverlaySupport(OverlayProperties *aidl_return) override;
  ScopedAStatus getPerFrameMetadataKeys(int64_t in_display,
                                        std::vector<PerFrameMetadataKey> *aidl_return) override;
  ScopedAStatus getReadbackBufferAttributes(int64_t in_display,
                                            ReadbackBufferAttributes *aidl_return) override;
  ScopedAStatus getReadbackBufferFence(int64_t in_display,
                                       ::ndk::ScopedFileDescriptor *aidl_return) override;
  ScopedAStatus getRenderIntents(int64_t in_display, ColorMode in_mode,
                                 std::vector<RenderIntent> *aidl_return) override;
  ScopedAStatus getSupportedContentTypes(int64_t in_display,
                                         std::vector<ContentType> *aidl_return) override;
  ScopedAStatus getDisplayDecorationSupport(
      int64_t in_display, std::optional<DisplayDecorationSupport> *aidl_return) override;
  ScopedAStatus registerCallback(const std::shared_ptr<IComposerCallback> &in_callback) override;
  ScopedAStatus setActiveConfig(int64_t in_display, int32_t in_config) override;
  ScopedAStatus setActiveConfigWithConstraints(
      int64_t in_display, int32_t in_config,
      const VsyncPeriodChangeConstraints &in_vsync_period_change_constraints,
      VsyncPeriodChangeTimeline *aidl_return) override;
  ScopedAStatus setBootDisplayConfig(int64_t in_display, int32_t in_config) override;
  ScopedAStatus clearBootDisplayConfig(int64_t in_display) override;
  ScopedAStatus getPreferredBootDisplayConfig(int64_t in_display, int32_t *aidl_return) override;
  ScopedAStatus setAutoLowLatencyMode(int64_t in_display, bool in_on) override;
  ScopedAStatus setClientTargetSlotCount(int64_t in_display,
                                         int32_t in_client_target_slot_count) override;
  ScopedAStatus setColorMode(int64_t in_display, ColorMode in_mode,
                             RenderIntent in_intent) override;
  ScopedAStatus setContentType(int64_t in_display, ContentType in_type) override;
  ScopedAStatus setDisplayedContentSamplingEnabled(int64_t in_display, bool in_enable,
                                                   FormatColorComponent in_component_mask,
                                                   int64_t in_max_frames) override;
  ScopedAStatus setPowerMode(int64_t in_display, PowerMode in_mode) override;
  ScopedAStatus setReadbackBuffer(int64_t in_display, const NativeHandle &in_buffer,
                                  const ::ndk::ScopedFileDescriptor &in_release_fence) override;
  ScopedAStatus setVsyncEnabled(int64_t in_display, bool in_enabled) override;
  ScopedAStatus setIdleTimerEnabled(int64_t in_display, int32_t in_timeout_ms) override;
  ScopedAStatus getHdrConversionCapabilities(
      std::vector<HdrConversionCapability> *aidl_return) override;
  ScopedAStatus setHdrConversionStrategy(const HdrConversionStrategy &in_conversionStrategy,
                                         Hdr *aidl_return) override;
  ScopedAStatus setRefreshRateChangedCallbackDebugEnabled(int64_t in_display,
                                                          bool in_enabled) override;

 protected:
  SpAIBinder createBinder() override;

 private:
  struct LayerBuffers {
    std::vector<BufferCacheEntry> Buffers;
    BufferCacheEntry SidebandStream;
  };

  struct DisplayData {
    bool IsVirtual;
    std::vector<BufferCacheEntry> ClientTargets;
    std::vector<BufferCacheEntry> OutputBuffers;
    std::unordered_map<hwc2_layer_t, LayerBuffers> Layers;

    explicit DisplayData(bool isVirtual) : IsVirtual(isVirtual) {}
  };

  class CommandEngine {
   public:
    explicit CommandEngine(AidlComposerClient &client) : mClient(client) {}
    bool init();
    int32_t execute(const std::vector<DisplayCommand> &in_commands,
                    std::vector<CommandResultPayload> *aidl_return);
    int32_t validateDisplay(int64_t display);
    int32_t presentDisplay(int64_t display, shared_ptr<Fence> *presentFence);
    void reset() { mWriter->reset(); }

   private:
    template <typename Field, typename... Args, typename... PrototypeParams>
    void ExecuteCommand(Field &commandField, void (CommandEngine::*func)(PrototypeParams...),
                        Args &&...args) {
      if (static_cast<bool>(commandField)) {
        (this->*func)(std::forward<Args>(args)...);
      }
    }

    inline void writeError(const char *function, int32_t err) {
      ALOGW("%s: error: %d", function, err);
      mWriter->setError(mCommandIndex, err);
    }

    void executeSetColorTransform(int64_t display, const std::vector<float> &matrix);
    void executeSetClientTarget(int64_t display, const ClientTarget &command);
    void executeSetDisplayBrightness(uint64_t display, const DisplayBrightness &command);
    void executeSetOutputBuffer(uint64_t display, const Buffer &buffer);
    void executeValidateDisplay(int64_t display,
                                const std::optional<ClockMonotonicTimestamp> &expectedPresentTime);
    void executePresentOrValidateDisplay(
        int64_t display, const std::optional<ClockMonotonicTimestamp> &expectedPresentTime);
    void executeAcceptDisplayChanges(int64_t display);
    void executePresentDisplay(int64_t display);

    void executeSetLayerCursorPosition(int64_t display, int64_t layer, const Point &cursorPosition);
    void executeSetLayerBuffer(int64_t display, int64_t layer, const Buffer &buffer);
    void executeSetLayerSurfaceDamage(int64_t display, int64_t layer,
                                      const std::vector<std::optional<Rect>> &damage);
    void executeSetLayerBlendMode(int64_t display, int64_t layer,
                                  const ParcelableBlendMode &blendMode);
    void executeSetLayerColor(int64_t display, int64_t layer, const FColor &color);
    void executeSetLayerComposition(int64_t display, int64_t layer,
                                    const ParcelableComposition &composition);
    void executeSetLayerDataspace(int64_t display, int64_t layer,
                                  const ParcelableDataspace &dataspace);
    void executeSetLayerDisplayFrame(int64_t display, int64_t layer, const Rect &rect);
    void executeSetLayerPlaneAlpha(int64_t display, int64_t layer, const PlaneAlpha &planeAlpha);
    void executeSetLayerSidebandStream(int64_t display, int64_t layer,
                                       const NativeHandle &sidebandStream);
    void executeSetLayerSourceCrop(int64_t display, int64_t layer, const FRect &sourceCrop);
    void executeSetLayerTransform(int64_t display, int64_t layer,
                                  const ParcelableTransform &transform);
    void executeSetLayerVisibleRegion(int64_t display, int64_t layer,
                                      const std::vector<std::optional<Rect>> &visibleRegion);
    void executeSetLayerZOrder(int64_t display, int64_t layer, const ZOrder &zOrder);
    void executeSetLayerPerFrameMetadata(
        int64_t display, int64_t layer,
        const std::vector<std::optional<PerFrameMetadata>> &perFrameMetadata);
    void executeSetLayerColorTransform(int64_t display, int64_t layer,
                                       const std::vector<float> &colorTransform);
    void executeSetLayerPerFrameMetadataBlobs(
        int64_t display, int64_t layer,
        const std::vector<std::optional<PerFrameMetadataBlob>> &perFrameMetadataBlob);
    void executeSetLayerBrightness(int64_t display, int64_t layer,
                                   const LayerBrightness &brightness);
    void executeSetLayerBlockingRegion(int64_t display, int64_t layer,
                                       const std::vector<std::optional<Rect>> &blockingRegion);
    void executeClearLayerBufferSlots(int64_t display, int64_t layer,
                                      const std::vector<int32_t> &slots);

    enum class BufferCache {
      CLIENT_TARGETS,
      OUTPUT_BUFFERS,
      LAYER_BUFFERS,
      LAYER_SIDEBAND_STREAMS,
    };

    int32_t lookupBufferCacheEntryLocked(int64_t display, int64_t layer, BufferCache cache,
                                         uint32_t slot, BufferCacheEntry **outEntry);
    int32_t lookupBuffer(int64_t display, int64_t layer, BufferCache cache, uint32_t slot,
                         bool useCache, buffer_handle_t handle, buffer_handle_t *outHandle);
    int32_t updateBuffer(int64_t display, int64_t layer, BufferCache cache, uint32_t slot,
                         bool useCache, buffer_handle_t handle);
    int32_t postPresentDisplay(int64_t display, shared_ptr<Fence> *presentFence);
    int32_t postValidateDisplay(int64_t display, uint32_t &types_count, uint32_t &reqs_count);

    AidlComposerClient &mClient;
    std::unique_ptr<ComposerServiceWriter> mWriter;
    int32_t mCommandIndex = 0;
  };

  void EnableCallback(bool enable);
  static void OnHotplug(hwc2_callback_data_t callback_data, hwc2_display_t display,
                        int32_t connected);
  static void OnRefresh(hwc2_callback_data_t callback_data, hwc2_display_t display);
  static void OnSeamlessPossible(hwc2_callback_data_t callback_data, hwc2_display_t display);
  static void OnVsync_2_4(hwc2_callback_data_t callback_data, hwc2_display_t display,
                          int64_t timestamp, VsyncPeriodNanos period);
  static void OnVsyncPeriodTimingChanged(hwc2_callback_data_t callback_data,
                                         hwc2_display_t display,
                                         hwc_vsync_period_change_timeline_t *updated_timeline);

  int32_t getDisplayReadbackBuffer(int64_t display, const native_handle_t *rawHandle,
                                   const native_handle_t **outHandle);

  HWCSession *hwc_session_ = nullptr;
  std::shared_ptr<IComposerCallback> callback_;
  std::mutex m_command_mutex_;
  std::mutex m_display_data_mutex_;
  std::unique_ptr<CommandEngine> mCommandEngine;
  std::function<void()> mOnClientDestroyed;
  std::unordered_map<hwc2_display_t, DisplayData> mDisplayData;
};

}  // namespace aidl::vendor::qti::hardware::display::composer3
