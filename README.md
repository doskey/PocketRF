# FilpperApp

An all-in-one port of the official Flipper Zero (F0) firmware applications to
M5Stack Cardputer Zero (C0, Raspberry Pi CM0, aarch64 Linux). This project is
independent of Flipper Devices. "Flipper" is their trademark. Licensed GPLv3 like upstream.

The build selects either the FreeRTOS POSIX port or a native Linux Furi
prototype. The application runs in a single Linux process.
`targets/cp0/furi_hal` implements the hardware abstraction layer
(spidev, GPIO character device, LIRC, USB gadget configfs, BlueZ D-Bus,
termios, ALSA). The 128x64 UI is scaled 2.5x to the full width of the 320x170 framebuffer.

## C0 native package on Apple Silicon

The [Mac build and installation guide](packaging/c0_native/README.md) covers
the ARM64 Debian package with selected official F0 apps, public NFC tags,
receive-only Sub-GHz and 28 built-in plugins. The build applies the project's
patches to a temporary copy of the pinned firmware and leaves `upstream/`
unchanged.

See the [C0 queue benchmarks](tests/furi/results/c0-2026-12-05/README.md)
and [hardware test results for the separate diagnostic app](tests/furi/results/c0-2026-12-05/interop.md).

## Hardware

| Feature | Hardware | Backend |
|---|---|---|
| Sub-GHz | Cap CC1101 (CC1101 on `/dev/spidev0.1`, GDO0 G15, RF switch G14) | upstream CC1101 driver, async RX by GPIO edge capture, async TX by a realtime pulse thread |
| NFC | Cap CC1101 (ST25R3916 on `/dev/spidev0.2`, IRQ G23) | upstream ST25R3916 driver |
| Infrared | built-in IR (TX G12, RX G13) | LIRC (`/dev/lirc*`), GPIO fallback |
| iButton | 1-Wire on G22 | GPIO, realtime thread for emulation |
| BadUSB, U2F, USB serial, USB remote | USB-C (device mode) | configfs gadget `filpper` (HID, ACM) |
| Bluetooth (mobile app, Bluetooth remote, BadUSB over BLE) | built-in BLE | BlueZ over D-Bus (GATT application, advertisements, agent) |
| GPIO, UART bridge, I2C | Grove / GPIO header | gpiochip, termios, i2c-dev |
| 125 kHz RFID | none | left out |

The Cap is powered on at start (G26, 5 V out) and the NFC overlay is loaded.
Both stay after exit: the LCD shares SPI0 and the Cap's 3.3 V rail, and dropping
them leaves the panel colour-inverted or frozen. On exit the UART pin functions
are restored and the LCD's inversion mode is re-sent from the board's panel
firmware (as after Cap setup). Caps are not hot-swappable:
change them with the device off. Without a Cap, Sub-GHz and NFC show their
normal "no module" screens.

## Install on CardputerZero

    sudo apt install ./filpperapp_0.1.0_arm64.deb

FilpperApp appears in APPLaunch. The launcher starts it through `sudo`
(rule in `/etc/sudoers.d/filpperapp` for the `gpio` group), because it needs
SPI, GPIO, LIRC, the USB gadget and BlueZ. Data (the Flipper SD card) lives
in `~/.filpper/sd` of the user who started it.

## Build

Install the host dependencies on Debian 12. The icon generator needs the
`heatshrink2` Python module or the `heatshrink` command. The commands below
build the latter from the pinned submodule.

    git submodule update --init --recursive
    sudo apt install build-essential cmake ninja-build pkg-config protobuf-compiler python3-protobuf python3-pil python3-colorlog libasound2-dev libdbus-1-dev dbus-daemon libdrm-dev libbsd-dev
    make -C upstream/lib/heatshrink heatshrink
    export PATH="$PWD/upstream/lib/heatshrink:$PATH"

The default application build and package use FreeRTOS.

    cmake -B build -G Ninja && cmake --build build

Package (`dist/filpperapp_<version>_<arch>.deb`):

    packaging/build_deb.sh                 # native
    ARCH=arm64 packaging/build_deb.sh      # cross, needs gcc-aarch64-linux-gnu

A cross build takes the arm64 libraries from `CARDPUTER_SYSROOT=<BSP sysroot>`
or `FILPPER_DEPS_ROOT=<dir>`; with neither, `packaging/fetch_arm64_deps.sh`
unpacks the Ubuntu 24.04 arm64 dev packages into `build-deps-arm64/`.

Use `ctest --test-dir build` for the upstream Furi suite, smoke and
concurrency tests, and the BLE test
(`tests/ble/run.sh`: a mock BlueZ on a private D-Bus bus plays a phone, does
an RPC ping over the serial service, then switches to the Bluetooth remote
app and checks HID key reports).

Tag `v0.1.0-freertos` marks the baseline on `main`. The `linux-app` preset
builds `build-linux-app/filpper` with native Linux Furi and the regular
application registry and resources. The test preset also runs the core
suites for both backends, the desktop integration test and the BLE mock.

    cmake --preset linux-app
    cmake --build --preset linux-app
    ctest --preset linux-app

