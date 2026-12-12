# Pen pointer and dock presentation

The pen uses Android's system cursor. Exiting pen mouse mode does not hide the cursor while another mouse or trackpad is connected.

Pro motion arrives in HID report `0x01`; squeeze and barrel gestures arrive in report `0x02`. The native service writes `BTN_LEFT` on the pen's own evdev mouse node, so motion and button events share one input device. Java injection was rejected because Android assigned a virtual device ID and canceled the physical stream.

- Select the mouse node by Bluetooth vendor, product, address, name, and `BTN_LEFT` and `REL_X`/`REL_Y` capabilities.
- Release a held click on owner death, disconnect, screen-off, or timeout. The standard pen uses a separate hold-to-point action.
- Barrel swipes scroll. Double-tap exits mouse mode before any configured shortcut runs.

The intermittent Pro motion stall occurred before Android input dispatch: `0x01` stopped while button and pressure reports kept arriving. Suppressing extra vibration did not fix it. On recurrence, correlate the action with `hidraw` and evdev before changing the Android event path.

See [controls](../PEN_CONTROLS.md) and [service lifecycle](STYLUS_SERVICE.md).
