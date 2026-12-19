# sheng speaker paths

The tablet's six amplifiers use the stock four-channel, 48 kHz, 24-bit TDM
backend. Six physical speakers do not imply six PCM channels. The stock slot
map is `2/2/0/3/3/1`. Plain stereo expands to logical FL/FR/LB/RB at
unity gain. The separate speaker mixer maps those four logical channels to
physical slots for the current display angle.

PAL and AGM come from the helluvaOS repos `vendor_qcom_opensource_arpal-lx` and
`vendor_qcom_opensource_agm`. They hold CodeLinaro `AUDIO.LA.9.0.r1-09200-lanai.0` with
the build files and the device-independent fixes. `patches/local_manifests/sheng-qcom-caf.xml`
puts them in place of the LineageOS copies. The Sheng changes to PAL are in
`patches/06-audio-pal-sheng.patch`, which the ROM patch series applies to the PAL
checkout. The patch has the speaker rotation, quad coefficients, SCO release and
master-gain changes. `libar-pal` is built from that checkout, and no second module
replaces it. `libagm` is built from the AGM checkout as well: `proprietary-files.txt` does not
list the stock `libagm.so`, so `tools/postprocess_vendor.py` removes its prebuilt from the
vendor declarations. The source library exports the same 188 symbols as the stock library,
except 7 stock-only helpers (log level setters and the Xiaomi silent-observer report) that no
stock file imports. The patch adds the rotation table `ShengSpeakerRotation.h` to PAL, because
the PAL module cannot see the device-tree Soong namespace. `audio/rotation` keeps a copy
for the host tests, and `tools/test_sheng_rom_patches.py` checks that both are equal. Matching
GSL API headers live in `audio/gsl` and are attached during vendor extraction.
The kernel's normal UAPI export uses `interfaces/kernel/uapi`, a header-only BSP snapshot;
only the Cirrus kernel-private declarations are guarded from userspace. Header
export and C90 checks remain enabled.

Previously tested device behavior includes six-speaker PCM, mono/stereo MP3
and AAC offload, left/right channel isolation, volume, pause/resume and reboot.
Rebuilding these fixes as device-owned modules is a separate validation step.
The device-owned migration modules compiled successfully and the validated
images were flashed to slot b on 2026-11-06. The r4 startup followup passed
boot on 2026-11-07; the user confirmed six speakers at normal volume and the
installed PAL hash matched the compiled device module. Live Dolby control
remains under investigation; audibility of that effect is a separate check.

## Four-angle speaker rotation candidate (2026-11-07)

The phone HAL collapses three display angles into one speaker state, and its
PAL skips quad rotation. `audio/rotation`, selected by
`ro.hardware.audio.primary=sheng`, delegates to the unchanged upstream
`audio.primary.kalama` and forwards all four display angles to device-owned
PAL. Device-only enum values 0x100..0x103 retain the original LR/RL ABI.

The factory path has an MFC tagged `TAG_MFC_SPEAKER_SWAP` (MIID 0x4174),
additional processing, then a final MFC (MIID 0x4474). The final MFC is exposed
under stock tag 0xc000003d, despite that tag's generic MSIIR name. Its module
ID is 0x07001015 and its normal output IDs are 1/2/4/5. Reordering 0x4174
alone left audible placement fixed. Reordering 0x4474 to [5,2,4,1] produced
low-left/high-right with the USB port on the right and display rotation 0.
The user confirmed that bounded live test on 2026-11-07.

The candidate now applies the four unique output IDs at the final MFC for
active rotations, new speaker streams and route reconnections. The earlier
MFC retains its normal format. Dolby keeps stereo source input and native
quad output; the rotation stage permutes four distinct channels at unity gain.
Other devices retain the upstream stereo-swap behavior. The first automatic
test passed both landscape postures, while both portrait postures reversed
left/right. The portrait entries were exchanged based on that physical test.
The revised entries passed all four physical poses with Dolby both disabled
and enabled; the user confirmed all six speakers. Real music and AAC offload
retained immediate switch/mode/EQ control. Mono MP3 and stereo AAC both used
compressed offload and completed after the scripted two-second pause/resume.
The validated PAL SHA-256 is
`cbb24166fde6042d1bdfb60a3ae362aa5d0f8559390bff0ac61bd8364c998e1e`.
Revision 5 was packaged, flashed to slot b and rebooted successfully. The
installed PAL hash matches the validated build, `audio.primary.sheng` is loaded
from vendor, SELinux is enforcing and no temporary bind mounts remain. The
user confirmed normal display, six speakers, immediate Dolby controls and
correct left/right placement at all four poses after reboot.

The speaker format and matrix probes (removed from the tree; see Git history)
targeted the stock MFC and tested coefficient tables without changing saved
Dolby settings. Those matrix experiments did not change audible placement
and are not used by the production candidate. The channel playback probe
accepts `on|off` and 1..8 rounds and does not alter saved mode or EQ.

## Bluetooth headset volume during calls

With simultaneous microphone input and playback, a reported volume fault mutes at zero and plays at full volume at every nonzero setting. Capture the app, headset, active route, and Bluetooth audio mode before changing the volume path.
