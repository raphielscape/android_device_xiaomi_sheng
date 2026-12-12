# Stylus input orientation: r25–r28 bring-up record

The physical `NVTCapacitivePenM80p` and `NVTCapacitivePenP81c` devices were classified as `TOUCHSCREEN | STYLUS`. They reported X `0..20319` and Y `0..30479` with no IDC and used the default `Rotation0`; finger input used the same ranges but `ORIENTATION_90`. The panel's natural resolution was 3048 × 2032 in that build.

The device tree now ships two device-name IDC files in `vendor/usr/idc`. Both declare `touchScreen`, `orientationAware=1`, `ORIENTATION_90`, and built-in input. The change only addressed orientation. The standard platform `validatekeymaps` parser accepted the two stylus files and the existing finger file. Full Soong analysis was interrupted by a WSL restart and low disk space; `build_sheng_input_validator.py` used the original generated link and Rust archive rules to build the validator separately.

On November 8, 2026, r28 booted with both IDC files active and `dumpsys input` reported `Rotation90` for both NVT mappers. The seven-partition readback and crash buffer check passed. This test covered configuration and mapping; it did not exercise writing, hover, pressure, pairing, or shortcuts. The historical evidence is under `reports/device/system-touch-20261106`, `reports/device/20261106-003658`, and `reports/device/pen-config-validation-20261108` in the original build workspace.

The stock `Vendor_0022_Product_5081` IDC and key character map were already present in system_ext. P81c's `ABS_BRAKE` and `BTN_JOYSTICK` caused the platform to also classify it as a joystick; that was not mapped to a pen shortcut. See the [current Focus Pen implementation](FOCUS_PEN_INTEGRATION.md).
