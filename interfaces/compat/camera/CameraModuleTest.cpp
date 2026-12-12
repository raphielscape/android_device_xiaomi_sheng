// SPDX-License-Identifier: Apache-2.0
// No camera is opened or loaded. Exercise only synthetic metadata and fake HAL callbacks.
#define SHENG_CAMERA_TEST
#include "CameraModule.cpp"
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::abort(); } } while (0)

namespace {
camera_metadata_t* fixture;
OemCameraModule fakeModule{};
OemCameraApi& fake = fakeModule.api;
const hw_module_t* openedModule;
int fakeInfo(int id, camera_info* info) {
    if (id < 0) return -EINVAL;
    *info = {};
    info->orientation = 90;
    info->static_camera_characteristics = fixture;
    return 0;
}
int fakePhysical(int id, camera_metadata_t** metadata) {
    if (id < 0) return -EINVAL;
    *metadata = fixture;
    return 0;
}
int fakeOpen(const hw_module_t* module, const char*, hw_device_t**) {
    openedModule = module;
    return -EBUSY;
}
int fakeLegacy(const hw_module_t* module, const char*, uint32_t, hw_device_t**) {
    openedModule = module;
    return -EUSERS;
}
int fakeStrength(const char* id, int32_t* strength) {
    CHECK(!std::strcmp(id, "0"));
    *strength = 100;
    return 0;
}
int fakeTorch(const char* id, int32_t strength) {
    CHECK(!std::strcmp(id, "0") && strength == 100);
    return 0;
}
int fakeInit() { return 23; }

camera_metadata_t* makeMetadata(uint8_t facing, int32_t orientation) {
    auto* metadata = allocate_camera_metadata(4, 64);
    CHECK(metadata);
    int32_t sensitivity[2] = {50, 12800};
    CHECK(!add_camera_metadata_entry(metadata, ANDROID_LENS_FACING, &facing, 1));
    CHECK(!add_camera_metadata_entry(metadata, ANDROID_SENSOR_ORIENTATION, &orientation, 1));
    CHECK(!add_camera_metadata_entry(metadata, ANDROID_SENSOR_INFO_SENSITIVITY_RANGE, sensitivity, 2));
    return metadata;
}
int32_t angle(const camera_metadata_t* metadata) {
    camera_metadata_ro_entry_t entry{};
    CHECK(!find_camera_metadata_ro_entry(metadata, ANDROID_SENSOR_ORIENTATION, &entry));
    return entry.data.i32[0];
}

// Use a built-in byte tag to test metadata reuse without registering vendor tags.
constexpr uint32_t testRemosaic = ANDROID_CONTROL_AE_MODE;
void fakeVendorTags(vendor_tag_ops_t* ops) {
    ops->get_tag_count = [](const vendor_tag_ops_t*) { return 1; };
    ops->get_all_tags = [](const vendor_tag_ops_t*, uint32_t* tags) { tags[0] = testRemosaic; };
    ops->get_section_name = [](const vendor_tag_ops_t*, uint32_t) { return "xiaomi.remosaic"; };
    ops->get_tag_name = [](const vendor_tag_ops_t*, uint32_t) { return "enabled"; };
}

int effectiveRemosaic = -1;
int calls = 0;
bool rejectRequest = false;
bool submittedSettings = false;
int fakeCapture(const camera3_device_t*, camera3_capture_request_t* request) {
    ++calls;
    submittedSettings = request->settings != nullptr;
    if (rejectRequest) return -EINVAL;
    if (request->settings) {
        camera_metadata_ro_entry_t entry{};
        CHECK(!find_camera_metadata_ro_entry(request->settings, testRemosaic, &entry));
        effectiveRemosaic = entry.data.u8[0];
        CHECK(angle(request->settings) == 90);
    }
    return 0;
}
int fakeConfigure(const camera3_device_t*, camera3_stream_configuration_t*) { return 0; }

void qcfaRequests() {
    camera3_device_t device{};
    camera3_device_ops_t ops{};
    ops.process_capture_request = fakeCapture;
    ops.configure_streams = fakeConfigure;
    auto state = std::make_shared<CameraSessionAdapter>();
    state->originalOps = &ops;
    sessions[&device] = state;

    camera3_stream_t preview{}, jpeg{};
    jpeg.stream_type = CAMERA3_STREAM_OUTPUT;
    jpeg.format = 33;
    jpeg.width = 8160;
    jpeg.height = 6120;
    camera3_stream_t* streams[] = {&preview, &jpeg};
    camera3_stream_configuration_t config{};
    config.num_streams = 2;
    config.streams = streams;
    config.operation_mode = 0x80f3;
    CHECK(!configureCamera(&device, &config) && state->qcfa);

    camera3_stream_buffer_t output{};
    output.stream = &preview;
    camera3_capture_request_t request{};
    request.num_output_buffers = 1;
    request.output_buffers = &output;
    request.settings = fixture;
    CHECK(!captureCamera(&device, &request) && effectiveRemosaic == 0 && submittedSettings);
    CHECK(request.settings == fixture);
    camera_metadata_ro_entry_t entry{};
    CHECK(find_camera_metadata_ro_entry(fixture, testRemosaic, &entry) == -ENOENT);

    request.settings = nullptr;
    output.stream = &jpeg;
    rejectRequest = true;
    CHECK(captureCamera(&device, &request) == -EINVAL && effectiveRemosaic == 0);
    CHECK(!request.settings);
    rejectRequest = false;
    CHECK(!captureCamera(&device, &request) && effectiveRemosaic == 1 && submittedSettings);
    CHECK(!request.settings);
    CHECK(!captureCamera(&device, &request) && effectiveRemosaic == 1 && !submittedSettings);
    output.stream = &preview;
    CHECK(!captureCamera(&device, &request) && effectiveRemosaic == 0 && submittedSettings);
    CHECK(!request.settings);

    CHECK(!configureCamera(&device, &config));
    const int before = calls;
    CHECK(captureCamera(&device, &request) == -EINVAL && calls == before);
    sessions.erase(&device);
}
}

