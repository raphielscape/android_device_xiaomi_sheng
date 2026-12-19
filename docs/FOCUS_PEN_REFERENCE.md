# Sheng pen interfaces

| Interface | Implementation |
| --- | --- |
| Identity | Bluetooth SIG PnP vendor/product and address; separate model profiles for Focus Pen and Pro. |
| Controller | 520-byte `common_data` ABI, with `/dev/xiaomi-touch` for controller modes. |
| Pressure | Descriptor-verified `hidraw` report `0x05` to `@thp_socket`, operation `7`, mode `1088`. |
| Coordinates | Physical `NVTCapacitivePenM80p` and `NVTCapacitivePenP81c` input devices. |
| Companion input | Native `EVIOCGRAB` on verified Bluetooth event nodes. Pointer mode exposes a combined mouse and keyboard node only with the matching per-product suppression layout. |
| Dock and UI | Product apps manage LE pairing, charge status, and settings. |
| Display | A Binder token owns the pen display-rate vote, a maximum of 120 Hz. The pen must have a peak refresh rate of at least 120 Hz, so the service raises a lower peak setting and journals the user's value. See [service lifecycle](STYLUS_SERVICE.md). |

See [integration](FOCUS_PEN_INTEGRATION.md), [model and report IDs](ORDINARY_FOCUS_PEN_OFFLINE.md), and [service lifecycle](STYLUS_SERVICE.md).
