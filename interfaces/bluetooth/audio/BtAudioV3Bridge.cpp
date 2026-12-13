// SPDX-License-Identifier: Apache-2.0
#include "BtAudioV3Bridge.h"

#include <android/binder_parcel.h>
#include <android/binder_parcel_utils.h>
#include <android/binder_status.h>
#include <dlfcn.h>
#include <log/log.h>

#include <mutex>
#include <string_view>
#include <utility>

namespace sheng::btaudio {
namespace {

::ndk::ScopedAStatus fromBinderStatus(binder_status_t status) {
    return status == STATUS_OK ? ::ndk::ScopedAStatus::ok()
                               : ::ndk::ScopedAStatus::fromStatus(status);
}

bool usesV3LeAudioCodec(const bt3::LeAudioCodecConfiguration& codec) {
    return codec.getTag() == bt3::LeAudioCodecConfiguration::aptxAdaptiveLeConfig;
}

// CodecType values that the V2 backend does not define.
bool isV3OnlyCodecType(bt3::CodecType type) {
    return type == bt3::CodecType::APTX_ADAPTIVE_LE || type == bt3::CodecType::APTX_ADAPTIVE_LEX;
}

template <typename WriteIn, typename ReadOut>
::ndk::ScopedAStatus forwardCall(AIBinder* target, transaction_code_t code, WriteIn writeIn,
                                 ReadOut readOut) {
    if (target == nullptr) {
        return ::ndk::ScopedAStatus::fromExceptionCode(EX_NULL_POINTER);
    }
    ::ndk::ScopedAParcel in;
    ::ndk::ScopedAParcel out;
    binder_status_t st = AIBinder_prepareTransaction(target, in.getR());
    if (st != STATUS_OK) return fromBinderStatus(st);

    st = writeIn(in.get());
    if (st != STATUS_OK) return fromBinderStatus(st);

    st = AIBinder_transact(target, code, in.getR(), out.getR(), 0);
    if (st != STATUS_OK) return fromBinderStatus(st);

    ::ndk::ScopedAStatus status;
    st = AParcel_readStatusHeader(out.get(), status.getR());
    if (st != STATUS_OK) return fromBinderStatus(st);
    if (!status.isOk()) return status;

    st = readOut(out.get());
    if (st != STATUS_OK) return fromBinderStatus(st);
    return ::ndk::ScopedAStatus::ok();
}

}  // namespace

bool isUnsupportedV3AudioConfig(const bt3::AudioConfiguration& config) {
    using Tag = bt3::AudioConfiguration::Tag;
    switch (config.getTag()) {
        case Tag::a2dpConfig: {
            const auto& codec = config.get<Tag::a2dpConfig>();
            return isV3OnlyCodecType(codec.codecType);
        }
        case Tag::leAudioConfig: {
            const auto& le = config.get<Tag::leAudioConfig>();
            return isV3OnlyCodecType(le.codecType) || usesV3LeAudioCodec(le.leAudioCodecConfig);
        }
        case Tag::leAudioBroadcastConfig: {
            const auto& bc = config.get<Tag::leAudioBroadcastConfig>();
            if (isV3OnlyCodecType(bc.codecType)) return true;
            for (const auto& entry : bc.streamMap) {
                if (usesV3LeAudioCodec(entry.leAudioCodecConfig)) return true;
            }
            return false;
        }
        default:
            return false;
    }
}

std::vector<bt3::LatencyMode> filterV2LatencyModes(const std::vector<bt3::LatencyMode>& modes) {
    std::vector<bt3::LatencyMode> filtered;
    filtered.reserve(modes.size());
    for (const bt3::LatencyMode mode : modes) {
        if (mode == bt3::LatencyMode::UNKNOWN || mode == bt3::LatencyMode::LOW_LATENCY ||
            mode == bt3::LatencyMode::FREE) {
            filtered.push_back(mode);
        }
    }
    return filtered;
}

BluetoothAudioProviderV3::BluetoothAudioProviderV3(::ndk::SpAIBinder v2Provider)
    : v2Provider_(std::move(v2Provider)) {}

::ndk::ScopedAStatus BluetoothAudioProviderV3::endSession() {
    return forwardCall(
        v2Provider_.get(), TRANSACTION_endSession, [](AParcel*) { return STATUS_OK; },
        [](const AParcel*) { return STATUS_OK; });
}

::ndk::ScopedAStatus BluetoothAudioProviderV3::startSession(
    const std::shared_ptr<bt3::IBluetoothAudioPort>& in_hostIf,
    const bt3::AudioConfiguration& in_audioConfig,
    const std::vector<bt3::LatencyMode>& in_supportedLatencyModes,
    fmq::MQDescriptor<int8_t, fmq::SynchronizedReadWrite>* _aidl_return) {
    if (!in_hostIf || !_aidl_return) {
        return ::ndk::ScopedAStatus::fromExceptionCode(EX_NULL_POINTER);
    }
    if (isUnsupportedV3AudioConfig(in_audioConfig)) {
        return ::ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    const auto modes = filterV2LatencyModes(in_supportedLatencyModes);
    return forwardCall(
        v2Provider_.get(), TRANSACTION_startSession,
        [&](AParcel* in) -> binder_status_t {
            binder_status_t st = ::ndk::AParcel_writeData(in, in_hostIf);
            if (st != STATUS_OK) return st;
            st = ::ndk::AParcel_writeData(in, in_audioConfig);
            if (st != STATUS_OK) return st;
            return ::ndk::AParcel_writeData(in, modes);
        },
        [&](const AParcel* out) { return ::ndk::AParcel_readData(out, _aidl_return); });
}

::ndk::ScopedAStatus BluetoothAudioProviderV3::streamStarted(bt3::BluetoothAudioStatus in_status) {
    return forwardCall(
        v2Provider_.get(), TRANSACTION_streamStarted,
        [&](AParcel* in) { return ::ndk::AParcel_writeData(in, in_status); },
        [](const AParcel*) { return STATUS_OK; });
}

::ndk::ScopedAStatus BluetoothAudioProviderV3::streamSuspended(bt3::BluetoothAudioStatus in_status) {
    return forwardCall(
        v2Provider_.get(), TRANSACTION_streamSuspended,
        [&](AParcel* in) { return ::ndk::AParcel_writeData(in, in_status); },
        [](const AParcel*) { return STATUS_OK; });
}

::ndk::ScopedAStatus BluetoothAudioProviderV3::updateAudioConfiguration(
    const bt3::AudioConfiguration& in_audioConfig) {
    if (isUnsupportedV3AudioConfig(in_audioConfig)) {
        return ::ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }
    return forwardCall(
        v2Provider_.get(), TRANSACTION_updateAudioConfiguration,
        [&](AParcel* in) { return ::ndk::AParcel_writeData(in, in_audioConfig); },
        [](const AParcel*) { return STATUS_OK; });
}

::ndk::ScopedAStatus BluetoothAudioProviderV3::setLowLatencyModeAllowed(bool in_allowed) {
    return forwardCall(
        v2Provider_.get(), TRANSACTION_setLowLatencyModeAllowed,
        [&](AParcel* in) { return ::ndk::AParcel_writeData(in, in_allowed); },
        [](const AParcel*) { return STATUS_OK; });
}

BluetoothAudioProviderFactoryV3::BluetoothAudioProviderFactoryV3(::ndk::SpAIBinder v2Factory)
    : v2Factory_(std::move(v2Factory)) {}

::ndk::ScopedAStatus BluetoothAudioProviderFactoryV3::getProviderCapabilities(
    bt3::SessionType in_sessionType, std::vector<bt3::AudioCapabilities>* _aidl_return) {
    if (!_aidl_return) {
        return ::ndk::ScopedAStatus::fromExceptionCode(EX_NULL_POINTER);
    }
    return forwardCall(
        v2Factory_.get(), TRANSACTION_getProviderCapabilities,
        [&](AParcel* in) { return ::ndk::AParcel_writeData(in, in_sessionType); },
        [&](const AParcel* out) { return ::ndk::AParcel_readData(out, _aidl_return); });
}

::ndk::ScopedAStatus BluetoothAudioProviderFactoryV3::openProvider(
    bt3::SessionType in_sessionType,
    std::shared_ptr<bt3::IBluetoothAudioProvider>* _aidl_return) {
    if (!_aidl_return) {
        return ::ndk::ScopedAStatus::fromExceptionCode(EX_NULL_POINTER);
    }
    *_aidl_return = nullptr;
    ::ndk::SpAIBinder v2Provider;
    auto status = forwardCall(
        v2Factory_.get(), TRANSACTION_openProvider,
        [&](AParcel* in) { return ::ndk::AParcel_writeData(in, in_sessionType); },
        [&](const AParcel* out) { return ::ndk::AParcel_readNullableStrongBinder(out, &v2Provider); });
    if (status.isOk() && v2Provider.get() != nullptr) {
        *_aidl_return =
            ::ndk::SharedRefBase::make<BluetoothAudioProviderV3>(std::move(v2Provider));
    }
    return status;
}

}  // namespace sheng::btaudio

#ifndef SHENG_BTAUDIO_HOST_TEST
namespace {
constexpr std::string_view kDefaultFactoryInstance =
    "android.hardware.bluetooth.audio.IBluetoothAudioProviderFactory/default";
using AddServiceFn = binder_status_t (*)(AIBinder*, const char*);

AddServiceFn resolveAddService() {
    if (void* sym = dlvsym(RTLD_NEXT, "AServiceManager_addService", "LIBBINDER_NDK")) {
        return reinterpret_cast<AddServiceFn>(sym);
    }
    return reinterpret_cast<AddServiceFn>(dlsym(RTLD_NEXT, "AServiceManager_addService"));
}
}  // namespace

extern "C" __attribute__((visibility("default"))) binder_status_t AServiceManager_addService(
    AIBinder* binder, const char* instance) {
    static AddServiceFn realAddService = resolveAddService();
    if (!realAddService) {
        ALOGE("Cannot resolve libbinder_ndk AServiceManager_addService");
        return STATUS_UNKNOWN_ERROR;
    }

    if (binder && instance && sheng::btaudio::kDefaultFactoryInstance == instance) {
        static std::mutex lock;
        static std::shared_ptr<sheng::btaudio::BluetoothAudioProviderFactoryV3> v3Factory;
        std::lock_guard<std::mutex> guard(lock);
        AIBinder_incStrong(binder);
        auto factory = ::ndk::SharedRefBase::make<sheng::btaudio::BluetoothAudioProviderFactoryV3>(
            ::ndk::SpAIBinder(binder));
        ::ndk::SpAIBinder v3Binder = factory->asBinder();
        binder_status_t status = realAddService(v3Binder.get(), instance);
        if (status == STATUS_OK) {
            v3Factory = std::move(factory);
            ALOGI("Registered Bluetooth Audio AIDL V3 bridge over QTI V2 backend");
        }
        return status;
    }

    return realAddService(binder, instance);
}
#endif
