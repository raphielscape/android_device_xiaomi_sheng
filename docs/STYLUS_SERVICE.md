# Stylus services and lifecycle

`ShengStylus` owns discovery, GATT, input and display coordination, buttons, and the dock card. `vendor.lineage.sheng.stylus-service` exposes the stable AIDL interface `IPenController/default` and owns the native HID and touch-controller handles.

- **Session:** One actor serializes GATT commands and rejects callbacks from stale sessions. Setup assigns two IDs, sends model parameters, configures timing and dock state, enables ready mode, and subscribes to HID reports.
- **Pressure:** The native service verifies the HID identity and model-specific descriptor before relaying pressure to THP. Standard Focus Pen can initialize with an unknown native descriptor; the service drops its pressure reports. If GATT report `0x05` is missing or ambiguous, the standard pen skips the pressure subscription and keeps any available button subscription. The NVT pen input stays enabled.
- **Wake:** Charging uevents and display changes trigger a fresh dock, panel, and Bluetooth state read. A 500 ms timer backs this up. The Java and native paths wait for stable panel-on state; reacquiring the display vote does not restart the Java wake timer.
- **Companion input:** The native service grabs the verified Bluetooth companion event nodes. It leaves the NVT pen and `hidraw` pressure path alone. Pointer mode releases the mouse node. A combined mouse and keyboard node stays grabbed unless its packaged key layout suppresses keyboard input.
- **Cleanup:** Releasing the native session closes its input grabs. Binder client death and daemon exit also release them. The app does not replay the old InputManager journal. If the journal contains input IDs from the current boot, reboot after installing the updated app and vendor service together. The display vote has a separate Binder token. The native touch-controller journal still blocks new leases until interrupted hardware cleanup is confirmed.
- **Build:** The product needs the app, permissions, vendor service, VINTF declaration, and SELinux labels. Update the frozen interface, client, and server together for AIDL changes.

See [Focus Pen integration](FOCUS_PEN_INTEGRATION.md) and [device app layout](PRODUCT_APPS.md).
