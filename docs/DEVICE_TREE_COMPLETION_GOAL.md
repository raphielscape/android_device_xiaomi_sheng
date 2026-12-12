# Sheng maintenance scope

Keep board-specific changes in `device/xiaomi/sheng`. Share the hardware configuration between ROM products. Use the ROM manifest for common sources and the extraction list for stock binaries.

The tree maintains display, touch, stylus, keyboard, audio, codecs, networking, sensors, power, fingerprint, and recovery. Install device apps and their permission grants on `product`. Keep each ROM's default input method and respect the user's choice.

The keyboard backlight sleep issue needs panel/MCU sleep state, module ABI, and signature checks. Follow those with on-device tests for screen-off stability, key wake, keyboard and trackpad input, and reconnect. Record separate outcomes for any untested camera, face, AON, or stylus work.

Use targeted builds for fixes. Before delivering a full image, check installed layout, ABI, VINTF, SELinux, and AVB. For an incremental image, name the actual installed baseline and retain other partitions, labels, and signatures.

Use [the project workflow](../AGENTS.md) for changes. Keep build logs and artifact identities in reports. Do not commit or publish automatically.
