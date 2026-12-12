# Sheng v62 audio maintenance package

Use this package with PixelOS Android 17 R2 on Xiaomi Pad 6S Pro (`sheng`), product `custom_sheng-cp2a-userdebug`. The package contains source changes, not partition images. The settings app is `org.lineageos.sheng.dolby`, version 3.0.13 (`62`).

## Apply the source patch

Set `KIT` to the extracted package, `TOP` to a clean ROM checkout, and `V62_VENDOR` to a read-only extraction of the matching vendor image. The expected vendor release is in `release.json`.

```sh
set -eu
cd "$KIT"
sha256sum -c SHA256SUMS
cd "$TOP/device/xiaomi/sheng"
test "$(git rev-parse HEAD)" = d04479ab57a82ca336095a68cb58524cca525cbc
test -z "$(git status --porcelain)"
git apply --check "$KIT/audio.patch"
git apply "$KIT/audio.patch"
b=interfaces/compat/bose/headphones
hp=interfaces/compat/oppospatial/headphones/assets
mkdir -p "$hp"
install -m 644 interfaces/compat/oppoassets/HP_MUSIC_ANALOG.bin "$hp/HP_MUSIC_BLUETOOTH.bin"
install -m 644 "$V62_VENDOR/etc/dolby/sheng-bose-programs.sql" "$b/programs.sql"
sha256sum -c "$KIT/source.sha256"
git submodule update --init interfaces/compat/viper/driver
test "$(git -C interfaces/compat/viper/driver rev-parse HEAD)" = eb65772bb01ef9040f8be034bd9315460f31394c
```

Use the matching extraction list to build `vendor/xiaomi/sheng`. If you already have the matching vendor checkout, run `python3 tools/postprocess_vendor.py "$TOP/vendor/xiaomi/sheng"` in your own copy. Check the generated DMS, DAP, pregain, and volume modules. Apply the extracted audio inputs only to the matching branch; do not import a user database.

## Build

Use a fresh output directory. Run the full product build for the first package; the module list below is for a targeted build on an existing matching base.

```sh
cd "$TOP"
export OUT_DIR="$TOP/out-sheng-audio-v62"
test ! -e "$OUT_DIR"
source build/envsetup.sh
lunch custom_sheng-cp2a-userdebug
m ShengDolby sheng-bose-import libsheng_audio_vndk33 libsheng_misoundfx \
  sheng_harman_speaker_forte sheng_harman_speaker_bank sheng_harman_headphone_bank \
  libsheng_histen_speaker_effect libsheng_histen_headphone_effect sheng-histen-hpd \
  libsheng_oreality_effect libsheng_oreality_speaker_effect libsheng_oppo_spatializer_effect \
  libsheng_viper_re libsheng_viper_cure
```

## Check the installed image

Extract `product/`, `vendor/`, and `odm/` into one read-only directory. Run `sha256sum -c "$KIT/installed.sha256"` there for the matching signed build. For a local build with different signing or tooling, check app identity and grants, ELF dependencies, init/VINTF, UUID registration, and the active speaker and Bluetooth audio routes. Play media on each route and check the effect and parameter changes before restoring the default. Verify partition sizes, SELinux labels, and AVB before release.
