# Copyright (c) 2026 Galatanu Marco-Ionut
#
# SPDX-License-Identifier: Apache-2.0

import asyncio
import re
import struct
from datetime import datetime
from pathlib import Path

import serial
from bleak import BleakClient, BleakScanner
from bleak.backends.device import BLEDevice


SERIAL_PORT = "COM8"
SERIAL_BAUDRATE = 115200
SERIAL_TERMINATOR = b";"

BLE_DEVICE_NAME = "Marco's GT3 Wheel"
BLE_ADDRESS_CACHE = Path(__file__).with_name("wheel_ble_address.txt")
TELEMETRY_SERVICE_UUID = "7f1c0000-7d5a-4f2f-9b80-4b772f0aef00"
DASHBOARD_UUID = "7f1c0003-7d5a-4f2f-9b80-4b772f0aef00"

SEND_RATE_HZ = 30
SEND_INTERVAL_SECONDS = 1.0 / SEND_RATE_HZ
DEFAULT_MAX_RPM = 9000
DEFAULT_REDLINE_RPM = 8200

LABEL_RE = re.compile(
    r"\b(maxrpm|max_rpm|rpmmax|rpm_max|redlinerpm|redline_rpm|redline|red|"
    r"rpm|r|speed|spd|s|gear|g|max)\s*[:=]\s*([+-]?\d+|[nr])\b",
    re.IGNORECASE,
)
WINDOWS_BLE_ADDRESS_RE = re.compile(r"(?:Dev_|_)([0-9a-fA-F]{12})(?:[#_])")

def now() -> str:
    return datetime.now().strftime("%H:%M:%S.%f")[:-3]


def windows_device_address(device_id: str) -> str | None:
    match = WINDOWS_BLE_ADDRESS_RE.search(device_id)
    if match is None:
        return None

    raw_address = match.group(1).upper()
    return ":".join(raw_address[index:index + 2] for index in range(0, 12, 2))


def name_matches(*names: str | None) -> bool:
    expected = BLE_DEVICE_NAME.casefold()
    return any(name and name.casefold() == expected for name in names)


def load_cached_wheel() -> BLEDevice | None:
    try:
        address = BLE_ADDRESS_CACHE.read_text(encoding="ascii").strip()
    except FileNotFoundError:
        return None

    if not address:
        return None

    return BLEDevice(address, BLE_DEVICE_NAME, None)


def cache_wheel_address(device: BLEDevice) -> None:
    BLE_ADDRESS_CACHE.write_text(device.address, encoding="ascii")


def gear_to_int(value: str) -> int:
    text = value.strip().casefold()
    if text == "r":
        return -1
    if text == "n":
        return 0
    return int(text)


def clamp(value: int, minimum: int, maximum: int) -> int:
    return max(minimum, min(maximum, value))


def pack_dashboard(
    rpm: int,
    speed: int,
    gear: int,
    max_rpm: int,
    redline_rpm: int,
) -> bytes:
    rpm = clamp(rpm, 0, 65535)
    speed = clamp(speed, 0, 65535)
    gear = clamp(gear, -128, 127)
    max_rpm = clamp(max_rpm, 0, 65535)
    redline_rpm = clamp(redline_rpm, 0, 65535)

    return struct.pack("<HHbHH", rpm, speed, gear, max_rpm, redline_rpm)


def first_label(labels: dict[str, str], *keys: str) -> str | None:
    for key in keys:
        value = labels.get(key)
        if value is not None:
            return value
    return None


def parse_simhub_message(message: str) -> tuple[int, int, int, int, int] | None:
    text = message.strip().rstrip(";")
    if not text:
        return None

    labels: dict[str, str] = {}
    for key, value in LABEL_RE.findall(text):
        labels[key.casefold()] = value

    if labels:
        rpm = first_label(labels, "rpm", "r")
        speed = first_label(labels, "speed", "spd", "s")
        gear = first_label(labels, "gear", "g")
        max_rpm = first_label(labels, "maxrpm", "max_rpm", "rpmmax", "rpm_max", "max")
        redline_rpm = first_label(labels, "redlinerpm", "redline_rpm", "redline", "red")
        if rpm is None or speed is None or gear is None:
            return None

        return (
            int(rpm),
            int(speed),
            gear_to_int(gear),
            int(max_rpm) if max_rpm is not None else DEFAULT_MAX_RPM,
            int(redline_rpm) if redline_rpm is not None else DEFAULT_REDLINE_RPM,
        )

    parts = [part.strip() for part in text.split("|")]
    if len(parts) >= 5:
        speed, rpm, gear, max_rpm, redline_rpm = parts[:5]
        return int(rpm), int(speed), gear_to_int(gear), int(max_rpm), int(redline_rpm)

    if len(parts) >= 3:
        speed, rpm, gear = parts[:3]
        return int(rpm), int(speed), gear_to_int(gear), DEFAULT_MAX_RPM, DEFAULT_REDLINE_RPM

    return None


