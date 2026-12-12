# Xiaomi Pad 6S Pro 12.4 (`sheng`) device tree

Android 17 device tree with PixelOS and LineageOS product targets. See the [build guide](BUILD.md) and [Focus Pen integration](docs/FOCUS_PEN_INTEGRATION.md).

## [Hardware specifications](https://www.mi.com/global/product/xiaomi-pad-6s-pro-124/specs/)

| Item | Specification |
| --- | --- |
| Device codename | `sheng` |
| China model | `24018RPACC` |
| SoC | Qualcomm Snapdragon 8 Gen 2 |
| Memory and storage | LPDDR5X / UFS 4.0 |
| Display | 12.4-inch LCD, 3048 × 2032, 3:2, up to 144 Hz |
| Brightness | 700 nit typical, 900 nit high-brightness mode |
| Rear cameras | 50 MP main + 2 MP depth |
| Front camera | 32 MP |
| Battery and charging | 10,000 mAh typical; 120 W Xiaomi charging |
| USB | USB-C, USB 3.2 Gen 1, up to 5 Gbps |
| Wireless | Wi-Fi 7, Bluetooth 5.3 |
| Sensors | Fingerprint, accelerometer, gyroscope, ambient light, proximity, compass, Hall, flicker, color temperature |
| Dimensions and weight | 278.70 × 191.58 × 6.26 mm; 590 g |
| Factory OS | Xiaomi HyperOS based on Android 14 |

## Source layout

- This tree: `device/xiaomi/sheng`
- Proprietary files: `vendor/xiaomi/sheng`
- ACK 6.18.39 Android 17 kernel: `kernel/xiaomi/sheng-build`; `kernel/xiaomi/sheng` links to its `sources/k618/ws/common` directory.
