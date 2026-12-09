# Firmware design

The firmware uses separate threads for input sampling, HID notifications, telemetry processing, and display rendering. The wheel receives simulator data on a custom GATT characteristic and sends control inputs through HID over GATT. The Windows host can use the device as a gamepad before the telemetry bridge is started.

## Signals and scheduling

| Path | Implementation |
| --- | --- |
| Buttons and analog axes | [GPIO callbacks](../firmware/src/buttons.c) set event flags. The [input thread](../firmware/src/gamepad_input.c) reads the controls and assembles the report. |
| Gamepad transmission | The [HID thread](../firmware/src/hog.c) consumes a bounded message queue and sends GATT notifications. When the input queue fills, the producer replaces stale updates with the latest report. |
| Dashboard telemetry | [The GATT write callback](../firmware/src/telemetry.c) decodes and queues dashboard samples for the telemetry thread. [The Python bridge](../telemetry_bridge/wheel_telemetry.py) limits forwarding to 30 updates per second. |
| Display updates | [The display thread](../firmware/src/display.c) wakes on a semaphore and limits refreshes to prevent redundant redraws. |

The report contains eight buttons, six signed axes, and a D-pad hat value. In D-pad mode, the X and Y inputs map to hat directions. The input thread handles the three-second toggle and suppresses both toggle buttons while they are held together.

## RTOS monitor and demonstrations

The [optional monitor](../firmware/src/rtos_monitor.c) samples stack high-water marks, the usage of an instrumented test heap, monitor wake-up latency, and deadline misses reported by application threads. A mutex protects the display snapshot and event log. The miss counters represent soft deadlines used for observation.

The [demonstration threads](../firmware/src/rtos_demo.c) illustrate four RTOS behaviors:

- A producer and consumer exchange samples through a message queue and semaphore.
- Equal-priority tasks interleave their updates to an atomic counter.
- Three tasks show priority inversion and mutex priority inheritance.
- Two tasks acquire mutexes in opposite order and use a timed lock to report the blocked cycle.

Use the [diagnostics build](build.md#diagnostics-build) to see the monitor and log on the panel.
