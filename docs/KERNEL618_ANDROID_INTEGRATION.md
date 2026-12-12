# Android 6.18 kernel integration

Use the `Image`, device tree, configuration, `Module.symvers`, and modules from the same build. Older 5.15 module binaries and load lists do not carry forward.

| Partition | Contents |
| --- | --- |
| `boot` | Kernel Image and built-in drivers |
| `vendor_boot` | First-stage and recovery module dependency closures |
| `vendor_dlkm` | Device, SoC, and vendor modules |
| `system_dlkm` | General modules from the same kernel build |

Follow the toolchain and source layout in the [build guide](../BUILD.md). Use the Android `kernel-Image` output and standard Android init/DLKM loading. Do not use the reference HyperOS Image embedding script or batch module loader.

Generate load lists with `tools/plan_sheng_kernel_modules.py`. Declare roots for `first_stage`, `recovery`, `system_dlkm`, and `vendor_dlkm` and supply the original `modules.dep`, `modules.builtin`, and `modules.softdep`. Keep matching module copies in normal DLKM for binaries loaded from the ramdisk. A module already loaded at boot is still a dependency for userspace `depmod` after the root switch.

Use `optional_softdeps` only for a named dependency that is actually absent and explicitly disabled in `--kernel-config`. Do not modify `vermagic`, CRCs, or dependency metadata to pass the check.

Verify module ABI and signing, symbol ownership, firmware paths, VINTF, and SELinux. Boot normal Android and recovery using matching images, then check the device subsystems that changed. Keep a working boot chain for rollback.