See the [full application test report](tests/furi/app.md) for screenshots
and platform limits. For faster iteration on the Linux core alone, use
the following presets.

    cmake --preset linux-furi
    cmake --build --preset linux-furi
    ctest --preset linux-furi

To compare both implementations, build both sets of tests.

    cmake -B build-furi -G Ninja -DFILPPER_FURI_ONLY=ON -DFILPPER_TEST_LINUX_FURI=ON
    cmake --build build-furi
    ctest --test-dir build-furi --output-on-failure

See the [Furi prototype and test results](tests/furi/README.md) for scope,
host adaptations, comparison commands and measurements.

## Environment variables

| Variable | Default | Meaning |
|---|---|---|
| `FILPPER_HOME` | `~/.filpper` | Data root (`sd/` is the Flipper SD card) |
| `FILPPER_SD` | `$FILPPER_HOME/sd` | Directory used as `/ext` |
| `FILPPER_DISPLAY` | auto | `fbdev`, `sdl` or `headless` |
| `FILPPER_FBDEV` | `/dev/fb0` | Framebuffer |
| `FILPPER_SCALE` | `fit` | `fit`: 2.5x, 320x160; `fill`: 320x170, stretched; `2`: 2x, 256x128, even pixels |
| `FILPPER_DRM` | the card behind `FILPPER_FBDEV` | fbdev backend: draw through DRM so screen updates pause while the CC1101 reads RSSI; `/dev/dri/cardN` picks the card, `0` writes the framebuffer instead |
| `FILPPER_KEYBOARD` | auto | evdev keyboard device |
| `FILPPER_SCRIPT` | | Key/screenshot script (works with any display backend) |
| `FILPPER_LOG_LEVEL` | saved setting | `trace`, `debug`, `info`, `warn`, `error` for this run |
| `FILPPER_REGION` | unset (no restriction) | `EU`/`US`/`JP` limits Sub-GHz to that band plan |
| `FILPPER_CAP_POWER` | `1` | `0` leaves Cap power alone |
| `FILPPER_NFC_OVERLAY` | `1` | `0` skips loading the `spi0-spidev2-gpio22-overlay` overlay |
| `FILPPER_SPI_SUBGHZ` / `FILPPER_SPI_NFC` | `/dev/spidev0.1` / `/dev/spidev0.2` | Cap SPI devices |
| `FILPPER_SPI_MAX_HZ` | | SPI clock cap |
| `FILPPER_GPIOCHIP` | auto | GPIO character device |
| `FILPPER_IR_TX` / `FILPPER_IR_RX` | first LIRC device | LIRC device, or `gpio` |
| `FILPPER_USB_UDC` | first UDC | USB device controller |
| `FILPPER_USB_CLI` | `0` | `1` also exposes the Flipper CLI as USB serial |
| `FILPPER_BT` | `1` | `0` disables Bluetooth |
| `FILPPER_BT_ADAPTER` | `/org/bluez/hci0` | BlueZ adapter |
| `FILPPER_NAME` | hostname | Device name (BLE name, About) |
| `FILPPER_NO_RT` | unset | `1` disables realtime (SCHED_FIFO) threads |
| `FILPPER_AUDIO_DEVICE` | `default` | ALSA device for the speaker |
| `FILPPER_I2C_EXTERNAL` | `/dev/i2c-1` | External I2C bus |
| `FILPPER_UART_USART` | `/dev/serial0` | GPIO UART |

## Status and limits

All official firmware apps except 125 kHz RFID build and run, including the
Apps-menu ones shipped with the firmware (Bluetooth remote, USB remote, Snake).
The hardware backends are written against the CardputerZero pinout but have
only been tested on a PC so far (no hardware, mock BlueZ). Known limits:

- NFC: card reading works for every supported protocol. In emulation the chip
  answers anticollision itself, so the card's UID always emulates. MIFARE
  Classic emulation passes a Flipper's read (16 of 16 sectors on a 1K card).
  Its encrypted answers carry custom parity bits, which the chip cannot frame
  in card mode, so they go out in the chip's transparent mode, as on the
  Flipper: the ISO14443A waveform is clocked out of SPI0 at fc/8 with the chip
  deselected. The chip only modulates while SCLK is high, so SCLK is held high
  for the waveform through `/dev/gpiomem`; without access to it, about one
  answer in nine fails at the reader. The ISO15693 listener needs transparent
  mode and is stubbed.
- Sub-GHz: TX timing comes from a realtime thread on Linux, so jitter is in
  the tens of microseconds. Fine for common OOK/2-FSK remotes.
- iButton: Dallas key emulation answers resets from a 1 ms poll and may be
  unreliable; reading and Cyfral/Metakom work better.
- iButton uses G22 (EXT pin 5), which the CC1101/NFC Cap uses as the NFC
  chip select, so iButton works only without that Cap.
- USB serial cannot see the host's baud rate or DTR (ACM gadget limit).
- Bluetooth: as on the Flipper, the Bluetooth setting takes effect when you
  leave the Bluetooth settings screen. Bonds are stored by BlueZ, not in the Flipper key file; radio
  test modes are not available.
