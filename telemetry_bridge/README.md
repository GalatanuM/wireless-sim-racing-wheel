<!--
Copyright (c) 2026 Galatanu Marco-Ionut
SPDX-License-Identifier: Apache-2.0
-->

# SimHub telemetry bridge

The Python bridge reads SimHub’s raw serial output and sends the newest complete dashboard sample to the wheel. The instructions below use Windows, SimHub, a Bluetooth LE adapter, and a virtual serial port pair.

## Setup

1. Pair the wheel with Windows as described in the [firmware build guide](../docs/build.md).
2. Create a virtual serial pair, for example `COM7` ↔ `COM8`. Set SimHub to send raw serial output to `COM7` at **115200 baud** and configure it to emit one semicolon-terminated message per update.
3. Confirm `SERIAL_PORT` in [wheel_telemetry.py](wheel_telemetry.py) matches the other side of the pair. The default is `COM8`. If you change the Bluetooth name in the firmware, match it with `BLE_DEVICE_NAME` in the script.
4. From the repository root, install the dependencies and start the bridge with Python 3.12:

```sh
python -m pip install -r telemetry_bridge/requirements.txt
python telemetry_bridge/wheel_telemetry.py
```

The script tries the device already paired with Windows first, then a previously saved address and a BLE scan. It stores a successful address in the ignored `wheel_ble_address.txt` next to the script. Pair a different wheel in Windows or remove an outdated cache file if the bridge keeps targeting the previous device.

## SimHub message format

Use labeled values for speed in km/h, engine RPM, and gear. Maximum RPM and redline are optional.

```text
S=86|R=4200|G=3|MAX=8000|RED=6500;
```

The bridge also accepts `86|4200|3|8000|6500;` and the short form `86|4200|3;`. Use `N` for neutral and `R` for reverse. Missing limits default to 9000 RPM maximum and 8200 RPM redline.

## BLE protocol

The dashboard characteristic (`7f1c0003-7d5a-4f2f-9b80-4b772f0aef00`) takes a 9-byte little-endian payload. The [receiver](../firmware/src/telemetry.c) and the [bridge](wheel_telemetry.py) share the same field order.

| Offset | Type | Field |
| --- | --- | --- |
| 0–1 | `uint16` | RPM |
| 2–3 | `uint16` | Speed in km/h |
| 4 | `int8` | Gear, with reverse −1 and neutral 0 |
| 5–6 | `uint16` | Maximum RPM |
| 7–8 | `uint16` | Redline RPM |
