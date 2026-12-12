# Sheng bring-up

This tree targets the Xiaomi Pad 6S Pro (`24018RPACC`). It owns boot, partitions, HALs, input, audio, display, permissions, and device apps. `vendor/xiaomi/sheng` supplies the proprietary drivers.

1. Follow the [build guide](../BUILD.md) to sync the device, vendor, kernel, module, and firmware inputs. Use the manifest for shared ROM sources and keep vendor firmware intact.
2. Choose a [ROM product](ROM_COMPATIBILITY.md). Build it in a fresh output directory with its full product target.
3. Check image sizes, VINTF, SELinux, native dependencies, and the AVB chain before flashing. Check boot and the affected hardware on the device after installation.

Keep kernel and module inputs together. Check module dependency and symbol metadata, the boot and recovery load lists, and firmware paths at first mount, normal boot, and recovery. Use separate source and output trees for each ROM.

See [source policy](SOURCE_POLICY.md) and [WSL swap requirements](BUILD_SWAP_STORAGE.md).
