// SPDX-License-Identifier: Apache-2.0
// Synthetic metadata only. Checks the QCFA JPEG and 60 fps PRIVATE bridges in correctedMetadata.
#define SHENG_CAMERA_TEST
#include "CameraModule.cpp"
#include <camera_metadata_hidden.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::abort(); } } while (0)

namespace {
constexpr uint32_t kIsQcfa = 0x80000000, kDimension = 0x80000001, kPrivateStreams = 0x80000002,
                   kHfrTable = 0x80010000;
OemCameraModule fakeModule{};
OemCameraApi& fake = fakeModule.api;

const char* sectionName(const vendor_tag_ops_t*, uint32_t tag) {
    return (tag >> 16) == 0x8000 ? "org.codeaurora.qcamera3.quadra_cfa"
                                 : "org.quic.camera2.customhfrfps.info";
}
const char* tagName(const vendor_tag_ops_t*, uint32_t tag) {
    switch (tag) {
        case kIsQcfa: return "is_qcfa_sensor";
        case kDimension: return "qcfa_dimension";
        case kPrivateStreams: return "availableStreamConfigurations";
        default: return "CustomHFRFpsTable";
    }
}
int tagType(const vendor_tag_ops_t*, uint32_t tag) { return tag == kIsQcfa ? TYPE_BYTE : TYPE_INT32; }
void fakeVendorTags(vendor_tag_ops_t* ops) {
    ops->get_tag_count = [](const vendor_tag_ops_t*) { return 4; };
    ops->get_all_tags = [](const vendor_tag_ops_t*, uint32_t* tags) {
        tags[0] = kIsQcfa; tags[1] = kDimension; tags[2] = kPrivateStreams; tags[3] = kHfrTable;
    };
    ops->get_section_name = sectionName;
    ops->get_tag_name = tagName;
    ops->get_tag_type = tagType;
}

struct Fixture {
    bool qcfa = true;
    int32_t w = 8160, h = 6120;
    bool declared = true, alreadyOutput = false, hfr = true;
    int32_t jpegMax = 12'000'000;
};
std::vector<int32_t> baseConfigs(const Fixture& f) {
    std::vector<int32_t> c = {35, 4080, 3060, 0, 33, 4080, 3060, 0};
    if (f.alreadyOutput) c.insert(c.end(), {33, f.w, f.h, 0});
    return c;
}
camera_metadata_t* make(const Fixture& f) {
    auto* m = allocate_camera_metadata(32, 4096);
    CHECK(m);
    uint8_t facing = ANDROID_LENS_FACING_BACK, yes = f.qcfa;
    int32_t orientation = 90;
    CHECK(!add_camera_metadata_entry(m, ANDROID_LENS_FACING, &facing, 1));
    CHECK(!add_camera_metadata_entry(m, ANDROID_SENSOR_ORIENTATION, &orientation, 1));
    auto configs = baseConfigs(f);
    CHECK(!add_camera_metadata_entry(m, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, configs.data(), configs.size()));
    CHECK(!add_camera_metadata_entry(m, ANDROID_JPEG_MAX_SIZE, &f.jpegMax, 1));
    CHECK(!add_camera_metadata_entry(m, kIsQcfa, &yes, 1));
    int32_t dim[2] = {f.w, f.h};
    CHECK(!add_camera_metadata_entry(m, kDimension, dim, 2));
    int32_t priv[4] = {33, f.declared ? f.w : 1, f.declared ? f.h : 1, 0};
    CHECK(!add_camera_metadata_entry(m, kPrivateStreams, priv, 4));
    if (f.hfr) {
        int32_t table[8] = {1920, 1080, 60, 0, 1280, 720, 120, 0};
        CHECK(!add_camera_metadata_entry(m, kHfrTable, table, 8));
        int32_t ranges[4] = {15, 30, 30, 30};
        CHECK(!add_camera_metadata_entry(m, ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, ranges, 4));
        int64_t dur[12] = {34, 1920, 1080, 33333333, 34, 3840, 2160, 33333333, 34, 1280, 720, 33333333};
        CHECK(!add_camera_metadata_entry(m, ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, dur, 12));
    }
    return m;
}
std::vector<int32_t> ints(const camera_metadata_t* m, uint32_t tag) {
    camera_metadata_ro_entry_t e{};
    CHECK(!find_camera_metadata_ro_entry(m, tag, &e) && e.type == TYPE_INT32);
    return {e.data.i32, e.data.i32 + e.count};
}
std::vector<int64_t> longs(const camera_metadata_t* m, uint32_t tag) {
    camera_metadata_ro_entry_t e{};
    CHECK(!find_camera_metadata_ro_entry(m, tag, &e) && e.type == TYPE_INT64);
    return {e.data.i64, e.data.i64 + e.count};
}
bool has(const std::vector<int32_t>& v, int32_t a, int32_t b, int32_t c, int32_t d) {
    for (size_t i = 0; i + 3 < v.size(); i += 4)
        if (v[i] == a && v[i + 1] == b && v[i + 2] == c && v[i + 3] == d) return true;
    return false;
}
// Input metadata is never modified by the bridge; each entry compares equal afterwards.
void unchanged(const camera_metadata_t* a, const camera_metadata_t* b, uint32_t skipA = 0, uint32_t skipB = 0,
               uint32_t skipC = 0, uint32_t skipD = 0) {
    for (size_t i = 0; i < get_camera_metadata_entry_count(a); ++i) {
        camera_metadata_ro_entry_t x{}, y{};
        CHECK(!get_camera_metadata_ro_entry(a, i, &x));
        if (x.tag == ANDROID_SENSOR_ORIENTATION || x.tag == skipA || x.tag == skipB || x.tag == skipC || x.tag == skipD) continue;
        CHECK(!find_camera_metadata_ro_entry(b, x.tag, &y));
        CHECK(x.type == y.type && x.count == y.count);
        CHECK(!std::memcmp(x.data.u8, y.data.u8, x.count * camera_metadata_type_size[x.type]));
    }
}
const camera_metadata_t* run(camera_metadata_t* in, int expect) {
    const camera_metadata_t* out = nullptr;
    CHECK(correctedMetadata(in, &out) == expect);
    return out;
}
}  // namespace

