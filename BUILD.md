# Building PixelOS or LineageOS for Xiaomi Pad 6S Pro (`sheng`)

## Prerequisites

Sync the Android 17 ROM sources and their Qualcomm CAF and SELinux dependencies onto a native Linux filesystem. The recorded PixelOS `seventeen-qpr2` baseline (Android 17 QPR2, `android-17.0.0_r2`, build `CP4A.261205.010`) is pinned in [`patches/rom-manifest.xml`](patches/rom-manifest.xml). Install the ROM's host dependencies plus Python 3.11+, Git LFS, rsync, ccache, make, gcc, flex, bison, bc, cpio, kmod, jq, zstd, libssl-dev, libelf-dev, and zlib1g-dev.

## Device, vendor, and kernel trees

From the ROM root:

```sh
git lfs install
git clone --recurse-submodules -b sheng-dev https://github.com/raphielscape/android_device_xiaomi_sheng.git device/xiaomi/sheng
git clone -b seventeen https://github.com/raphielscape/android_vendor_xiaomi_sheng.git vendor/xiaomi/sheng
git clone -b 6.18 https://github.com/raphielscape/android_kernel_xiaomi_sheng.git kernel/xiaomi/sheng-build
git -C device/xiaomi/sheng lfs pull
git -C vendor/xiaomi/sheng lfs pull
python3 device/xiaomi/sheng/tools/postprocess_vendor.py vendor/xiaomi/sheng
```

The vendor repository holds raw extraction output. `postprocess_vendor.py` applies the fixups that `extract-files.py` normally runs, such as moving ARM32 audio clients to the device-owned modules; without it, Soong analysis fails with a missing `liblx-osal` ARM32 variant. The script is idempotent.

If the ROM has not synced `hardware/xiaomi`:

```sh
git clone -b lineage-24.0 https://github.com/LineageOS/android_hardware_xiaomi.git hardware/xiaomi
git -C hardware/xiaomi checkout c3de4412ad6317b820c8cef7c5e80b7cceb4acda
```

Take the SM8550 display, PAL and AGM sources from the helluvaOS repos. ROM patches `06` and `07` apply only to these sources. The repos are private, so Git needs an account with access:

```sh
mkdir -p .repo/local_manifests
cp device/xiaomi/sheng/patches/local_manifests/sheng-qcom-caf.xml .repo/local_manifests/
repo sync hardware/qcom-caf/sm8550/display hardware/qcom-caf/sm8550/audio/agm hardware/qcom-caf/sm8550/audio/pal
```

The local manifest works only on the pinned `patches/rom-manifest.xml` baseline. If `repo` reports `detected base-revision mismatch`, the ROM manifest pins other revisions; use the pinned manifest. After a baseline bump, update the `base-rev` values and run `python3 tools/test_sheng_rom_patches.py` in the device tree.

Check that `hardware/qcom-caf/common`, SM8550 CAF, `device/qcom/sepolicy_vndr`, `vendor/qcom/opensource`, and `tools/extract-utils` are present. This tree uses the 6.18 kernel and does not need the older 5.15 kernel or module repositories.

## Kernel toolchain

The kernel repository lists pinned toolchains in `toolchains.json` and setup in `docs/BUILD.zh-CN.md`. Build elfutils 0.193 with zstd enabled:

```text
/path/to/kernel-deps/
├── prebuilts/
│   ├── clang/host/linux-x86/clang-r584948c/
│   ├── rust-toolchain/linux-x86/1.91.1.p3/
│   ├── clang-tools/linux-x86/
│   ├── kernel-build-tools/linux_musl-x86/
│   └── build-tools/linux-x86/
└── elfutils-0.193/{include,lib}/
```

## Prepare the ROM

```sh
python3.11 device/xiaomi/sheng/tools/prepare_sheng_rom.py --rom "$PWD" --kernel-deps /path/to/kernel-deps --check
python3.11 device/xiaomi/sheng/tools/prepare_sheng_rom.py --rom "$PWD" --kernel-deps /path/to/kernel-deps
```

The script checks dependencies, Git LFS face-engine inputs, and patch baselines. It applies the ROM patch series, copies DTB/DTBO inputs to `device/xiaomi/sheng-kernel`, and creates the `kernel/xiaomi/sheng` and `../diagnostics/kernel618-android-deps` symlinks. The script uses `git apply --check` to find the state of each patch. It skips a patch that is already applied (the reverse check passes) and applies a patch that applies cleanly. If a patch is neither applied nor applies cleanly, preparation stops; sync the pinned source or rebase the patch.

