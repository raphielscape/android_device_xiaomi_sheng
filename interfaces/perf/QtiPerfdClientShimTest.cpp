// SPDX-License-Identifier: Apache-2.0

#include <cassert>
#include <cstddef>
#include <cstring>
#include <iostream>

struct PropVal {
    char value[92];
};

extern "C" {
int perf_lock_acq(int handle, int duration, int list[], int numArgs);
int perf_lock_rel(int handle);
int perf_hint(int hint, const char* pkg, int duration, int type);
int perf_hint_acq_rel(int handle, int hint, const char* pkg, int duration, int type, int numArgs, int list[]);
int perf_hint_renew(int handle, int hint, const char* pkg, int duration, int type, int numArgs, int list[]);
int perf_hint_offload(int hint, const char* pkg, int duration, int type, int numArgs, int list[]);
int perf_lock_rel_offload(int handle);
int perf_hint_acq_rel_offload(int handle, int hint, const char* pkg, int duration, int type, int numArgs, int list[]);
int perf_lock_acq_rel(int handle, int duration, int list[], int numArgs, int reserveNumArgs);
int perf_get_feedback(int req, const char* pkg);
int perf_get_feedback_extn(int req, const char* pkg, int numArgs, int list[]);
void perf_event(int eventId, const char* pkg, int numArgs, int list[]);
void perf_event_offload(int eventId, const char* pkg, int numArgs, int list[]);
int perf_lock_use_profile(int handle, int profile);
void perf_lock_cmd(int cmd);
double get_perf_hal_ver(void);
PropVal perf_get_prop(const char* prop, const char* def_val);
PropVal perf_wait_get_prop(const char* prop, const char* def_val);
int perf_get_prop_extn(const char* prop, char* buf, std::size_t len, const char* def_val);
const char* perf_sync_request(int cmd);
}

int main() {
    int dummy[2] = {0x40800000, 1000};
    assert(perf_lock_acq(0, 100, dummy, 2) == -1);
    assert(perf_lock_rel(1) == -1);
    assert(perf_hint(0x1080, "com.example", 100, 1) == -1);
    assert(perf_hint_acq_rel(0, 0x1080, "com.example", 100, 1, 2, dummy) == -1);
    assert(perf_hint_renew(1, 0x1080, "com.example", 100, 1, 2, dummy) == -1);
    assert(perf_hint_offload(0x1080, "com.example", 100, 1, 2, dummy) == -1);
    assert(perf_lock_rel_offload(1) == -1);
    assert(perf_hint_acq_rel_offload(0, 0x1080, "com.example", 100, 1, 2, dummy) == -1);
    assert(perf_lock_acq_rel(0, 100, dummy, 2, 0) == -1);
    assert(perf_get_feedback(1, "com.example") == -1);
    assert(perf_get_feedback_extn(1, "com.example", 2, dummy) == -1);
    perf_event(1, "com.example", 2, dummy);
    perf_event_offload(1, "com.example", 2, dummy);
    assert(perf_lock_use_profile(0, 1) == -1);
    perf_lock_cmd(1);
    assert(get_perf_hal_ver() == 2.3);
    assert(perf_sync_request(1) == nullptr);

    PropVal p = perf_get_prop("ro.vendor.perf.x", "fallback");
    assert(std::strcmp(p.value, "fallback") == 0);

    PropVal pNull = perf_wait_get_prop("ro.vendor.perf.x", nullptr);
    assert(pNull.value[0] == '\0');

    char longStr[128];
    std::memset(longStr, 'A', sizeof(longStr) - 1);
    longStr[sizeof(longStr) - 1] = '\0';
    PropVal pTrunc = perf_get_prop("ro.vendor.perf.x", longStr);
    assert(std::strlen(pTrunc.value) == sizeof(pTrunc.value) - 1);

    char smallBuf[5] = {'x', 'x', 'x', 'x', 'x'};
    assert(perf_get_prop_extn("k", smallBuf, sizeof(smallBuf), "123456789") == -1);
    assert(std::strcmp(smallBuf, "1234") == 0);
    assert(perf_get_prop_extn("k", nullptr, 10, "abc") == -1);
    assert(perf_get_prop_extn("k", smallBuf, 0, "abc") == -1);

    std::cout << "QtiPerfdClientShimTest passed.\n";
    return 0;
}
