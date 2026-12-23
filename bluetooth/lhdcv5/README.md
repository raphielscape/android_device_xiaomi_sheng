# Sheng LHDC V5 hardware offload

**Not usable at the moment.** The patches were made for PixelOS and target its Bluetooth revision `af925d08ea46426e27b1dc6f8d15e7a7f1b2f7ae`. They do not apply to the Bluetooth module in this tree, and `build.sh` stops at its revision check. Rebase them first. They also need a Bluetooth module that we build, so set `HELLUVA_GOOGLE_MODULES := false`: nobody can patch the module that Google signs.

From the top of a synced tree, run `build.sh /absolute/path/to/new/out full` with Linux mount privileges. `modules` mode builds `com.android.bt`, `ShengDolby`, and `vendorimage`. Use a new output directory for each run.

The script applies `pixelos-bt.patch` and `qti-controller.patch` to `packages/modules/Bluetooth` in a private mount namespace and generates the QTI NDK bindings. The [normal ROM build](../../BUILD.md) installs the LHDC audio policy without those Bluetooth changes. Ship the patched Bluetooth APEX, vendor audio policy and libraries, and headset effects app together.

The QTI declarations in `aidl/vendor/qti/hardware/bluetooth/audio` retain their original package names. They come from the Onyx interface reference at `8f3e8423fe0ab3d4da4d649a7f7ae9574661c4f1` (interface patch SHA-256 `21a563e20c23986b9e4a739a06d182e7566e9579c54f1224fc3f8b0e31694064`). `os3-lhdc-capability.parcel` is the capability object serialized by the stock Sheng audio library.

The implementation handles stereo ABR with V5 capabilities. The non-V2 controller receives the negotiated information element in QTI media start/stop commands. The Bluetooth stack selects the software path for unsupported inputs. The Harman app selects its music profile based on the active headset address and primary HAL A2DP route.

## Verification

- `test-provider.sh EXISTING_SHENG_OUT os3-lhdc-capability.parcel` exercises the parcel and negotiation fixtures with the built ARM64 libraries under QEMU.
- `audit_product.py` checks the vendor ABI: the private SONAME and the four consumers that link to it. Stock input `vendor/lib64/vendor.qti.hardware.bluetooth.audio-V1-ndk.so` from `OS3.0.303.0.WNXCNXM` has SHA-256 `cb763c8d709d4d885916a158e2b18cac3e63776604757daa95c5e8b0f4901bdf`.
- On the target, check V5 negotiation, DSP offload, and audio playback with an LHDC V5 headset.
