# Hardware troubleshooting

| Area | First checks |
| --- | --- |
| Display | Display service and DRM state; panel modes and color settings in `interfaces/display`. |
| Touch, pen, and keyboard | Physical connection, device service, and the corresponding input device. See `interfaces/input`. |
| Audio and Bluetooth | Active audio route, codec negotiation, and native dependencies. |
| Sensors and power | Registered sensors, delivered events, node permissions, and current power state. |
| Biometrics | Service declarations, key namespace, and the enrollment path. |
| Recovery | Display, touch, storage, and battery handling in `rootdir/recovery`. |

Keep unrelated functions and settings unchanged. Leave battery age and life unknown when the hardware provides no reliable reading. Record the exact image and observed behavior in the report.

Open item recorded November 20, 2026: compare stock keyboard backlight levels, controls, and screen-off behavior before implementing brightness control.
