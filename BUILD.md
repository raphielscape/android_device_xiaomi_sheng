# Building for Xiaomi Pad 6S Pro (`sheng`)

## Products

| Lunch target | Contents |
| --- | --- |
| `aosp_sheng-cp4a-userdebug` | AOSP and the device. It builds without `vendor/helluva`. Use it to find out if a fault is in the device tree or in the ROM. |
| `helluva_sheng-cp4a-userdebug` | helluvaOS for development. |
| `helluva_sheng-cp4a-user` | helluvaOS for release. Do not give `userdebug` builds to users. |

`dual-abi.mk` and `aosp_sheng.mk` stack the platform layers in the order of the Pixel products. The generic system image must not contain device files: the build stops if a device makefile installs a file to `system`. Install device files to `vendor`, `odm`, `system_ext` or `product`.

## Sources

The base is AOSP `android-17.0.0_r2`, build `CP4A.261205.010`. The organization repositories are private, so Git needs an account with access. Install Git LFS first.

```sh
repo init -u https://github.com/helluvaOS/platform_manifest -b Crimson -m sheng.xml --git-lfs
repo sync -c -j8
python3 device/xiaomi/sheng/tools/postprocess_vendor.py vendor/xiaomi/sheng
```

The vendor repository holds extracted files. `postprocess_vendor.py` removes the entries that `proprietary-files.txt` does not list and applies the build changes. You can run it again without effect.

There are no patches to apply. Changes to other projects are commits in the organization repositories.

## Kernel

The platform build does not build the kernel. It uses the package in `device/xiaomi/sheng-kernels/6.18`. Set `SHENG_KERNEL_DIR` to test another package. To make a package from the product output of a kernel build:

```sh
python3 device/xiaomi/sheng/tools/package_sheng_kernel.py --product-out DIR \
    --headers DIR --dtb FILE --dtbo FILE --out device/xiaomi/sheng-kernels/6.18
```

## Build

```sh
source build/envsetup.sh
lunch helluva_sheng-cp4a-userdebug
m
```

Soong analysis needs about 40 GiB of memory. On a smaller host, set `GOMEMLIMIT` for `soong_build` and add swap. Ninja jobs need about 2 GiB each.

For a release, build `helluva_sheng-cp4a-user` and follow `vendor/helluva/README.md`.

## VINTF

The build checks the built kernel version and config during OTA packaging. The Android 17 ACK 6.18 kernel targets FCM `202604` independently of the device HAL manifest. The device manifest does not set the kernel level: `interfaces/kernel/6.18/gki-release.config` gives the kernel the GKI release `6.18.39-android17-6-sheng`, and libvintf reads FCM `202604` from it on the device and during OTA packaging. Keep the fragment equal to `BRANCH` and `KMI_GENERATION` in the kernel's `build.config.constants`.

The device HAL manifests declare target FCM `8` and shipping API `34`. Compatibility adapters keep existing vendor and hardware integrations working:

- **Gatekeeper (`interfaces/biometrics/gatekeeper/`):** Serves AIDL `IGatekeeper/default` v1 over the stock QTI TEE backend, preserving password handles, secure user IDs, retry timeouts, and signed hardware auth tokens.
- **Bluetooth Audio (`interfaces/bluetooth/audio/`):** Serves AIDL `IBluetoothAudioProviderFactory/default` v3 from the audio HAL service, forwarding to the QTI v2 offload provider while filtering v3-only latency modes and rejecting v3-only LE codecs.
- **Graphics Allocator (`interfaces/display/gralloc/`):** Serves AIDL `IAllocator/default` v1 over `QtiAllocator` and provides a passthrough `vendor.qti.hardware.display.allocator@4.0` shim for legacy camera and sensor clients without declaring HIDL `IAllocator` 4.0.
- **Graphics Composer (`interfaces/display/composer/`):** Serves Composer3 AIDL `IComposer/default` v2 over Sheng's `HWCSession` backend alongside `DisplayConfigAIDL` v14 and the vendor display HIDL services.

Verify assembled target-files with `check_target_files_vintf` during a full ROM build. On hardware, test PIN unlock and throttling, A2DP offload playback, camera capture, and display rotation and refresh-rate switching.

## Feature checks

- **LHDC V5:** The normal build installs the audio policy but leaves out the Bluetooth V5 patches and generated QTI interface. See the [LHDC build guide](bluetooth/lhdcv5/README.md).
- **Camera:** Test preview interleaved with full-resolution JPEG requests, check the JPEG dimensions, and measure the recorded frame rate for 60 fps modes.
- **Stylus:** Test drawing, the two buttons and the pen page of Settings at 120 Hz.