int main() {
    for (uint8_t facing : {ANDROID_LENS_FACING_BACK, ANDROID_LENS_FACING_FRONT, ANDROID_LENS_FACING_EXTERNAL}) {
        for (int32_t before : {0, 90, 180, 270}) {
            auto* metadata = makeMetadata(facing, before);
            const camera_metadata_t* output = nullptr;
            CHECK(!correctedMetadata(metadata, &output));
            int32_t expected = before;
            if ((facing == ANDROID_LENS_FACING_BACK && before == 90) ||
                (facing == ANDROID_LENS_FACING_FRONT && before == 270)) expected = 0;
            CHECK(angle(output) == expected);
            CHECK(angle(metadata) == before);
            CHECK(get_camera_metadata_entry_count(metadata) == get_camera_metadata_entry_count(output));
            for (size_t i = 0; i < get_camera_metadata_entry_count(metadata); ++i) {
                camera_metadata_ro_entry_t oldEntry{}, newEntry{};
                CHECK(!get_camera_metadata_ro_entry(metadata, i, &oldEntry));
                CHECK(!get_camera_metadata_ro_entry(output, i, &newEntry));
                CHECK(oldEntry.tag == newEntry.tag && oldEntry.type == newEntry.type && oldEntry.count == newEntry.count);
                if (oldEntry.tag != ANDROID_SENSOR_ORIENTATION)
                    CHECK(!std::memcmp(oldEntry.data.u8, newEntry.data.u8, oldEntry.count * camera_metadata_type_size[oldEntry.type]));
            }
            // Keep input pointers alive: OEM static metadata has provider lifetime.
        }
    }
    fixture = makeMetadata(ANDROID_LENS_FACING_BACK, 90);
    hw_module_methods_t fakeMethods{.open = fakeOpen};
    fake.common.methods = &fakeMethods;
    fake.get_camera_info = fakeInfo;
    fake.get_vendor_tag_ops = fakeVendorTags;
    fake.get_physical_camera_info = fakePhysical;
    fake.open_legacy = fakeLegacy;
    fake.get_torch_strength_level = fakeStrength;
    fake.turn_on_torch_with_strength_level = fakeTorch;
    fake.init = fakeInit;
    fake.reserved[0] = reinterpret_cast<void*>(0x1234);
    installAdapter(&fakeModule);
    // Exercise the same byte offsets used by the stock CamX provider. Before
    // the fix, installing the physical-info wrapper overwrote strength here.
    decltype(fake.get_torch_strength_level) strengthCallback;
    std::memcpy(&strengthCallback, reinterpret_cast<const char*>(&HAL_MODULE_INFO_SYM) + 0x130,
                sizeof(strengthCallback));
    int32_t strength = 0;
    CHECK(!strengthCallback("0", &strength) && strength == 100);
    CHECK(HAL_MODULE_INFO_SYM.api.turn_on_torch_with_strength_level("0", 100) == 0);
    CHECK(HAL_MODULE_INFO_SYM.api.init() == 23);
    CHECK(HAL_MODULE_INFO_SYM.api.reserved[0] == fake.reserved[0]);
    camera_info info{};
    CHECK(!getCameraInfo(0, &info));
    CHECK(info.orientation == 0 && angle(info.static_camera_characteristics) == 0);
    CHECK(getCameraInfo(-1, &info) == -EINVAL);
    camera_metadata_t* physical = nullptr;
    CHECK(!HAL_MODULE_INFO_SYM.api.get_physical_camera_info(4, &physical));
    CHECK(physical == info.static_camera_characteristics);
    CHECK(getPhysicalInfo(-1, &physical) == -EINVAL);
    CHECK(methods.open(nullptr, "0", nullptr) == -EBUSY && openedModule == &fake.common);
    CHECK(openLegacy(nullptr, "0", 0, nullptr) == -EUSERS && openedModule == &fake.common);
    const camera_metadata_t* stable = info.static_camera_characteristics;
    std::vector<std::thread> threads;
    for (int i = 0; i < 16; ++i) threads.emplace_back([stable] {
        for (int j = 0; j < 100; ++j) {
            camera_info local{};
            CHECK(!getCameraInfo(0, &local));
            CHECK(local.static_camera_characteristics == stable && local.orientation == 0);
        }
    });
    for (auto& thread : threads) thread.join();
    CHECK(angle(fixture) == 90);
    const camera_metadata_t* nullOutput = fixture;
    CHECK(!correctedMetadata(nullptr, &nullOutput) && !nullOutput);
    qcfaRequests();
    std::puts("PASS: orientation, metadata cache, ABI forwarding, QCFA request reuse/reset");
}