int main() {
    fake.get_vendor_tag_ops = fakeVendorTags;
    original = &fake;
    static vendor_tag_ops_t registered{};
    fakeVendorTags(&registered);
    CHECK(!set_camera_metadata_vendor_ops(&registered));

    // Positive case: full-size QCFA JPEG stream and 1080p60 are exposed, nothing else changes.
    {
        Fixture f; auto* in = make(f); auto before = ints(in, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS);
        auto* out = run(in, 0);
        CHECK(out != in);
        auto cfg = ints(out, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS);
        CHECK(cfg.size() == before.size() + 4 && has(cfg, 33, 8160, 6120, 0));
        for (size_t i = 0; i < before.size(); ++i) CHECK(cfg[i] == before[i]);
        // Budget scales with area: 8160*6120 = 4 * (4080*3060), so the JPEG buffer budget is exactly 4x.
        CHECK(ints(out, ANDROID_JPEG_MAX_SIZE)[0] == 48'000'000);
        auto dur = longs(out, ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS);
        CHECK(dur[3] == 16666667);             // 1920x1080 declared at 60 fps
        CHECK(dur[7] == 33333333);             // 3840x2160 not in the OEM table
        CHECK(dur[11] == 33333333);            // 720p is not a supported tuple
        auto ranges = ints(out, ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES);
        CHECK(ranges.size() == 6 && ranges[4] == 60 && ranges[5] == 60);
        // The input is the OEM read-only object; its values are untouched.
        CHECK(ints(in, ANDROID_JPEG_MAX_SIZE)[0] == 12'000'000);
        CHECK(ints(in, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS) == before);
        CHECK(longs(in, ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS)[3] == 33333333);
        unchanged(in, out, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, ANDROID_JPEG_MAX_SIZE,
                  ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS);
        // The cache returns the same copy for the same OEM pointer.
        CHECK(run(in, 0) == out);
    }
    // QCFA bridge declines (returns the unchanged config) when any precondition is missing.
    struct Case { const char* name; Fixture f; } declines[] = {
        {"not qcfa", [] { Fixture f; f.qcfa = false; return f; }()},
        {"wrong size", [] { Fixture f; f.w = 4080; f.h = 3060; return f; }()},
        {"not declared", [] { Fixture f; f.declared = false; return f; }()},
        {"already output", [] { Fixture f; f.alreadyOutput = true; return f; }()},
    };
    for (auto& c : declines) {
        auto* in = make(c.f); auto before = ints(in, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS);
        auto* out = run(in, 0);
        CHECK(ints(out, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS) == before);
        CHECK(ints(out, ANDROID_JPEG_MAX_SIZE)[0] == c.f.jpegMax);
    }
    // Overflow: a budget above INT32_MAX must be rejected, not wrapped.
    {
        Fixture f; f.jpegMax = 0x7fffffff;
        auto* in = make(f); const camera_metadata_t* out = nullptr;
        CHECK(correctedMetadata(in, &out) == -EINVAL);
        free_camera_metadata(in);  // rejected input is not cached
    }
    // Missing HFR table: the HFR bridge is a no-op and the QCFA bridge still applies.
    {
        Fixture f; f.hfr = false; auto* in = make(f);
        const camera_metadata_t* out = nullptr;
        CHECK(correctedMetadata(in, &out) == 0);
        CHECK(has(ints(out, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS), 33, 8160, 6120, 0));
    }
    std::puts("PASS: QCFA JPEG and HFR metadata bridges");
    return 0;
}
