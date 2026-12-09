<!--
Copyright (c) 2026 Galatanu Marco-Ionut
SPDX-License-Identifier: Apache-2.0
-->

<h1 align="center">Wireless Sim-Racing Wheel</h1>

<p align="center"><strong>STM32WB55 · Zephyr RTOS · Bluetooth LE gamepad · SimHub dashboard</strong></p>

<p align="center">
  <a href="docs/build.md">Build and pair</a> ·
  <a href="telemetry_bridge/README.md">Set up SimHub</a> ·
  <a href="docs/design.md">Explore the firmware</a>
</p>

I built a wireless racing controller around the WeAct Studio STM32WB55 Core. It sends steering, clutch and button inputs to a PC as a Bluetooth LE gamepad. A Python bridge sends speed, engine RPM, and gear from SimHub back to the wheel’s ST7789 display.

```mermaid
flowchart LR
    inputs["Analog controls and buttons"] --> firmware["STM32WB55 / Zephyr"]
    firmware -->|BLE gamepad reports| pc["PC racing simulator"]
    pc --> simhub["SimHub"]
    simhub -->|Virtual serial port| bridge["Python telemetry bridge"]
    bridge -->|BLE dashboard writes| firmware
    firmware --> display["ST7789 dashboard"]
```

| Gamepad input | On-wheel dashboard | RTOS diagnostics |
| --- | --- | --- |
| Six reported axes, eight buttons, a switchable D-pad, and two clutch paddles with an adjustable bite point. | Speed, RPM, gear, shift-bar scaling, input mode, and clutch bite point on a 284 × 76 pixel logical display. | An optional screen shows thread stack use, wake-up latency, soft deadline misses, and heap statistics from a test heap. |

## Get it running

1. Follow the [firmware build guide](docs/build.md) for Zephyr 4.4.0 and the `weact_stm32wb55_core` board.
2. Connect the display and controls using the [wiring reference](docs/hardware.md), then flash the board and pair it as **Marco's GT3 Wheel**.
3. Check buttons and axes in Windows with `joy.cpl`. For live dashboard data, set up the [SimHub telemetry bridge](telemetry_bridge/README.md).

Hold `wheel_button_3` and `wheel_button_5` together for three seconds to switch between joystick and D-pad input. The display shows the active mode as `JOY` or `DPAD`.

## Read the code

| Start here | What you’ll find |
| --- | --- |
| [Gamepad input](firmware/src/gamepad_input.c), [ADC](firmware/src/adc.c), and [buttons](firmware/src/buttons.c) | Analog filtering, dual-clutch mixing, GPIO interrupts, and HID report assembly |
| [HID over GATT](firmware/src/hog.c) | The gamepad report descriptor and notification path to the host |
| [Telemetry service](firmware/src/telemetry.c) and [display renderer](firmware/src/display.c) | A queued GATT receive path and a separate ST7789 display thread |
| [RTOS monitor](firmware/src/rtos_monitor.c) and [demonstrations](firmware/src/rtos_demo.c) | Runtime instrumentation, synchronization examples, priority inversion, and timeout-based deadlock detection |
| [Python bridge](telemetry_bridge/wheel_telemetry.py) | Parsing SimHub’s serial messages and forwarding the newest sample over BLE |

## Contributing

Issues and pull requests are welcome. Fork the repository, follow the [build guide](docs/build.md), and explain what you changed and tested in your pull request. For hardware changes, include the board, wiring changes, and checks you performed. For telemetry changes, include a sample input frame and the dashboard values you expect.

## License

[Apache License 2.0](LICENSE). Files derived from Zephyr examples retain their original copyright notices.
