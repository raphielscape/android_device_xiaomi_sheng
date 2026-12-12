# Large-screen app compatibility

The device tree uses Android's orientation and aspect-ratio compatibility policy. It does not change individual APKs or force global density changes. Games, explicit app restrictions, and the user's aspect-ratio choice keep their platform exceptions.

`device.mk` installs `configs/device-config-defaults` to `/system/etc/device-config-defaults`. Its `window_manager:ignore_activity_orientation_request=enabled` entry uses Android 17's one-time DeviceConfig bootstrap. The framework overlay enables the platform aspect-ratio and fullscreen controls.

## Check a window that does not fill the display

1. Check `device_config get DeviceConfigBootstrapValues processed_values` and `device_config get window_manager ignore_activity_orientation_request`. The first can be `true` while the second is unset. A processed bootstrap does not replay on OTA; do not clear the marker.
2. Check task and activity bounds in `dumpsys window`. A fullscreen task can still contain a `FIXED_ORIENTATION` letterbox. A freeform task is a separate desktop-mode issue.
3. Check `ignore_activity_orientation_request_screens`. `wm get-ignore-orientation-request` is a different setting and does not prove the global DeviceConfig policy is active.
4. Retest first launch, rotation, and reboot with the user's aspect-ratio choices intact. The app still owns multi-column layouts and tablet-specific controls.
