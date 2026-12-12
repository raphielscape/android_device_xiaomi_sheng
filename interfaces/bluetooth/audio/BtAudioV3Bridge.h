// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <aidl/android/hardware/bluetooth/audio/BnBluetoothAudioProvider.h>
#include <aidl/android/hardware/bluetooth/audio/BnBluetoothAudioProviderFactory.h>
#include <android/binder_ibinder.h>

#include <memory>
#include <vector>

namespace sheng::btaudio {

namespace bt3 = ::aidl::android::hardware::bluetooth::audio;
namespace fmq = ::aidl::android::hardware::common::fmq;

bool isUnsupportedV3AudioConfig(const bt3::AudioConfiguration& config);
std::vector<bt3::LatencyMode> filterV2LatencyModes(const std::vector<bt3::LatencyMode>& modes);

class BluetoothAudioProviderV3 final : public bt3::BnBluetoothAudioProvider {
  public:
    explicit BluetoothAudioProviderV3(::ndk::SpAIBinder v2Provider);

    ::ndk::ScopedAStatus endSession() override;
    ::ndk::ScopedAStatus startSession(
        const std::shared_ptr<bt3::IBluetoothAudioPort>& in_hostIf,
        const bt3::AudioConfiguration& in_audioConfig,
        const std::vector<bt3::LatencyMode>& in_supportedLatencyModes,
        fmq::MQDescriptor<int8_t, fmq::SynchronizedReadWrite>* _aidl_return) override;
    ::ndk::ScopedAStatus streamStarted(bt3::BluetoothAudioStatus in_status) override;
    ::ndk::ScopedAStatus streamSuspended(bt3::BluetoothAudioStatus in_status) override;
    ::ndk::ScopedAStatus updateAudioConfiguration(
        const bt3::AudioConfiguration& in_audioConfig) override;
    ::ndk::ScopedAStatus setLowLatencyModeAllowed(bool in_allowed) override;

  private:
    const ::ndk::SpAIBinder v2Provider_;
};

class BluetoothAudioProviderFactoryV3 final : public bt3::BnBluetoothAudioProviderFactory {
  public:
    explicit BluetoothAudioProviderFactoryV3(::ndk::SpAIBinder v2Factory);

    ::ndk::ScopedAStatus getProviderCapabilities(
        bt3::SessionType in_sessionType,
        std::vector<bt3::AudioCapabilities>* _aidl_return) override;
    ::ndk::ScopedAStatus openProvider(
        bt3::SessionType in_sessionType,
        std::shared_ptr<bt3::IBluetoothAudioProvider>* _aidl_return) override;

  private:
    const ::ndk::SpAIBinder v2Factory_;
};

}  // namespace sheng::btaudio
