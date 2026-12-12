// SPDX-License-Identifier: Apache-2.0

#include "ThermalService.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <cstdlib>

using aidl::android::hardware::thermal::implementation::ThermalService;

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(4);
    auto service = ndk::SharedRefBase::make<ThermalService>();
    const std::string instance = std::string(ThermalService::descriptor) + "/default";
    binder_status_t status =
        AServiceManager_addService(service->asBinder().get(), instance.c_str());
    if (status != STATUS_OK) {
        LOG(FATAL) << "Failed to register " << instance << ": " << status;
    }
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}
