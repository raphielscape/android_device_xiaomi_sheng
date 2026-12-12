/*
 * Copyright (c) 2018-2021 The Linux Foundation. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *    * Redistributions of source code must retain the above copyright
 *      notice, this list of conditions and the following disclaimer.
 *    * Redistributions in binary form must reproduce the above
 *      copyright notice, this list of conditions and the following
 *      disclaimer in the documentation and/or other materials provided
 *      with the distribution.
 *    * Neither the name of The Linux Foundation. nor the names of its
 *      contributors may be used to endorse or promote products derived
 *      from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED "AS IS" AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
 * BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
 * OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 * IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <log/log.h>
#include <unistd.h>

#include <cerrno>
#include <string>

#include "AllocatorAidl.h"

using sheng::graphics::AllocatorAidl;
using sheng::graphics::QtiAllocator;

int main(int, char **) {
  // The stock KGSL driver probes asynchronously. Do not let the prebuilt
  // gralloc utility cache missing GPU alignment support for this process.
  int gpu_wait_attempts = 0;
  while (access("/dev/kgsl-3d0", F_OK) != 0 && gpu_wait_attempts++ < 100) {
    usleep(100000);
  }
  if (access("/dev/kgsl-3d0", F_OK) != 0) {
    ALOGE("KGSL unavailable after 10 seconds; retrying graphics service startup");
    return -ENODEV;
  }

  auto backend = android::sp<QtiAllocator>::make();
  auto aidl = ndk::SharedRefBase::make<AllocatorAidl>(backend);
  const std::string instance = std::string(AllocatorAidl::descriptor) + "/default";
  if (AServiceManager_addServiceWithFlags(
          aidl->asBinder().get(), instance.c_str(),
          AServiceManager_AddServiceFlag::ADD_SERVICE_ALLOW_ISOLATED) != STATUS_OK) {
    ALOGE("Cannot register AIDL graphics allocator");
    return -EINVAL;
  }
  ALOGI("Initialized qti-allocator AIDL");

  ABinderProcess_setThreadPoolMaxThreadCount(4);
  ABinderProcess_startThreadPool();
  ABinderProcess_joinThreadPool();

  return 0;
}
