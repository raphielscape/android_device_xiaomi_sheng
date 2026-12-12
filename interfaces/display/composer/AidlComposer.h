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

#include <aidl/android/hardware/graphics/composer3/BnComposer.h>
#include <utils/Mutex.h>

#include <condition_variable>
#include <mutex>

#include "AidlComposerClient.h"

namespace aidl::vendor::qti::hardware::display::composer3 {

using aidl::android::hardware::graphics::composer3::BnComposer;
using aidl::android::hardware::graphics::composer3::Capability;
using aidl::android::hardware::graphics::composer3::IComposerClient;

class AidlComposer final : public BnComposer {
 public:
  AidlComposer();
  ~AidlComposer() override;

  bool isInitialized() const { return initialized_; }

  binder_status_t dump(int fd, const char **args, uint32_t numArgs) override;
  ScopedAStatus createClient(std::shared_ptr<IComposerClient> *aidl_return) override;
  ScopedAStatus getCapabilities(std::vector<Capability> *aidl_return) override;

 protected:
  SpAIBinder createBinder() override;

 private:
  bool waitForClientDestroyedLocked(std::unique_lock<std::mutex> &lock);
  void onClientDestroyed();

  HWCSession *hwc_session_ = nullptr;
  bool initialized_ = false;
  std::mutex mClientMutex;
  bool mClientAlive GUARDED_BY(mClientMutex) = false;
  std::condition_variable mClientDestroyedCondition;
};

}  // namespace aidl::vendor::qti::hardware::display::composer3
