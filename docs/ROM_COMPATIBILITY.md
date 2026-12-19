# ROM product targets

Both products share the hardware configuration in `device.mk` and the device identity and product app configuration in `product-common.mk`.

| ROM | Product file | Lunch target | Full build |
| --- | --- | --- | --- |
| LineageOS | `lineage_sheng.mk` | `lineage_sheng-cp4a-userdebug` | `m bacon` |
| PixelOS | `custom_sheng.mk` | `custom_sheng-cp4a-userdebug` | `m pixelos` |

PixelOS uses the tablet configuration in `vendor/custom` and inherits the matching `vendor/lineage` configuration from its manifest. Both ROMs use the same device kernel, board DT, and module inputs. Keep their source trees and output directories separate.

Follow the [build guide](../BUILD.md) to prepare sources. The WSL-only `tools/build_hardware.sh` accepts `SHENG_LUNCH` to select a product and `SHENG_ROM_ROOT` for an external checkout. Use `--full` for the full target or pass module names for a targeted build. The wrapper takes an output lock and runs app, face input, and swap checks.
