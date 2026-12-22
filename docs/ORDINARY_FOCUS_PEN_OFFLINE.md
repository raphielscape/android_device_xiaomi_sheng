# Focus Pen Bluetooth protocol

| Model | Bluetooth SIG vendor | Products | Touch controller type |
| --- | --- | --- | --- |
| Focus Pen (standard) | `0x0022` (34) | `0x4D80`, `0x3280` | `3` |
| Focus Pen Pro | `0x0022` (34) | `0x5081`, `0x3281` | `8` |

The seven-byte PnP record must specify the Bluetooth SIG source and match the connected device. Both models use the same 32-byte parameter block. Setup uses two controller IDs, frequency, voltage, time, and dock state. Pro-only screen and motion commands are sent only to Pro.

Both supported descriptors define 15-byte `hidraw` input report `0x05`, including the report ID. The first two payload bytes carry little-endian pressure; the native controller accepts values through `0x4000`. Each model has its own full descriptor match. An unknown standard descriptor disables native pressure forwarding. A missing or ambiguous standard GATT pressure report skips only that subscription and leaves NVT input and available buttons active.

Standard Focus Pen button report `0x02` uses `0x4B`, `0x4E`, and `0x6E`, with `0x00` for release. The NVT node can report contact pressure as `0`/`1` while Bluetooth carries continuous pressure.

See [Focus Pen integration](FOCUS_PEN_INTEGRATION.md) and [interface reference](FOCUS_PEN_REFERENCE.md).
