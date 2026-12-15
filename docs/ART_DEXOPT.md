# ART compiler selection

`dual-abi.mk` inherits the upstream `core_64_bit.mk`, which selects
`ro.zygote=zygote64_32`. BoardConfig declares ARM64 as the primary ABI and
ARM32 (`armeabi-v7a`, `armeabi`) as the second ABI, so ARM32 applications run.
`lineage_sheng.mk` and `custom_sheng.mk` inherit `dual-abi.mk`.

`dual-abi.mk` also sets `dalvik.vm.dex2oat64.enabled=true`, so artd uses
`dex2oat64`. Without this property, artd selects `dex2oat32`. On 2026-11-07,
when the build was ARM64-only and the ART APEX had no `dex2oat32`, background
dexopt aborted with `Failed to execute /apex/com.android.art/bin/dex2oat32: No
such file or directory` for AppSearch, TrustedUIService and IWlanService.

Upstream selection is in `art/artd/artd.cc`, `Artd::ShouldUseDex2Oat64()`:
it requires a nonempty 64-bit ABI list and the enabled property, whose default
is false. `Artd::GetDex2Oat()` then selects the 32- or 64-bit binary.

To check the compiler on a device, run:

```sh
cmd package compile -m verify -f com.android.settings
```

artd logs the `/apex/com.android.art/bin/dex2oat64` command and exit code zero.
No platform or ART sources are patched, and no compiler binary is copied.
