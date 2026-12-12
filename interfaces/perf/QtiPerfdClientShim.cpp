// SPDX-License-Identifier: Apache-2.0
// Non-blocking no-op ABI shim for vendor/odm blobs linking libqti-perfd-client.so
// after retiring vendor.qti.hardware.perf-hal-service in favor of libperfmgr.

#include <cstddef>
#include <cstring>

struct PropVal {
    char value[92];
};

static void copyBounded(char* dst, std::size_t dstSize, const char* src) {
    if (dst == nullptr || dstSize == 0) return;
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    std::size_t i = 0;
    for (; i + 1 < dstSize && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

extern "C" {

int perf_lock_acq(int /*handle*/, int /*duration*/, int /*list*/[], int /*numArgs*/) {
    return -1;
}

int perf_lock_rel(int /*handle*/) {
    return -1;
}

int perf_hint(int /*hint*/, const char* /*pkg*/, int /*duration*/, int /*type*/) {
    return -1;
}

int perf_hint_acq_rel(int /*handle*/, int /*hint*/, const char* /*pkg*/,
                      int /*duration*/, int /*type*/, int /*numArgs*/, int /*list*/[]) {
    return -1;
}

int perf_hint_renew(int /*handle*/, int /*hint*/, const char* /*pkg*/,
                    int /*duration*/, int /*type*/, int /*numArgs*/, int /*list*/[]) {
    return -1;
}

int perf_hint_offload(int /*hint*/, const char* /*pkg*/, int /*duration*/,
                      int /*type*/, int /*numArgs*/, int /*list*/[]) {
    return -1;
}

int perf_lock_rel_offload(int /*handle*/) {
    return -1;
}

int perf_hint_acq_rel_offload(int /*handle*/, int /*hint*/, const char* /*pkg*/,
                              int /*duration*/, int /*type*/, int /*numArgs*/, int /*list*/[]) {
    return -1;
}

int perf_lock_acq_rel(int /*handle*/, int /*duration*/, int /*list*/[],
                      int /*numArgs*/, int /*reserveNumArgs*/) {
    return -1;
}

int perf_get_feedback(int /*req*/, const char* /*pkg*/) {
    return -1;
}

int perf_get_feedback_extn(int /*req*/, const char* /*pkg*/, int /*numArgs*/, int /*list*/[]) {
    return -1;
}

void perf_event(int /*eventId*/, const char* /*pkg*/, int /*numArgs*/, int /*list*/[]) {}

void perf_event_offload(int /*eventId*/, const char* /*pkg*/, int /*numArgs*/, int /*list*/[]) {}

int perf_lock_use_profile(int /*handle*/, int /*profile*/) {
    return -1;
}

void perf_lock_cmd(int /*cmd*/) {}

double get_perf_hal_ver(void) {
    return 2.3;
}

PropVal perf_get_prop(const char* /*prop*/, const char* def_val) {
    PropVal out{};
    copyBounded(out.value, sizeof(out.value), def_val);
    return out;
}

PropVal perf_wait_get_prop(const char* prop, const char* def_val) {
    return perf_get_prop(prop, def_val);
}

int perf_get_prop_extn(const char* /*prop*/, char* buf, std::size_t len, const char* def_val) {
    copyBounded(buf, len, def_val);
    return -1;
}

const char* perf_sync_request(int /*cmd*/) {
    return nullptr;
}

}  // extern "C"
