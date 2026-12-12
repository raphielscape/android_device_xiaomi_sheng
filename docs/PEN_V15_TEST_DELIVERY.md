# Stylus v15 test package — November 17, 2026

Historical test package for the exact `PixelOS_sheng-17.0-20261117-full` baseline. The package did not include a complete ROM or a one-click installer.

| File | Contents |
| --- | --- |
| `ShengStylus.apk` | Stylus service v15 / 1.14-test |
| `ShengPenSettings.apk` | Settings v10 / 1.9-test |
| `vendor.img` | Native service, init configuration, four model-specific key layouts, and SELinux policy |
| `odm.img` | Matching precompiled SELinux policy; other ODM contents retained |
| `vbmeta.img` | Updated vendor and ODM descriptors; retained key, rollback values, and validation flags |
| `verification.json`, `SHA256SUMS` | Baseline, verification records, and file hashes |

## Compatibility and update order

Check the exact baseline in `verification.json`, particularly system, system_ext, product, and the original vbmeta. Other test builds from the same day are separate baselines. Keep the original vendor, ODM, vbmeta, and user data backups; the package has no rollback images.

Use vendor and ODM together: this baseline loads the ODM precompiled SELinux policy first. Use the matching vbmeta and retain AVB and verity. Update the standard sparse vendor/ODM images through fastbootd; do not use `dd` or alter boot, init_boot, vendor_boot, kernel, or userdata.

After updating the matching partitions, install the two same-signature APK updates with `adb install -r` and reboot. Stop on signing, downgrade, or install errors; leave the existing system app and data intact. Dock and undock the pen once after reboot. Check for an older root overlay if the old service is still being loaded.

## Feedback checklist

- **Standard:** continuous writing and light/heavy strokes; screenshot and menu; hold/release button 3; check for stray `+` input; retest after docking and waking.
- **Pro:** mouse mode from the menu; squeeze-click, held drag, release; barrel double-tap exits; swipes scroll. For a motion stall with clicks still working, record the action and time and whether re-entering mouse mode restores motion. A separate trackpad can still move the shared cursor after exiting pen mouse mode.

Three standard-pen pressure replays, image readback, metadata comparison, linked SELinux policy, and AVB checks passed offline. This candidate used a separate diagnostic service for prior Pro click/drag trials. The intermittent Pro motion stall recurred, including with extra vibration disabled. Android System Intelligence crashes were outside the package's scope.
