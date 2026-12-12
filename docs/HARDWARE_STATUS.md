# Sheng hardware integration index

| Area | Implementation |
| --- | --- |
| Display | `interfaces/display`: composer, gralloc, color management, and display settings. Ambient white balance uses the sensor, system color control, and display matrix. |
| Touch | `interfaces/input/touch`: touch options. Device configuration supplies orientation and wake permissions. |
| Stylus and handwriting | `interfaces/input/pen`: settings. `interfaces/input/stylus`: connection, docking, and input. Handwriting recognition uses the selected input method. |
| Keyboard | `interfaces/input/keyboard`: connection and input state after folding. |
| Audio | `interfaces/audio`: device audio. `dolby`: effects settings and integration. |
| Media | `interfaces/compat/codec2`: QTI and Dolby services. Extraction and native dependencies supply decoder libraries. |
| Location | `interfaces/location`: network positioning and geocoding. |
| Biometrics | `interfaces/biometrics`: fingerprint and face integration. |
| Power and sensors | `rootdir`, `properties`, `configs`, and `sepolicy`: devices, services, and access. |
| Recovery | `rootdir/recovery`: boot, touch, storage, and battery UI. |
| Kernel | `interfaces/kernel`: device interfaces and prebuilt inputs. |

See [device apps](PRODUCT_APPS.md), [Focus Pen](FOCUS_PEN_INTEGRATION.md), and [Codec2](../interfaces/compat/codec2/README-qti.md). Build and runtime status lives in the relevant reports.
