# Building for the Xiaomi Pad 6S Pro (`sheng`)

## Products

- `helluva_sheng` is helluvaOS.
- `aosp_sheng` is AOSP with only the device support. It does not need `vendor/helluva`. Use it to find out if a problem comes from the device tree or from helluvaOS.

Both have a `userdebug` variant for development and a `user` variant. Give only `user` builds to users.

## Sources

The base is AOSP `android-17.0.0_r2`. Install Git LFS, then initialize the tree:

```sh
repo init -u https://github.com/helluvaOS/platform_manifest -b Crimson --git-lfs
```

The platform manifest does not contain this device. Before you sync, add a manifest to `.repo/local_manifests` with the projects of `snippets/sm8550.xml` from the platform manifest, and with these paths:

- `device/xiaomi/sheng`
- `device/xiaomi/sheng-kernels`
- `hardware/xiaomi`
- `vendor/xiaomi/sheng`

`vendor/gms` and `vendor/google_modules` are on our GitLab, and you need an account to sync them. They are optional. Without an account, add a `remove-project` entry for each to your local manifest:

```xml
<remove-project name="platform_vendor_gms" />
<remove-project name="platform_vendor_google_modules" />
```

Then sync the tree and prepare the vendor files:

```sh
repo sync -c -j8
python3 device/xiaomi/sheng/tools/postprocess_vendor.py vendor/xiaomi/sheng
```

Run the last command again after each update of `vendor/xiaomi/sheng` or `proprietary-files.txt`. It is safe to run it more than once.

## Kernel

The platform build uses the prebuilt kernel in `device/xiaomi/sheng-kernels/6.18`. Set `SHENG_KERNEL_DIR` to use another kernel package. After a kernel build, make a new package from its product output:

```sh
python3 device/xiaomi/sheng/tools/package_sheng_kernel.py --product-out DIR \
    --headers DIR --dtb FILE --dtbo FILE --out device/xiaomi/sheng-kernels/6.18
```

`--headers` is the cleaned `usr/include` directory of the kernel build.

## Build

```sh
source build/envsetup.sh
lunch helluva_sheng-cp4a-userdebug
m
```

Soong needs about 40 GiB of memory to analyze the tree. On a smaller host, add swap and set `GOMEMLIMIT` for `soong_build`. Allow about 2 GiB for each Ninja job.

The build stops if a device makefile installs a file to `system`. Use `vendor`, `odm`, `system_ext` or `product` instead.

For a release, build `helluva_sheng-cp4a-user` and follow the release steps in `vendor/helluva/README.md`.

## VINTF

The device manifests declare target FCM level 8, and the shipping API level is 34. The kernel has its own FCM level, 202604. It is not in a manifest: libvintf reads it from the kernel release, for example `6.18.39-android17-6-sheng`. If you change the kernel branch or its KMI generation, also change `interfaces/kernel/6.18/gki-release.config`, or the OTA package can fail its compatibility check.

Several HALs in `interfaces` adapt the stock vendor code to the interfaces that Android 17 expects: Gatekeeper, Bluetooth audio, the graphics allocator and the composer.

## Test

`check_target_files_vintf` checks the HAL manifests, the kernel version and the kernel config against the framework. The build runs it when it makes the OTA package.

On the tablet, test these after a change to the HALs or the vendor files:

- PIN unlock, and the delay after wrong PINs
- Bluetooth A2DP playback with offload
- Display rotation and refresh rate changes
- Camera preview while you take full-resolution photos, the size of the photos, and the frame rate of 60 fps video
- Drawing with the pen at 120 Hz, its two buttons, and the pen page in Settings

LHDC V5 does not work in a normal build. See [bluetooth/lhdcv5](bluetooth/lhdcv5/README.md).
