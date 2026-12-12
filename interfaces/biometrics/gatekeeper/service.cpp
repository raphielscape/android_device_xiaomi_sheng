// SPDX-License-Identifier: Apache-2.0
#include "GatekeeperWire.h"

#include <aidl/android/hardware/gatekeeper/BnGatekeeper.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <android/hardware/gatekeeper/1.0/IGatekeeper.h>
#include <dlfcn.h>
#include <log/log.h>

#include <limits>
#include <string>
#include <utility>
#include <vector>

using aidl::android::hardware::gatekeeper::BnGatekeeper;
using aidl::android::hardware::gatekeeper::GatekeeperEnrollResponse;
using aidl::android::hardware::gatekeeper::GatekeeperVerifyResponse;
using aidl::android::hardware::security::keymint::HardwareAuthenticatorType;
using android::hardware::hidl_vec;
using android::hardware::gatekeeper::V1_0::GatekeeperResponse;
using android::hardware::gatekeeper::V1_0::GatekeeperStatusCode;
using LegacyGatekeeper = android::hardware::gatekeeper::V1_0::IGatekeeper;
using ndk::ScopedAStatus;

namespace {
using Bytes = std::vector<uint8_t>;

hidl_vec<uint8_t> viewOf(const Bytes& bytes) {
    hidl_vec<uint8_t> view;
    if (!bytes.empty()) view.setToExternal(const_cast<uint8_t*>(bytes.data()), bytes.size());
    return view;
}

class ShengGatekeeper final : public BnGatekeeper {
  public:
    explicit ShengGatekeeper(android::sp<LegacyGatekeeper> backend) : backend_(std::move(backend)) {}

    ScopedAStatus enroll(int32_t uid, const Bytes& currentHandle, const Bytes& currentPassword,
                         const Bytes& desiredPassword, GatekeeperEnrollResponse* out) override {
        *out = {};
        if (desiredPassword.empty() ||
            (!currentHandle.empty() && currentHandle.size() != sheng::gatekeeper::kPasswordHandleSize)) {
            return failure();
        }
        return invoke([&](const auto& cb) {
            return backend_->enroll(uid, viewOf(currentHandle), viewOf(currentPassword),
                                    viewOf(desiredPassword), cb);
        }, [&](const GatekeeperResponse& r) {
            if (r.code == GatekeeperStatusCode::ERROR_RETRY_TIMEOUT) return retry(r, out);
            if (r.code != GatekeeperStatusCode::STATUS_OK) return failure();
            if (!sheng::gatekeeper::readSecureUserId(r.data.data(), r.data.size(), &out->secureUserId)) {
                return failure();
            }
            out->statusCode = STATUS_OK;
            out->data.assign(r.data.begin(), r.data.end());
            return ScopedAStatus::ok();
        });
    }

    ScopedAStatus verify(int32_t uid, int64_t challenge, const Bytes& enrolledHandle,
                         const Bytes& providedPassword, GatekeeperVerifyResponse* out) override {
        *out = {};
        if (enrolledHandle.size() != sheng::gatekeeper::kPasswordHandleSize || providedPassword.empty()) {
            return failure();
        }
        return invoke([&](const auto& cb) {
            return backend_->verify(uid, challenge, viewOf(enrolledHandle), viewOf(providedPassword), cb);
        }, [&](const GatekeeperResponse& r) {
            if (r.code == GatekeeperStatusCode::ERROR_RETRY_TIMEOUT) return retry(r, out);
            if (r.code != GatekeeperStatusCode::STATUS_OK && r.code != GatekeeperStatusCode::STATUS_REENROLL) {
                return failure();
            }
            sheng::gatekeeper::AuthToken token;
            if (!sheng::gatekeeper::readAuthToken(r.data.data(), r.data.size(), &token)) return failure();
            out->statusCode = static_cast<int32_t>(r.code);
            auto& hat = out->hardwareAuthToken;
            hat.challenge = token.challenge;
            hat.userId = token.userId;
            hat.authenticatorId = token.authenticatorId;
            hat.authenticatorType = static_cast<HardwareAuthenticatorType>(token.authenticatorType);
            hat.timestamp.milliSeconds = token.timestamp;
            hat.mac.assign(token.mac.begin(), token.mac.end());
            return ScopedAStatus::ok();
        });
    }

    ScopedAStatus deleteUser(int32_t uid) override {
        return invoke([&](const auto& cb) { return backend_->deleteUser(uid, cb); }, deletionStatus);
    }
    ScopedAStatus deleteAllUsers() override {
        return invoke([&](const auto& cb) { return backend_->deleteAllUsers(cb); }, deletionStatus);
    }

  private:
    template <typename Call, typename Convert>
    static ScopedAStatus invoke(Call call, Convert convert) {
        auto status = failure();
        const auto transport = call([&](const GatekeeperResponse& r) { status = convert(r); });
        if (!transport.isOk()) return failure();
        return status;
    }

    template <typename Response>
    static ScopedAStatus retry(const GatekeeperResponse& r, Response* out) {
        if (r.timeout == 0 || r.timeout > std::numeric_limits<int32_t>::max()) return failure();
        out->statusCode = ERROR_RETRY_TIMEOUT;
        out->timeoutMs = static_cast<int32_t>(r.timeout);
        return ScopedAStatus::ok();
    }

    static ScopedAStatus deletionStatus(const GatekeeperResponse& r) {
        if (r.code == GatekeeperStatusCode::STATUS_OK) return ScopedAStatus::ok();
        if (r.code == GatekeeperStatusCode::ERROR_NOT_IMPLEMENTED) {
            return ScopedAStatus::fromServiceSpecificError(ERROR_NOT_IMPLEMENTED);
        }
        return failure();
    }

    static ScopedAStatus failure() {
        return ScopedAStatus::fromServiceSpecificError(ERROR_GENERAL_FAILURE);
    }

    const android::sp<LegacyGatekeeper> backend_;
};
}  // namespace

int main() {
    // Keep the stock passthrough implementation loaded for the lifetime of the service.
    void* impl = dlopen("/vendor/lib64/hw/android.hardware.gatekeeper@1.0-impl-qti.so",
                        RTLD_NOW | RTLD_LOCAL);
    if (impl == nullptr) {
        ALOGE("Cannot load QTI Gatekeeper: %s", dlerror());
        return 1;
    }
    using Fetch = LegacyGatekeeper* (*)(const char*);
    auto fetch = reinterpret_cast<Fetch>(dlsym(impl, "HIDL_FETCH_IGatekeeper"));
    if (fetch == nullptr) {
        ALOGE("QTI Gatekeeper factory is unavailable");
        return 1;
    }
    android::sp<LegacyGatekeeper> backend(fetch("default"));
    if (backend == nullptr) {
        ALOGE("Cannot load the QTI Gatekeeper backend");
        return 1;
    }
    // Like the stock early_hal service, serialize calls into the TEE implementation.
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto service = ndk::SharedRefBase::make<ShengGatekeeper>(std::move(backend));
    const std::string instance = std::string(BnGatekeeper::descriptor) + "/default";
    if (AServiceManager_addService(service->asBinder().get(), instance.c_str()) != STATUS_OK) {
        ALOGE("Cannot register AIDL Gatekeeper");
        return 1;
    }
    ABinderProcess_joinThreadPool();
    return 1;
}
