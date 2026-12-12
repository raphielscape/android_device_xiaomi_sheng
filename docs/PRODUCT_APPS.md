# Device app layout

Device apps that call private platform APIs install on `system_ext`. Apps that use the public or system SDK can install on `product`, where Android enforces the product API boundary.

| App | Install directory |
| --- | --- |
| Pen settings | `system_ext/app/ShengPenSettings` |
| Stylus service | `system_ext/priv-app/ShengStylus` |
| Dolby settings | `system_ext/priv-app/ShengDolby` |
| Keyboard presence | `system_ext/priv-app/ShengKeyboardPresence` |
| Touch settings | `system_ext/priv-app/ShengTouch` |
| Display defaults | `system_ext/priv-app/ShengDisplayDefaults` |
| Face unlock | `system_ext/priv-app/ShengFaceUnlock` |
| USB power | `system_ext/app/ShengUsbPower` |
| Network location | `product/priv-app/ShengMetokNLP` |
| Screen attention | `product/app/MiAONService` |

Add apps to `configs/product-apps.json`. Use `system_ext_specific: true` for private platform API clients and `product_specific: true` for SDK clients on `product`. Install privilege allowlists under `etc/permissions` and default grants under `etc/default-permissions` on the app's partition. Each ROM keeps its default keyboard and the user's selection.

Use the normal target-files build for this split layout. The old product-only app migration and flash helpers target a different partition layout.

For a source review, read the app's `Android.bp` and the `PRODUCT_PACKAGES` entries in `device.mk` and the product makefile. Soong enforces the product API boundary in normal builds. For installed paths and permission files, inspect the built target-files archive.

The old app packager and the separate-tree sync tools still use `tools/audit_sheng_product_apps.py` for their input file lists and hashes. The normal build does not run this audit or write its JSON report.
