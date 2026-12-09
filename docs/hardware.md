# Hardware and wiring

The target is the WeAct Studio STM32WB55 Core board with an STM32WB55CGU6, an SPI ST7789 panel, active-low buttons, and analog controls. [app.overlay](../firmware/app.overlay) is the authoritative pin mapping. Match the panel module’s supply and backlight requirements, use a common ground, and keep analog signals within the board’s ADC input range.

## Display

| Signal | STM32 pin | Notes |
| --- | --- | --- |
| SPI1 SCK | PB3 | SPI clock |
| SPI1 MOSI | PA7 | Display data |
| CS | PB2 | Active-low chip select |
| D/C | PB8 | Data/command select |

The overlay configures write-only SPI at up to 32 MHz. The dashboard renders into a 284 × 76 logical window with X/Y offsets of 18 and 82. The pixel format is RGB565.

## Analog controls

| Signal | STM32 pin | ADC1 channel | Firmware role |
| --- | --- | --- | --- |
| `x` | PA0 | 5 | HID X |
| `y` | PA1 | 6 | HID Y |
| `bite` | PA4 | 9 | Dual-clutch blend setting |
| `rx` | PA2 | 7 | HID Rx, inverted |
| `ry` | PA3 | 8 | HID Ry |
| `rz` | PA5 | 10 | HID Rz, inverted |
| `clutch_a` | PA6 | 11 | First clutch paddle |
| `clutch_b` | PA8 | 15 | Second clutch paddle |

The firmware uses the bite-point setting to blend the two clutch signals into the reported Z axis. See [adc.c](../firmware/src/adc.c) for filtering and range mapping.

## Buttons

Each switch pulls its signal to ground on press. The devicetree enables the internal pull-up, and the software watches both edges.

| Logical input | STM32 pin |
| --- | --- |
| `wheel_button_0` | PB7 |
| `wheel_button_1` | PB6 |
| `wheel_button_2` | PB5 |
| `wheel_button_3` | PB4 |
| `wheel_button_4` | PA15 |
| `wheel_button_5` | PA10 |
| `wheel_button_6` | PB1 |
| `wheel_button_7` | PB0 |