async def find_paired_wheel() -> BLEDevice | None:
    try:
        from winrt.windows.devices.enumeration import DeviceInformation
    except ImportError:
        return None

    print(f"{now()} looking for Windows device {BLE_DEVICE_NAME!r}...")

    candidate: BLEDevice | None = None
    devices = await DeviceInformation.find_all_async()
    for device_info in devices:
        if not name_matches(device_info.name):
            continue

        address = windows_device_address(device_info.id)
        if address is None:
            continue

        wheel = BLEDevice(address, device_info.name, None)
        if TELEMETRY_SERVICE_UUID in device_info.id.casefold():
            print(f"{now()} found Windows telemetry service at {address}")
            return wheel

        if candidate is None:
            candidate = wheel

    if candidate is not None:
        print(f"{now()} found Windows wheel device at {candidate.address}")

    return candidate


async def scan_for_wheel() -> BLEDevice | None:
    print(f"{now()} scanning for {BLE_DEVICE_NAME!r}...")

    def matches(device, advertisement_data):
        return name_matches(device.name, advertisement_data.local_name)

    return await BleakScanner.find_device_by_filter(matches, timeout=15.0)


async def connect_to_wheel() -> BleakClient:
    wheel = await find_paired_wheel()
    if wheel is None:
        wheel = load_cached_wheel()
        if wheel is not None:
            print(f"{now()} using cached wheel address {wheel.address}")

    if wheel is not None:
        client = BleakClient(wheel)
        try:
            await client.connect()
        except Exception as exc:
            print(f"{now()} direct BLE connect failed: {exc}")
            if client.is_connected:
                await client.disconnect()
        else:
            cache_wheel_address(wheel)
            print(f"{now()} BLE connected")
            return client

    wheel = await scan_for_wheel()
    if wheel is None:
        raise RuntimeError(f"Could not find BLE device named {BLE_DEVICE_NAME!r}")

    cache_wheel_address(wheel)
    client = BleakClient(wheel)
    await client.connect()
    print(f"{now()} BLE connected")
    return client


async def read_serial_message(serial_port: serial.Serial) -> bytes:
    return await asyncio.to_thread(serial_port.read_until, SERIAL_TERMINATOR)


class SerialMessageReader:
    def __init__(self, serial_port: serial.Serial):
        self.serial_port = serial_port
        self.pending = b""

    async def read_latest(self) -> tuple[int, int, int, int, int] | None:
        chunk = await read_serial_message(self.serial_port)
        if not chunk:
            return None

        data = self.pending + chunk
        waiting = self.serial_port.in_waiting
        if waiting > 0:
            data += self.serial_port.read(waiting)

        parts = data.split(SERIAL_TERMINATOR)
        if data.endswith(SERIAL_TERMINATOR):
            complete_messages = parts[:-1]
            self.pending = b""
        else:
            complete_messages = parts[:-1]
            self.pending = parts[-1]

        for raw_message in reversed(complete_messages):
            message = raw_message.decode("ascii", errors="replace").strip()
            parsed = parse_simhub_message(message)
            if parsed is not None:
                return parsed
            if message:
                print(f"{now()} ignored serial message: {message!r}")

        return None


async def forward_serial_to_ble(client: BleakClient, serial_port: serial.Serial):
    reader = SerialMessageReader(serial_port)
    loop = asyncio.get_running_loop()
    next_send_time = loop.time()

    print(f"{now()} forwarding SimHub serial data to STM32 over BLE at {SEND_RATE_HZ} Hz")

    while True:
        parsed = await reader.read_latest()
        if parsed is None:
            continue

        now_seconds = loop.time()
        if now_seconds < next_send_time:
            await asyncio.sleep(next_send_time - now_seconds)

        rpm, speed, gear, max_rpm, redline_rpm = parsed
        await client.write_gatt_char(
            DASHBOARD_UUID,
            pack_dashboard(rpm, speed, gear, max_rpm, redline_rpm),
            response=False,
        )
        next_send_time = max(next_send_time + SEND_INTERVAL_SECONDS, loop.time())


async def main():
    print(f"{now()} opening {SERIAL_PORT} at {SERIAL_BAUDRATE} baud")
    with serial.Serial(SERIAL_PORT, SERIAL_BAUDRATE, timeout=1) as serial_port:
        print(f"{now()} serial port open")

        client = await connect_to_wheel()
        try:
            await forward_serial_to_ble(client, serial_port)
        finally:
            if client.is_connected:
                await client.disconnect()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
