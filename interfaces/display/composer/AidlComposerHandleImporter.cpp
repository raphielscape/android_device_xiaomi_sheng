/*
 * Copyright (c) 2019, 2021 The Linux Foundation. All rights reserved.
 * Not a Contribution.
 *
 * Copyright (C) 2017 The Android Open Source Project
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
 * Changes from Qualcomm Innovation Center are provided under the following license:
 *
 * Copyright (c) 2022 Qualcomm Innovation Center, Inc. All rights reserved.
 * SPDX-License-Identifier: BSD-3-Clause-Clear
 */

#include "AidlComposerHandleImporter.h"

#include <cutils/properties.h>
#include <log/log.h>

#include <algorithm>

#include "display_properties.h"

namespace aidl::vendor::qti::hardware::display::composer3 {

using ::android::hardware::graphics::mapper::V4_0::Error;

ComposerHandleImporter::ComposerHandleImporter() : mInitialized(false) {}

void ComposerHandleImporter::initialize() {
  if (mInitialized) {
    return;
  }

  mMapper = IMapper::getService();
  if (mMapper == nullptr) {
    ALOGE("%s: cannot access graphics mapper HAL!", __FUNCTION__);
    return;
  }

  enable_memory_mapping_ = (property_get_bool("vendor.display.enable_memory_mapping", 0) == 1);
  mInitialized = true;
}

void ComposerHandleImporter::cleanup() {
  Mutex::Autolock lock(mLock);
  mMapper.clear();
  mInitialized = false;
}

void ComposerHandleImporter::InoFdMapInsert(int fd) {
  struct stat buf1;
  if (fstat(fd, &buf1)) {
    ALOGW("Fstat failed! fd=%d", fd);
    return;
  }
  uint64_t ino = static_cast<uint64_t>(buf1.st_ino);
  ALOGV("insert fd=%d, ino=%lu", fd, ino);
  ino_fds_map_[ino].push_back(fd);
  if (ino_fds_map_.size() > MAX_INO_VALS) {
    ALOGW("ino allocation count=%zu", ino_fds_map_.size());
  }
}

void ComposerHandleImporter::InoFdMapRemove(int fd) {
  struct stat buf1;
  if (fstat(fd, &buf1)) {
    ALOGW("Fstat failed! fd=%d", fd);
    return;
  }
  uint64_t ino = static_cast<uint64_t>(buf1.st_ino);
  // find(), not operator[]: a miss must not insert an empty entry that is never erased.
  auto map_it = ino_fds_map_.find(ino);
  if (map_it == ino_fds_map_.end()) {
    ALOGW("Ino value not found! Should not happen. ino=%lu", ino);
    return;
  }
  std::vector<uint32_t> *fds = &map_it->second;
  auto it = std::find(fds->begin(), fds->end(), static_cast<uint32_t>(fd));
  if (it == fds->end()) {
    ALOGW("Ino value not found! Should not happen. ino=%lu, size=%zu", ino, fds->size());
    return;
  }
  ALOGV("remove fd=%d, ino=%lu", fd, ino);
  fds->erase(it);
  if (fds->empty()) {
    ino_fds_map_.erase(ino);
  }
  if (ino_fds_map_.size() > MAX_INO_VALS) {
    ALOGW("allocation count=%zu", ino_fds_map_.size());
  }
}

bool ComposerHandleImporter::importBuffer(buffer_handle_t &handle) {
  if (!handle) {
    return true;
  }

  if (!handle->numFds && !handle->numInts) {
    handle = nullptr;
    return true;
  }

  Mutex::Autolock lock(mLock);
  if (!mInitialized) {
    initialize();
  }

  if (mMapper == nullptr) {
    ALOGE("%s: mMapper is null!", __FUNCTION__);
    return false;
  }

  Error error = Error::NONE;
  buffer_handle_t importedHandle = nullptr;
  auto ret = mMapper->importBuffer(hidl_handle(handle),
                                   [&](const auto &tmpError, const auto &tmpBufferHandle) {
                                     error = tmpError;
                                     importedHandle = static_cast<buffer_handle_t>(tmpBufferHandle);
                                   });

  if (!ret.isOk()) {
    ALOGE("%s: mapper importBuffer failed: %s", __FUNCTION__, ret.description().c_str());
    return false;
  }

  if (error != Error::NONE) {
    return false;
  }

  handle = importedHandle;
  if (enable_memory_mapping_) {
    for (int i = 0; i < handle->numFds; i++) {
      InoFdMapInsert(handle->data[i]);
    }
  }
  return true;
}

void ComposerHandleImporter::freeBuffer(buffer_handle_t handle) {
  if (!handle) {
    return;
  }

  Mutex::Autolock lock(mLock);
  if (mMapper == nullptr) {
    ALOGE("%s: mMapper is null!", __FUNCTION__);
    return;
  }

  if (enable_memory_mapping_) {
    for (int i = 0; i < handle->numFds; i++) {
      InoFdMapRemove(handle->data[i]);
    }
  }

  auto ret = mMapper->freeBuffer(const_cast<native_handle_t *>(handle));
  if (!ret.isOk()) {
    ALOGE("%s: mapper freeBuffer failed: %s", __FUNCTION__, ret.description().c_str());
  }
}

}  // namespace aidl::vendor::qti::hardware::display::composer3
