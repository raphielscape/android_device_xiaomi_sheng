# Stylus services and lifecycle

`ShengStylus` owns discovery, GATT, input and display coordination, buttons, and the dock card. `vendor.lineage.sheng.stylus-service` exposes the stable AIDL interface `IPenController/default` and owns the native HID and touch-controller handles.

- **Session:** One actor serializes GATT commands and rejects callbacks from stale sessions. Setup assigns two IDs, sends model parameters, configures timing and dock state, enables ready mode, and subscribes to HID reports.
- **Pressure:** The native service verifies the HID identity and model-specific descriptor before relaying pressure to THP. Standard Focus Pen can initialize with an unknown native descriptor; the service drops its pressure reports. If GATT report `0x05` is missing or ambiguous, the standard pen skips the pressure subscription and keeps any available button subscription. The NVT pen input stays enabled.
- **Wake:** Charging uevents and display changes trigger a fresh dock, panel, and Bluetooth state read. A 500 ms timer backs this up. The Java and native paths wait for stable panel-on state; reacquiring the display vote does not restart the Java wake timer.
- **Cleanup:** Input recovery stores both input ID and identity. The display vote has a separate Binder token. After abnormal termination the native service checks the HID endpoint, panel, and driver model mask before attempting recovery; it retains the recovery record and blocks a new controller lease if cleanup cannot be confirmed.
- **Build:** The product needs the app, permissions, vendor service, VINTF declaration, and SELinux labels. Update the frozen interface, client, and server together for AIDL changes.

See [Focus Pen integration](FOCUS_PEN_INTEGRATION.md) and [device app layout](PRODUCT_APPS.md).
