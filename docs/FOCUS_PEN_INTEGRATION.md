# Focus Pen integration

`ShengStylus` runs on `system_ext`. It manages GATT, buttons, dock pairing, and the display lease. Its vendor AIDL service (`IPenController/default`) owns the companion input grabs, controls the touchscreen, and forwards pressure. `ShengPenSettings` provides the settings page on `system_ext`.

## Input path

1. Verify the Bluetooth PnP source, vendor, model, and peer address.
2. Open the matching `hidraw` endpoint and grab the verified Bluetooth companion event nodes. The app waits for the grabs before it assigns the controller IDs. The NVT digitizer supplies screen coordinates and is not grabbed.
3. Use the model's MIPP setup to assign the controller IDs, send parameters and timing, and make the controller ready.
4. Locate the HID Report Reference (`0x2908`) for input report `0x05` and subscribe. Subscribe to input report `0x02` for buttons when available. With a matching descriptor, the native service relays pressure from `hidraw` to `@thp_socket`.

Standard Focus Pen skips the pressure subscription when input report `0x05` is missing or ambiguous. The NVT session and an available `0x02` button report stay active. Native pressure forwarding still requires a matching `hidraw` descriptor. Pro requires both an unambiguous GATT pressure report and an exact native descriptor match.

If the pen refuses an allocation or returns an invalid or repeated MIPP ID, the app ends the session and releases the controller without sending timing commands for that ID.

If a Pro accessory reply times out after the write completes, that command is unavailable until the next GATT session. Writing and other accessory commands can continue.

Dock pairing reads the hall sensors and charger `pen_mac`, then uses Android LE bonding. The app confirms the pairing itself when the charger identifies the attached pen. If it cannot, it shows the system pairing dialog. Handwriting recognition comes from the selected input method.

See [controller lifecycle](STYLUS_SERVICE.md), [protocol and model IDs](ORDINARY_FOCUS_PEN_OFFLINE.md), [controls](../PEN_CONTROLS.md), and [settings](PEN_SETTINGS.md).
