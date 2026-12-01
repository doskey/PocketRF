# FilpperApp

An all-in-one port of the official Flipper Zero firmware applications to the
M5Stack CardputerZero (Raspberry Pi CM0, aarch64 Linux). Not affiliated with
Flipper Devices; "Flipper" is their trademark. Licensed GPLv3 like upstream.

The firmware's `furi` runtime runs on the FreeRTOS POSIX port inside a single
Linux process. `targets/cp0/furi_hal` is a Linux backend for `furi_hal`
(spidev, i2c-dev, termios, sysfs, ALSA). The 128x64 UI is drawn 2x on the
320x170 framebuffer.

## Build (host or device)

    git submodule update --init --recursive
    scripts/apply_patches.sh
    sudo apt install cmake ninja-build protobuf-compiler python3-pil libasound2-dev
    cmake -B build -G Ninja && cmake --build build

Run: `./build/filpper`. Useful environment variables:

| Variable | Default | Meaning |
|---|---|---|
| `FILPPER_SD` | `~/.filpper/sd` | Directory used as `/ext` |
| `FILPPER_DISPLAY` | `fb` | `headless` for tests |
| `FILPPER_SCRIPT` | | Headless key/screenshot script |
| `FILPPER_REGION` | unset | `EU`/`US`/`JP` radio region |
| `FILPPER_SPI_SUBGHZ` | `/dev/spidev0.1` | CC1101 on the Cap |
| `FILPPER_SPI_NFC` | `/dev/spidev0.2` | ST25R3916 on the Cap |
| `FILPPER_I2C_EXTERNAL` | `/dev/i2c-1` | External I2C bus |
| `FILPPER_UART_USART` | `/dev/serial0` | GPIO UART |

## Status

Phase 0: all apps except 125 kHz RFID build, link and start. Radio,
NFC, IR, USB and BLE hardware backends report "not available" for now and
arrive in later phases.
