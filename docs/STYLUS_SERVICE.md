# Stylus services and lifecycle

`ShengStylus` owns discovery, GATT, input and display coordination, buttons, and the dock card. `vendor.lineage.sheng.stylus-service` exposes the stable AIDL interface `IPenController/default` and owns the native HID and touch-controller handles.

- **Session:** One actor serializes GATT commands and rejects callbacks from stale sessions. The app waits for native companion suppression before it assigns controller IDs or starts pen timing setup.
- **Pressure:** The native service verifies the HID identity and model-specific descriptor before relaying pressure to THP. Standard Focus Pen can initialize with an unknown native descriptor; the service drops its pressure reports. If GATT report `0x05` is missing or ambiguous, the standard pen skips the pressure subscription and keeps any available button subscription. The NVT pen input stays enabled.
- **Wake:** Charging uevents and display changes trigger a fresh dock, panel, and Bluetooth state read. A timer backs this up: 500 ms while the screen is on, and 5 s while it is off with an open session. The Java and native paths wait for stable panel-on state; reacquiring the display vote does not restart the Java wake timer.
- **Display rate:** The pen loses contact after about 75 ms when the panel runs at 90 Hz. It works at 60 Hz and 120 Hz. While the session holds the display, the service requests the 120 Hz display mode through `IDisplayManager.requestDisplayModes`. The ROM patch `09-display-pen-refresh-span.patch` turns this request into a physical refresh-rate vote that pins the panel to that rate. The vote has a higher priority than the user's peak refresh-rate setting, so no setting is written. The service removes the vote when the session releases the display, and the system removes it when the service process dies. Thermal and battery-saver votes have a higher priority and can still lower the rate.
- **Companion input:** The native service uses `EVIOCGRAB` to suppress events from verified Bluetooth companions without disabling their Android input devices. A Pro mouse alone is not sufficient for setup. The service must also find a verified keyboard role. The grab does not affect the NVT digitizer or `hidraw` pressure.
- **Pointer mode:** While the pen is ready and undocked, pointer mode exposes the mouse and keeps separate keyboard nodes grabbed. It can expose a combined node only if the installed key layout for that Bluetooth product suppresses its keyboard input. On leaving pointer mode, the service defers the grab if it sees a held key and retries on the next poll. If a key goes down between the state check and the grab, Android may miss its release.
- **Cleanup:** The native service closes the grab descriptors when the session ends or its Binder client dies. Daemon exit also closes the descriptors. The separate native touch-controller journal still blocks new leases until interrupted hardware cleanup is confirmed.

## Upgrade from InputManager suppression

Install the updated app, vendor service, and SELinux policy together. The frozen AIDL interface does not change.

The app reads the old journal without modifying it or enabling any input device. It can start if there is no journal, if a valid current-boot journal is empty, or if a valid journal is from an earlier boot. Reboot if the current boot has journal entries. An unreadable or invalid journal blocks setup; a reboot does not repair invalid data.

## Runtime verification

Host tests do not verify the installed SELinux policy or physical pen behavior.

See [Focus Pen integration](FOCUS_PEN_INTEGRATION.md) and [device app layout](PRODUCT_APPS.md).
