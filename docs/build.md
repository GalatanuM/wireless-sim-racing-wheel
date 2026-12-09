# Build and run the firmware

## Prerequisites

- A Zephyr **4.4.0** west workspace and Zephyr SDK **1.0.1**. Follow the [Zephyr setup guide](https://docs.zephyrproject.org/latest/develop/getting_started/index.html) for host dependencies and the workspace setup. Use `v4.4.0` as the Zephyr revision when initializing that workspace.
- A [WeAct Studio STM32WB55 Core board](https://docs.zephyrproject.org/latest/boards/weact/stm32wb55_core/doc/index.html), the [display and controls](hardware.md), and an SWD programmer such as an ST-Link.
- The STM32WB wireless coprocessor needs a compatible **HCI-only** Bluetooth stack. Follow the Bluetooth instructions in the [board guide](https://docs.zephyrproject.org/latest/boards/weact/stm32wb55_core/doc/index.html) and the compatibility notes in your Zephyr workspace at `modules/hal/stm32/lib/stm32wb/README.rst`. The Zephyr application build targets the Cortex-M4 application core.

## Build and flash

Clone this repository inside your Zephyr workspace. Use a workspace path without spaces so Zephyr can resolve the devicetree overlay on Windows. From the west workspace root with its Python environment active, run:

```sh
west build --no-sysbuild -b weact_stm32wb55_core -s wireless-sim-racing-wheel/firmware -d build/wheel
west flash -d build/wheel
```

The build produces `build/wheel/zephyr/zephyr.elf` and `zephyr.hex`. Connect the SWD probe before flashing. The board guide describes the supported flashing runners and the separate wireless firmware setup.

## Pair and check the controls

1. Power the wheel and look for **Marco's GT3 Wheel** in your PC’s Bluetooth settings. If prompted, enter the passkey displayed on the wheel.
2. In Windows, open `joy.cpl`, select the controller, and confirm the buttons and axes respond.
3. Hold `wheel_button_3` and `wheel_button_5` for three seconds to toggle the D-pad mode. Check the `JOY` or `DPAD` indicator and confirm the updated reports on the host.
4. To populate the ST7789 dashboard with game data, follow the [Windows and SimHub bridge setup](../telemetry_bridge/README.md).

Gamepad input works while the telemetry bridge is stopped. To calibrate a new mechanical setup, start with the ADC mapping in [app.overlay](../firmware/app.overlay) and the conversion logic in [adc.c](../firmware/src/adc.c).

## Diagnostics build

Use a separate build directory to enable the RTOS monitor and its demonstration threads:

```sh
west build --no-sysbuild -b weact_stm32wb55_core -s wireless-sim-racing-wheel/firmware -d build/wheel-diagnostics -- -DEXTRA_CONF_FILE=diagnostics.conf
west flash -d build/wheel-diagnostics
```

The [diagnostics overlay](../firmware/diagnostics.conf) replaces the racing dashboard with the RTOS monitor and log view. To run the monitor by itself, set `CONFIG_RTOS_DEMO=n` in that overlay and rebuild. See the [firmware design](design.md#rtos-monitor-and-demonstrations) for the metrics and how to interpret them.
