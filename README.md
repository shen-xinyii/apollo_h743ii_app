# apollo_h743ii_app

Zephyr RTOS learning project for the **ALIENTEK Apollo STM32H743II** development board.

This repository contains an out-of-tree board definition for the Apollo H743II
together with a growing set of small sample applications used to learn the
Zephyr APIs (GPIO, interrupts, UART, …).

## Hardware

The board is built around an ST **STM32H743IIT6** (Arm Cortex-M7 with FPU).

| Resource | Details |
| --- | --- |
| MCU | STM32H743IIT6, Cortex-M7, up to 480 MHz |
| System clock | 240 MHz, driven by the PLL from a 25 MHz HSE crystal |
| Flash | 2 MB internal flash |
| SRAM | ~1 MB internal SRAM |
| External flash | 16 MB QSPI NOR (`st,stm32-qspi-nor`) |
| Console | USART1, 115200 8N1, on PA9 (TX) / PA10 (RX) |

### Devicetree mapping

| Function | Alias | Node | Pin | Polarity |
| --- | --- | --- | --- | --- |
| Red LED | `led0` | `red_led` | PB1 | active low |
| Green LED | `led1` | `green_led` | PB0 | active low |
| Key 0 | `sw0` | `user_button0` (btn0) | PH3 | active low |
| Key 1 | `sw1` | `user_button1` (btn1) | PH2 | active low |
| Key 2 | `sw2` | `user_button2` (btn2) | PC13 | active low |

The board definition lives under [`boards/arm/apollo_h743ii`](boards/arm/apollo_h743ii).

## Repository layout

```
apollo_h743ii_app/
├── app/
│   ├── basic/
│   │   ├── Blinky/        # Toggle led0 every 1 s, print state on console
│   │   └── Key/           # Interrupt-driven keys control LED blinking
│   └── peripheral/
│       └── uart/
│           └── poll/      # Interrupt-driven per-character UART echo
└── boards/
    └── arm/
        └── apollo_h743ii/ # Out-of-tree board definition
```

## Sample applications

| Application | Path | Description |
| --- | --- | --- |
| Blinky | `app/basic/Blinky` | Toggles `led0` every 1 s and prints the current LED state over the USART1 console. |
| Key | `app/basic/Key` | GPIO interrupts with software debounce: KEY2 blinks the red LED, KEY1 blinks the green LED, KEY0 stops and turns both off. Each press is reported on the console. |
| UART echo | `app/peripheral/uart/poll` | Interrupt-driven UART: every character received on USART1 is immediately echoed back. |

## Prerequisites

- A Zephyr development environment (Zephyr SDK + `west`). See the
  [Zephyr Getting Started Guide](https://docs.zephyrproject.org/latest/develop/getting_started/index.html).
- The `ZEPHYR_BASE` environment variable pointing at your Zephyr checkout.
- A flashing tool — one of:
  [STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html)
  (default runner), OpenOCD, J-Link, or pyOCD.

## Building

Because the board lives in this repository, point west at the local `boards`
directory with `-DBOARD_ROOT`. For example, to build the Blinky sample:

```sh
west build -b apollo_h743ii app/basic/Blinky -- -DBOARD_ROOT=.
```

Build the other samples the same way:

```sh
west build -b apollo_h743ii app/basic/Key            -- -DBOARD_ROOT=.
west build -b apollo_h743ii app/peripheral/uart/poll -- -DBOARD_ROOT=.
```

## Flashing

```sh
west flash
```

The board defaults to the STM32CubeProgrammer runner. Other runners are
configured and can be selected explicitly:

```sh
west flash --runner openocd
west flash --runner jlink
west flash --runner pyocd
```

## Debugging

```sh
west debug
```

## Serial console

Connect a serial terminal to the board's USART1 at **115200 8N1**:

```sh
# Linux example
minicom -b 115200 -D /dev/ttyUSB0
```

## License

Source files are released under the `Apache-2.0` license (see SPDX headers).
The board definition is derived from the Zephyr `nucleo_h743zi` board
(Copyright (c) 2020 Teslabs Engineering S.L., Apache-2.0).
