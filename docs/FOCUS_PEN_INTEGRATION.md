# Focus Pen integration

`ShengStylus` runs on `system_ext`. It manages GATT, buttons, dock pairing, and display and input leases. Its vendor AIDL service (`IPenController/default`) controls the touchscreen and forwards pressure. `ShengPenSettings` provides the settings page on `system_ext`.

## Input path

1. Verify the Bluetooth PnP source, vendor, model, and address. Use the model's own MIPP setup: assign two controller IDs, send parameters and timing, and mark the controller ready.
2. Locate the HID Report Reference (`0x2908`) for input report `0x05` and subscribe. Use input report `0x02` for buttons when available.
3. The vendor service opens the matching `hidraw` node. On a descriptor match, it relays each 15-byte `0x05` report to `@thp_socket`, operation `7`, mode `1088`. The NVT input devices supply screen coordinates.
4. Keep pen-generated keyboard, mouse, and consumer-control inputs scoped to the verified device. Restore input and display leases on disconnect. Display mode requests use a Binder token and leave the user's refresh-rate setting unchanged.

Standard Focus Pen skips the pressure subscription when input report `0x05` is missing or ambiguous. The NVT session and an available `0x02` button report stay active. Native pressure forwarding still requires a matching `hidraw` descriptor. Pro requires both an unambiguous GATT pressure report and an exact native descriptor match.

Dock pairing reads the hall sensors and charger `pen_mac`, then uses Android LE bonding and the standard confirmation dialog. Handwriting recognition comes from the selected input method.

See [controller lifecycle](STYLUS_SERVICE.md), [protocol and model IDs](ORDINARY_FOCUS_PEN_OFFLINE.md), [controls](../PEN_CONTROLS.md), and [settings](PEN_SETTINGS.md).
