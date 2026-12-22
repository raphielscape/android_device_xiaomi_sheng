# sheng graphics startup

The stock KGSL driver probes asynchronously. Allocator and composer must wait
for `/dev/kgsl-3d0` before their gralloc helpers cache GPU alignment information.
The device-owned service modules retain the verified wait (up to ten seconds,
then fail for init to retry). They use unique sheng binary/RC filenames, the
original Binder interfaces and init service names, and exact original HAL
execution labels. This prevents duplicate installation rules from the public
service modules while preserving Android's service discovery.

The display sources come from the helluvaOS repo `hardware_qcom_display`
(CodeLinaro DISPLAY.LA.3.11.r1-02500-KAILUA.0 plus build files and
device-independent fixes). `patches/07-display-sheng.patch` adds the Sheng
changes in the ROM tree, and `SOURCE_BASELINES.json` records the commit. The
composer and allocator services keep their Sheng AIDL classes in
`interfaces/display/composer` and `interfaces/display/gralloc` and build the
CAF sources of the repo through the file groups `qti_display_composer_srcs`
and `qti_display_allocator_srcs`.

r2 boot exposed 144 Hz before framework refresh-rate overlays took effect.
At that mode SDM exhausted composition strategies and returned invalid present
fences; temporarily selecting the original 60 Hz config restored the display.
The r3 experiment selected the 60 Hz SDM config before the first commit.
System boot and sensor init succeeded, but the panel turned white/black until
an off/on cycle. This did not pass the display test. The stock kernel reports
continuous splash enabled, and Qualcomm's HWC requires the DRM preferred mode
for the first commit.

The correction retains the actual preferred boot mode (120 Hz on sheng) along
with native-resolution 60 Hz, preserving original IDs and the raw-config map.
It lets the normal HWC path defer the framework's 60 Hz request until after
the first commit. The r4 build excluded the 144 Hz mode, rejected
unadvertised switches, and kept the framework default and peak at 60 Hz. The current
tree advertises 60/90/120/144 Hz and sets the default and peak to 144 Hz. The r4 reboot passed: the user saw a normal desktop without an
extra off/on cycle, and two cover close/open cycles displayed normally. The
active mode was 60 Hz, with no SurfaceFlinger backdoor override. High-refresh
support beyond this preferred-mode handoff remains a separate task.

After the r5 audio followup, DRM state confirmed the panel actually operating
at native 120 Hz. A framework 60 Hz request changed DRM to the native 60 Hz
timing, and returning to 120 Hz retained that timing after an off/on cycle.
The connector advertises 120/144/90/60/50/48/30 Hz. A device-owned diagnostic
switch, `vendor.display.sheng.native_modes`, exposes only native-resolution
60/90/120/144 configs and derives the HWC maximum from that advertised set.
Its default is true, advertising native 60/90/120/144 Hz while preserving the
preferred first-commit handoff and raw config IDs (setting it to false restricts
the built-in display to the boot/60 Hz pair). Native 90/144 Hz sleep/wake
remains to be validated on-device.

The observed one-to-two-second backlight interval during recovery/Android
startup remains a separate issue. This migration preserves the existing boot
fix; it does not claim to eliminate that interval. The r4 startup delta was
flashed to slot b and boot-verified on 2026-11-07; both installed image hashes
matched the packaged images. Dolby live-control validation is tracked separately.
