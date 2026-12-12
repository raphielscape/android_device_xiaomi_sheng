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

#include "AidlComposer.h"

#include <android/binder_ibinder_platform.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <string>
#include <unordered_set>

namespace aidl::vendor::qti::hardware::display::composer3 {

AidlComposer::AidlComposer() : hwc_session_(HWCSession::GetInstance()) {
  if (hwc_session_->Init() != 0) {
    ALOGE("Failed to initialize HWCSession");
  } else {
    initialized_ = true;
    ALOGI("Successfully initialized HWCSession, creating AidlComposer");
  }
}

AidlComposer::~AidlComposer() {
  if (initialized_) {
    hwc_session_->Deinit();
  }
}

ScopedAStatus AidlComposer::createClient(std::shared_ptr<IComposerClient> *aidl_return) {
  std::unique_lock<std::mutex> lock(mClientMutex);
  if (!waitForClientDestroyedLocked(lock)) {
    *aidl_return = nullptr;
    return ScopedAStatus::fromServiceSpecificError(HWC2_ERROR_NO_RESOURCES);
  }
  auto composer_client = ndk::SharedRefBase::make<AidlComposerClient>();
  if (!composer_client || !composer_client->init()) {
    *aidl_return = nullptr;
    return ScopedAStatus::fromServiceSpecificError(HWC2_ERROR_NO_RESOURCES);
  }

  composer_client->setOnClientDestroyed([this]() { onClientDestroyed(); });
  mClientAlive = true;
  *aidl_return = composer_client;
  return ScopedAStatus::ok();
}

binder_status_t AidlComposer::dump(int fd, const char ** /*args*/, uint32_t /*numArgs*/) {
  uint32_t len = 0;
  hwc_session_->Dump(&len, nullptr);
  std::string output(len + 1, '\0');
  hwc_session_->Dump(&len, output.data());
  if (write(fd, output.c_str(), len) < 0) {
    ALOGW("%s: write failed: %d", __FUNCTION__, errno);
  }
  return STATUS_OK;
}

ScopedAStatus AidlComposer::getCapabilities(std::vector<Capability> *aidl_return) {
  const std::array<Capability, 2> supported = {
      Capability::SIDEBAND_STREAM,
      Capability::PRESENT_FENCE_IS_NOT_RELIABLE,
  };

  uint32_t count = 0;
  hwc_session_->GetCapabilities(&count, nullptr);
  std::vector<int32_t> composer_caps(count);
  hwc_session_->GetCapabilities(&count, composer_caps.data());
  composer_caps.resize(count);

  std::unordered_set<int32_t> present(composer_caps.begin(), composer_caps.end());
  aidl_return->clear();
  for (auto cap : supported) {
    if (present.count(static_cast<int32_t>(cap)) > 0) {
      aidl_return->push_back(cap);
    }
  }
  return ScopedAStatus::ok();
}

bool AidlComposer::waitForClientDestroyedLocked(std::unique_lock<std::mutex> &lock) {
  if (mClientAlive) {
    using namespace std::chrono_literals;
    ALOGI("waiting for previous client to be destroyed");
    mClientDestroyedCondition.wait_for(lock, 5s, [this]() -> bool { return !mClientAlive; });
    if (mClientAlive) {
      ALOGE("previous client was not destroyed");
    }
  }
  return !mClientAlive;
}

void AidlComposer::onClientDestroyed() {
  std::lock_guard<std::mutex> lock(mClientMutex);
  mClientAlive = false;
  mClientDestroyedCondition.notify_all();
}

SpAIBinder AidlComposer::createBinder() {
  auto binder = BnComposer::createBinder();
  AIBinder_setInheritRt(binder.get(), true);
  return binder;
}

}  // namespace aidl::vendor::qti::hardware::display::composer3