The kernel rule builds the Qualcomm techpack and tablet modules itself, as Kbuild stages in `interfaces/kernel/6.18/modules`. `tools/generate_sheng_kernel_modules.py` writes the stages from the kernel project's `profiles/techpacks.json` and `profiles/module-sources.json` and from `interfaces/kernel/6.18/module-collection.json`. After you change one of them, run it with `--kernel-project kernel/xiaomi/sheng-build`, then commit the result; `--check` fails when the stages are stale.

## Build PixelOS

```sh
export OUT_DIR=out-sheng-pixelos
export USE_CCACHE=1 CCACHE_EXEC=/usr/bin/ccache
source build/envsetup.sh
lunch custom_sheng-cp4a-userdebug
python3 device/xiaomi/sheng/tools/prepare_sheng_desktop_shell.py --rom "$PWD"
python3 device/xiaomi/sheng/tools/prepare_sheng_desktop_settings.py --rom "$PWD"
```

**Native Linux:** Run `m pixelos` after preparation. Size `-j` to memory, not cores: a 20 GiB host needs `m -j4 pixelos` with `NINJA_HIGHMEM_NUM_JOBS=2` and `SHENG_KERNEL_JOBS=4`. Without `SHENG_KERNEL_JOBS`, the kernel make uses all CPUs. To use the wrapper's audit and artifact checks, run them separately; the wrapper requires WSL.

**WSL wrapper:** `build_hardware.sh` requires the `Ubuntu-22.04` distro on Windows C: and `[wsl2] swap=0` in `.wslconfig`. The wrapper allocates and activates a 32 GiB swap file by default when no approved file exists. `SHENG_BUILD_SWAP_GIB=0` disables allocation, not validation or activation of existing files.

```sh
SHENG_LUNCH=custom_sheng-cp4a-userdebug SHENG_BUILD_JOBS=4 \
    bash device/xiaomi/sheng/tools/build_hardware.sh --full
```

LineageOS uses `lineage_sheng-cp4a-userdebug` with a separate source and output tree. Port any incompatible ROM patches before building. OTA and `boot`, `init_boot`, `vendor_boot`, and `recovery` images land in `$OUT_DIR/target/product/sheng/`.

## VINTF

Both products check the built kernel version and config during OTA packaging. The Android 17 ACK 6.18 kernel targets FCM `202604` independently of the device HAL manifest. The device manifest does not set the kernel level: `interfaces/kernel/6.18/gki-release.config` gives the kernel the GKI release `6.18.39-android17-6-sheng`, and libvintf reads FCM `202604` from it on the device and during OTA packaging. Keep the fragment equal to `BRANCH` and `KMI_GENERATION` in the kernel's `build.config.constants`.

The device HAL manifests declare target FCM `8` and shipping API `34`. Compatibility adapters keep existing vendor and hardware integrations working:

- **Gatekeeper (`interfaces/biometrics/gatekeeper/`):** Serves AIDL `IGatekeeper/default` v1 over the stock QTI TEE backend, preserving password handles, secure user IDs, retry timeouts, and signed hardware auth tokens.
- **Bluetooth Audio (`interfaces/bluetooth/audio/`):** Serves AIDL `IBluetoothAudioProviderFactory/default` v3 from the audio HAL service, forwarding to the QTI v2 offload provider while filtering v3-only latency modes and rejecting v3-only LE codecs.
- **Graphics Allocator (`interfaces/display/gralloc/`):** Serves AIDL `IAllocator/default` v1 over `QtiAllocator` and provides a passthrough `vendor.qti.hardware.display.allocator@4.0` shim for legacy camera and sensor clients without declaring HIDL `IAllocator` 4.0.
- **Graphics Composer (`interfaces/display/composer/`):** Serves Composer3 AIDL `IComposer/default` v2 over Sheng's `HWCSession` backend alongside `DisplayConfigAIDL` v14 and the vendor display HIDL services.

Verify assembled target-files with `check_target_files_vintf` during a full ROM build. On hardware, test PIN unlock and throttling, A2DP offload playback, camera capture, and display rotation and refresh-rate switching.

## Feature checks

- **LHDC V5:** The normal build installs the audio policy but leaves out the Bluetooth V5 patches and generated QTI interface. See the [LHDC build guide](bluetooth/lhdcv5/README.md).
- **Camera:** Test preview interleaved with full-resolution JPEG requests, check the JPEG dimensions, and measure the recorded frame rate for 60 fps modes.
- **Stylus:** See the [Focus Pen implementation](docs/FOCUS_PEN_INTEGRATION.md).
