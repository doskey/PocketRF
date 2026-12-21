<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">Flipper Zero apps, in your Cardputer Zero.</h3>

<p align="center">
  Sub-GHz, NFC, infrared, iButton, Bad USB, U2F, GPIO and Bluetooth tools from the<br>
  Flipper Zero firmware (Unleashed) and about 280 community apps, running natively<br>
  on the M5Stack Cardputer Zero.
</p>

<p align="center">
  <a href="#install">Install</a> ·
  <a href="#features">Features</a> ·
  <a href="#hardware">Hardware</a> ·
  <a href="#keys">Keys</a> ·
  <a href="#build">Build</a> ·
  <a href="#disclaimer">Disclaimer</a> ·
  <a href="CONTRIBUTING.md">Contributing</a>
  <br>
  English ·
  <a href="README.zh-CN.md">简体中文</a> ·
  <a href="README.zh-TW.md">繁體中文</a> ·
  <a href="README.ja.md">日本語</a> ·
  <a href="README.ko.md">한국어</a> ·
  <a href="README.es.md">Español</a> ·
  <a href="README.pt.md">Português</a> ·
  <a href="README.de.md">Deutsch</a> ·
  <a href="README.ru.md">Русский</a>
</p>

<p align="center">
  <a href="LICENSE"><img alt="license: GPLv3" src="https://img.shields.io/badge/license-GPLv3-blue"></a>
  <img alt="platform: Cardputer Zero (arm64)" src="https://img.shields.io/badge/platform-Cardputer%20Zero%20%28arm64%29-orange">
  <a href="https://github.com/doskey/PocketRF/releases"><img alt="release" src="https://img.shields.io/github/v/release/doskey/PocketRF"></a>
  <a href="https://github.com/doskey/PocketRF/stargazers"><img alt="stars" src="https://img.shields.io/github/stars/doskey/PocketRF"></a>
  <img alt="UI: 9 languages" src="https://img.shields.io/badge/UI-9%20languages-lightgrey">
</p>

<p align="center">
  <img src="docs/images/main-menu-zh.png" alt="PocketRF main menu on the C0 (Simplified Chinese)" width="720">
  <br>
  <img src="docs/images/menus-en.png" alt="PocketRF menus (English)" width="720">
</p>

## About

PocketRF brings the applications of the Flipper Zero firmware to the
M5Stack Cardputer Zero (C0, Raspberry Pi CM0, aarch64 Linux): Sub-GHz, NFC,
infrared, iButton, Bad USB, U2F, GPIO, Bluetooth remote, JavaScript and more,
with the UI in nine languages (English, Simplified and Traditional Chinese,
Japanese, Korean, Spanish, Portuguese, German, Russian). Since 0.2.0 it is built from the
[Unleashed firmware](https://github.com/DarkFlippers/unleashed-firmware)
(`unlshd-097`, a git submodule; earlier versions used the official firmware)
plus a set of small patches and a Linux hardware layer, and it ships the
community apps of [all-the-plugins](https://github.com/xMasterX/all-the-plugins)
as plugins (see [App packs](#app-packs)).

PocketRF is an independent project. It is not affiliated with, endorsed by or
sponsored by Flipper Devices Inc. or M5Stack. "Flipper" and "Flipper Zero" are
trademarks of Flipper Devices Inc.; they are used here only to say where the
applications come from.

## Disclaimer

PocketRF is for learning and for testing equipment you own or are authorised
to test. Follow the radio, NFC and infrared laws where you are, and make sure
you are allowed to transmit on a frequency before you do. Do not use it for
unauthorised access to anything or to interfere with other people's devices.
It is provided as is, without any warranty (see sections 15 and 16 of the
GPLv3); you use it at your own risk.

## Features

- **Sub-GHz** (Cap CC1101): read, save, replay and analyse common remotes,
  frequency analyser. No region restriction by default (`POCKETRF_REGION`
  limits it).
- **NFC** (ST25R3916 on the Cap): read every protocol the firmware supports,
  emulate cards including MIFARE Classic and ISO15693/SLIX. Without a Cap NFC
  chip, 13.56 MHz IC cards can be read, written and emulated through a
  **Chameleon Ultra** on USB instead. See [NFC through a Chameleon](#nfc-through-a-chameleon).
- **Infrared**, **iButton**, **GPIO / UART bridge / I2C**.
- **Bad USB, U2F, USB serial, USB remote** over the USB-C port (device mode).
- **Bluetooth**: Flipper mobile app, Bluetooth remote, BadUSB over BLE.
- Apps shipped with the firmware (Snake, JavaScript, …), sounds on the C0
  speaker, the C0 keyboard for navigation and text entry.
- **App packs**: about 280 community apps (games, tools, infrared remotes,
  Sub-GHz and NFC tools) in the Apps menu, loaded as plugins.
- **Languages**: English, Simplified Chinese, Traditional Chinese, Japanese,
  Korean, Spanish, Portuguese, German and Russian (Settings > Language), with
  CJK glyphs drawn sharp for the C0 LCD. The system apps, the plugin apps,
  app names and category folders are all translated.
- **125 kHz RFID** through an external reader: Chameleon Ultra over USB
  (read, emulate, write T5577) or a UART reader such as the RDM6300 (read
  EM4100). See [125 kHz RFID readers](#125-khz-rfid-readers).

## Hardware

- M5Stack Cardputer Zero (C0) with its stock Linux image.
- For Sub-GHz and NFC: the **Cap CC1101** module (CC1101 + ST25R3916), or a
  third-party Cap with the same chips (see [Cap setup](#cap-setup)). Without
  one, Sub-GHz and NFC show their "no module" screens and the rest works.

### Pins and backends

| Feature | Hardware | Backend |
|---|---|---|
| Sub-GHz | Cap CC1101 (CC1101 on `/dev/spidev0.1`, GDO0 G15, RF switch G14; other Caps: Settings → Cap Pins) | upstream CC1101 driver, async RX by GPIO edge capture, async TX by a realtime pulse thread |
| NFC | Cap CC1101 (ST25R3916 on `/dev/spidev0.2`, IRQ G23) | upstream ST25R3916 driver |
| Infrared | built-in IR (TX G12, RX G13) | LIRC (`/dev/lirc*`), GPIO fallback |
| iButton | 1-Wire on G22 without a Cap (Settings → Cap Pins) | GPIO, realtime thread for emulation |
| BadUSB, U2F, USB serial, USB remote | USB-C (device mode) | configfs gadget `pocketrf` (HID, ACM) |
| Bluetooth (mobile app, Bluetooth remote, BadUSB over BLE) | built-in BLE | BlueZ over D-Bus (GATT application, advertisements, agent) |
| GPIO, UART bridge, I2C | Grove / GPIO header | gpiochip, termios, i2c-dev |
| 125 kHz RFID | Chameleon Ultra/Lite on USB (Host mode), or a UART reader with TX on an EXT line (Settings → Cap Pins) | Chameleon USB serial protocol; UART EM4100 frames at 9600 baud |

### 125 kHz RFID readers

The C0 has no 125 kHz coil, so the 125 kHz RFID app works through an external
reader. Without one (no Chameleon plugged in and no UART reader set up) the
app only says what to attach, and Read, Emulate and Write are not offered.

- **Chameleon Ultra** on a USB port. The C0's USB-C port
  must be in Host mode. Read: EM4100 (and its 16/32-bit variants), HID Prox
  (H10301), ioProx, Viking, PAC/Stanley and Jablotron. Emulate: the same
  protocols. Write to T5577 tags: firmware 2.2 or newer (writes are checked by
  reading the tag back). PocketRF switches the Chameleon to reader mode and
  uses slot 8 for emulation; the slot, the active slot and the device mode are
  restored when PocketRF lets the Chameleon go. A Chameleon Lite has no
  reader, so with it only saved keys can be emulated.
- **UART reader** (RDM6300, Seeed Grove 125 kHz reader, ID-12LA and other
  readers that send `STX + 10 hex + checksum + ETX` at 9600 baud): reads
  EM4100 only. Wire the reader's TX to any of G7, G14, G15, G22, G23 or G26
  (G15 is the Grove RX pin) and pick that line in **Settings → Cap Pins →
  125 kHz UART reader → Reader TX pin**. The line may also be one the Cap
  uses: PocketRF asks before saving and then leaves the wiring to you.
  PocketRF only listens on the line (a software UART from the line's edge
  timestamps), so the C0 never drives it. The internal I2C (G2/G3) and SPI
  lines cannot be chosen: taking them stops the keyboard or the screen. Many
  of these boards run at 5 V: put a divider (for example 1 kΩ / 2 kΩ) on TX,
  because the C0 takes 3.3 V only.

Read ASK (Regular) is the only extra read mode; PSK, FDX-B (animal tags) and
RAW reads need the coil and are not offered. Write with password is not
offered either.

The 125 kHz app-pack apps are installed too (Apps → RFID, Tools, GPIO). EM4100
Key generator, FDX-B Maker, KyberWrite, T5577 MultiWriter and T5577 Raw Writer
read and write through the reader above; T5577 writes need a Chameleon Ultra,
and steps that read a T5577 back report that nothing answered. DCF77
Transmitter, DCF77 Clock Spoof, RFID Metal Detector and MagSpoof drive the
F0's own coil: on the C0 they only say so.

### NFC through a Chameleon

The 13.56 MHz NFC apps use the Cap's ST25R3916. Without it (no Cap, or a
third-party Cap without the NFC chip) PocketRF falls back to a **Chameleon
Ultra** on USB, so people who own a Chameleon but no Cap can still work with
IC cards. The Chameleon's reader speaks ISO14443-A, which covers:

- **Read**: card UID, NTAG / MIFARE Ultralight, MIFARE Classic (with the key
  dictionary), and the basic information of ISO14443-4 cards (DESFire, bank
  cards). Reading starts automatically when a Chameleon is plugged in.
- **Write**: write a saved dump back to a card (Ultralight / NTAG, MIFARE
  Classic), and to **Gen1a / Gen2 / Gen4 magic** cards (Detect Reader is not
  needed for a magic UID write).
- **Extract MFC Keys (MFKey32)**: emulate the Classic card from the read menu;
  as a reader authenticates, the Chameleon records the nonces and PocketRF
  turns them into keys, exactly as with the Cap.
- **Emulate**: the saved card is loaded into the Chameleon's slot 8 and the
  Chameleon answers readers. The slot is restored when you leave; PocketRF
  never writes the Chameleon's flash. A Chameleon Lite can emulate but not read.

What the Chameleon's reader cannot do (hardware, not PocketRF): ISO15693,
FeliCa and ISO14443-B cards, and the on-device nested / darkside cracking of a
MIFARE Classic card whose keys are not in the dictionary (use the dictionary
attack and MFKey32, which cover most cards).

The **Settings > Chameleon** app shows the attached Chameleon's firmware,
model and battery, and the contents of its 8 card slots.

### Cap setup

On the first start PocketRF asks which Cap is attached: the official CC1101
Cap, a third-party Cap, or none. Until you answer, nothing on the Cap
connector is powered or driven. Change it later in **Settings → Cap Pins**;
the choice is saved in `~/.pocketrf/int/cap.conf` and takes effect when
PocketRF restarts (it does so after saving).

A third-party Cap must use the same chips (CC1101 for Sub-GHz, ST25R3916 for
NFC) and 3.3 V logic. You choose the CC1101 chip select (G7, or another line
that PocketRF drives), GDO0, the antenna switch (none, the official wiring, or
two lines with a level pair per band), the NFC IRQ (the NFC chip select is
always G22), an optional power-enable line and its level, the 5 V output (off
unless you turn it on) and the iButton line. Usable lines are G7 (CC1101 chip
select only), G14, G15, G22, G23 and G26; the internal I2C (G2/G3), SPI and IR
lines cannot be chosen.

To protect the board, PocketRF:

- refuses a configuration that uses a line twice;
- reads every line it is about to drive with the pull-up and then the
  pull-down, and leaves it alone if the board holds it at the other level;
- checks the chip IDs after power-up, switches off a radio whose chip does not
  answer (and the Cap, if none answers), and never transmits before the
  CC1101 has answered;
- starts with the Cap off if it stopped during the previous check;
- keeps other apps (GPIO, WiFi apps) off the lines the Cap uses.

Software cannot measure voltages: check the wiring and the logic level of a
third-party board before you power it. The result of the first check of a new
configuration is shown after the restart and under **Status**.

#### Caps made for the Cardputer-Adv

Many third-party Caps are printed with the pin names of the ESP32-S3
Cardputer-Adv. The EXT header has the same layout on the C0, so such a Cap
fits, but its labels name other lines. The Cap Pins form shows each line with
its EXT pin (`G14/P12` = G14 on EXT pin 12). Match by pin:

| EXT pin | 1 | 3 | 5 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Cardputer-Adv label | G3 | G4 | G6 | G40 | G8 | G14 | G9 | G39 | G13 | G5 | G15 |
| C0 line | G26 | G23 | G22 | G11 (SCK) | G2 (SDA) | G10 (MOSI) | G3 (SCL) | G9 (MISO) | G14 | G7 | G15 |

Pins 2, 4 and 6 are 5 V in, GND and 5 V out on both.

The common **NRF24L01 + CC1101** Cap (labels: CC1101 CS G15, GDO0 G13; nRF24
CS G04, CE G03) has its own entry, **Settings → Cap Pins → NRF24+CC1101 Cap**:
CC1101 CS G15, GDO0 G14, no antenna switch, 5 V output on, and the nRF24's
chip select G23 held high (**Other CS**) so the nRF24 stays off the shared SPI
bus. The nRF24 itself is not used by PocketRF. Choosing the official CC1101
Cap for this board does not work: that profile selects the CC1101 on G7.

With the official Cap, G26 (power) and the 5 V output are switched on at start
and the NFC overlay is loaded. Both stay after exit: the LCD shares SPI0 and the Cap's 3.3 V rail, and dropping
them leaves the panel colour-inverted or frozen. On exit the UART pin functions
are restored and the LCD's inversion mode is re-sent from the board's panel
firmware (as after Cap setup). Caps are not hot-swappable:
change them with the device off. Without a Cap, Sub-GHz and NFC show their
normal "no module" screens.

## Install

Download `pocketrf_<version>_arm64.deb` from the
[Releases](https://github.com/doskey/PocketRF/releases) page, copy it to the
C0 and run:

    sha256sum -c pocketrf_*_arm64.deb.sha256   # optional check
    sudo apt install ./pocketrf_*_arm64.deb

PocketRF then appears in APPLaunch. It needs SPI, GPIO, LIRC, the USB gadget
and BlueZ, so the package installs a sudoers rule that lets the launcher (a
member of the `gpio` group) start it as root. Data (the Flipper SD card)
lives in `~/.pocketrf/sd` of the user who started it.

To uninstall, quit PocketRF first (so no process is running), then run
`sudo apt remove pocketrf` (the package name is all lowercase: apt
names are case-sensitive, so `PocketRF` is not found). That removes the app but keeps your data in
`~/.pocketrf`; delete that folder too for a clean removal.

PocketRF used to be called FilpperApp and then FlipperApp (packages
`filpperapp`, `flipperapp`). Installing `pocketrf` replaces either package, and
the first start moves `~/.flipper` or `~/.filpper` to `~/.pocketrf`.
Environment variables are now `POCKETRF_*` (was `FILPPER_*`/`FLIPPER_*`).

## Keys

| Key | In menus and apps | In text and hex entry screens |
|---|---|---|
| F / X / Z / C (or Fn + F/X/Z/C, the arrow keys) | Up / Down / Left / Right | F/X/Z/C type letters; the arrow keys move the cursor (Up = start, Down = end) |
| Enter | OK | Save |
| Space | Back | Types a space (the Flipper keyboard's Shift+_) |
| Backspace | Back | Deletes before the cursor, or the selection |
| Letters, digits | | Type into the field and light up the soft key; Shift / Caps Lock set the case shown |
| Shift + arrows, Ctrl+A | | Select text; typing or Backspace replaces it |
| Esc | Shows "Hold Esc for 5 s to exit" | Back (cancel) |
| Esc held 5 s | Exits PocketRF | Exits PocketRF |
| Ctrl+Q | Exits PocketRF | Exits PocketRF |

The same key help is in Settings > Help on the device.

Sym-layer symbols arrive from the keyboard driver as borrowed key codes
(Sym+E is `KEY_SCROLLLOCK`); PocketRF turns them back into characters with
the same table as the driver's console keymap, so Sym+E types `_`.
Characters the Flipper keyboard does not have (for example `-` or `.`) are
ignored, so names stay valid for the apps.

![Settings > Help](docs/images/settings-help.png)

## Build

Host (x86_64 or the device itself):

    git submodule update --init --recursive
    sudo apt install cmake ninja-build protobuf-compiler python3-pil libasound2-dev libdbus-1-dev
    cmake -B build -G Ninja && cmake --build build

Package (`dist/pocketrf_<version>_<arch>.deb`):

    packaging/build_deb.sh                 # native
    ARCH=arm64 packaging/build_deb.sh      # cross, needs gcc-aarch64-linux-gnu

On an Apple Silicon Mac, `packaging/mac/build_mac.py` runs `build_deb.sh`,
the tests and a headless start of the installed package in a throwaway Debian
arm64 VM, and `packaging/mac/install_mac.py` installs the result on a C0 over
USB ADB (see `packaging/mac/README.md`).

A cross build takes the arm64 libraries from `CARDPUTER_SYSROOT=<BSP sysroot>`
or `POCKETRF_DEPS_ROOT=<dir>`; with neither, `packaging/fetch_arm64_deps.sh`
unpacks the Ubuntu 24.04 arm64 dev packages into `build-deps-arm64/`.

Tests: `ctest --test-dir build` runs the furi smoke test and the BLE test
(`tests/ble/run.sh`: a mock BlueZ on a private D-Bus bus plays a phone, does
an RPC ping over the serial service, then switches to the Bluetooth remote
app and checks HID key reports).

## App packs

The Unleashed app packs ([all-the-plugins](https://github.com/xMasterX/all-the-plugins),
submodule `packs/all-the-plugins`) are not linked into PocketRF. Each app is
built as its own shared object, `apps/<Category>/<appid>.fap` (plugins of an
app: `apps_data/<appid>/plugins/<name>.fal`), installed under
`/usr/lib/pocketrf/fap` and linked into the SD card folder at start, so the
Apps menu, the Archive and the apps' own file paths work as on a Flipper.

- `packs/apps.list` names the apps that are built: everything except apps
  for hardware on the Flipper's GPIO header (the C0 has none) and iButton. Most ESP32/ESP8266 WiFi-board apps are not built, but two run
  on the C0's own WiFi through an in-process virtual board: **WiFi Scanner**
  and **ESP32 WiFi Marauder** (scanning and the Marauder CLI; the monitor-mode
  commands — sniff, deauth, beacon/probe spam, PMKID — are refused, as the
  BCM43439 chip cannot do them). Six apps that build but do not run on the C0
  are left out too: Catacombs Of The Damned, Maze of doom, Flipcraft, Furious
  Birds, Reaction test and Super-chip.
- An app is packaged only if it compiles for aarch64 Linux and every symbol it
  needs is provided by PocketRF (`scripts/stage_packs.py`); apps that touch
  STM32 registers or timers directly are left out. The list of packaged and
  left-out apps is in `/usr/share/doc/pocketrf/app-packs.txt`.
- Each file carries the Flipper app manifest (name, icon, API version) and a
  PocketRF ABI tag. PocketRF refuses a plugin built for another firmware API
  major version or a newer minor version, or for another ABI, with an error
  instead of a crash. Flipper Zero `.fap` files (ARM Thumb code) cannot run on
  the C0 and are reported as such.
- Building: the `pocketrf_packs` CMake target (`ninja -k 0 pocketrf_packs`),
  then `scripts/stage_packs.py`; `packaging/build_deb.sh` does both
  (`PACKS=0` skips them).

## How it works

The firmware's `furi` runtime runs on FreeRTOS inside a single Linux process:
all tasks share one kernel thread and switch stacks in user space, as on a
microcontroller ([details and measurements](tests/furi/freertos-speed.md)). `targets/cp0/furi_hal` is a Linux backend for `furi_hal`
(spidev, GPIO character device, LIRC, USB gadget configfs, BlueZ D-Bus,
termios, ALSA). The 128x64 UI is scaled 2.5x to the full width of the 320x170 framebuffer.

## Environment variables

| Variable | Default | Meaning |
|---|---|---|
| `POCKETRF_HOME` | `~/.pocketrf` | Data root (`sd/` is the Flipper SD card) |
| `POCKETRF_SD` | `$POCKETRF_HOME/sd` | Directory used as `/ext` |
| `POCKETRF_DISPLAY` | auto | `fbdev`, `sdl` or `headless` |
| `POCKETRF_FBDEV` | `/dev/fb0` | Framebuffer |
| `POCKETRF_SCALE` | `fit` | `fit`: 2.5x, 320x160; `fill`: 320x170, stretched; `2`: 2x, 256x128, even pixels |
| `POCKETRF_DRM` | the card behind `POCKETRF_FBDEV` | fbdev backend: draw through DRM so screen updates pause while the CC1101 reads RSSI; `/dev/dri/cardN` picks the card, `0` writes the framebuffer instead |
| `POCKETRF_CJK_FONT` | `/usr/share/pocketrf/fonts/pocketrf-cjk.bin` | CJK glyph file |
| `POCKETRF_KEYBOARD` | auto | evdev keyboard device |
| `POCKETRF_SCRIPT` | | Key/screenshot script (works with any display backend) |
| `POCKETRF_LOG_LEVEL` | saved setting | `trace`, `debug`, `info`, `warn`, `error` for this run |
| `POCKETRF_REGION` | unset (no restriction) | `EU`/`US`/`JP` limits Sub-GHz to that band plan |
| `POCKETRF_CAP_POWER` | `1` | `0` leaves Cap power alone |
| `POCKETRF_CAP_PROFILE` | `int/cap.conf` | `official` or `none` for this run (tests, recovery) |
| `POCKETRF_NFC_OVERLAY` | `1` | `0` skips loading the `spi0-spidev2-gpio22-overlay` overlay |
| `POCKETRF_SPI_SUBGHZ` / `POCKETRF_SPI_NFC` | `/dev/spidev0.1` / `/dev/spidev0.2` | Cap SPI devices |
| `POCKETRF_SPI_MAX_HZ` | | SPI clock cap |
| `POCKETRF_GPIOCHIP` | auto | GPIO character device |
| `POCKETRF_IR_TX` / `POCKETRF_IR_RX` | first LIRC device | LIRC device, or `gpio` |
| `POCKETRF_USB_UDC` | first UDC | USB device controller |
| `POCKETRF_USB_CLI` | `0` | `1` also exposes the Flipper CLI as USB serial |
| `POCKETRF_BT` | `1` | `0` disables Bluetooth |
| `POCKETRF_BT_ADAPTER` | `/org/bluez/hci0` | BlueZ adapter |
| `POCKETRF_NAME` | hostname | Device name (BLE name, About) |
| `POCKETRF_NO_RT` | unset | `1` disables realtime (SCHED_FIFO) threads |
| `POCKETRF_AUDIO_DEVICE` | `default` | ALSA device for the speaker |
| `POCKETRF_I2C_EXTERNAL` | unset (none) | External I2C bus, e.g. `/dev/i2c-1`. Off by default: on the C0 that is the internal bus of the keyboard, battery gauge and clock, and apps that probe it can hang it |
| `POCKETRF_UART_USART` | `/dev/serial0` | GPIO UART |
| `POCKETRF_CHAMELEON_TTY` | auto (USB 6868:8686) | Chameleon serial device |
| `POCKETRF_LF_UART` | unset (the line set in Cap Pins) | A TTY to read the 125 kHz UART reader from instead (USB serial adapter, tests) |

## Chinese and other non-ASCII text

Flipper's fonts are ASCII only. Text in UTF-8 that they cannot draw (file
names, and the CJK UI languages) uses `fonts/pocketrf-cjk.bin`, converted from
Fusion Pixel Font (OFL-1.1, see `fonts/README.md`). One CJK character takes
8x8 Flipper pixels, the line height of the Flipper fonts, so layouts stay as
they are. In the 128x64 frame it is an 8 px glyph; on the LCD it is drawn
from the 10 px glyph at twice its size (20 LCD pixels), at the LCD's own
resolution instead of the blurrier 2.5x scaling. With `POCKETRF_SCALE=2` the
8 px glyph, doubled, is used as is. Text in bold (FontPrimary) is drawn one
LCD pixel bolder.

Japanese, Korean and Traditional Chinese use their own glyph shapes
(`fonts/pocketrf-cjk-<ja|ko|zh_tw>.bin`, holding only the glyphs that differ
from the base font), so shared characters look the way readers of
that language expect. Accented Latin letters (Spanish, Portuguese, German) and
Cyrillic are drawn in Flipper-style fonts (`platform/cp0_latin.c`): the
u8g2 fonts that have them where they exist, and accents composed onto the
Flipper letters where they do not, so they match the English text around them.

## Language

Settings > Language switches the whole UI between English (default),
简体中文, 繁體中文, 日本語, 한국어, Español, Português, Deutsch and Русский; the
choice is saved in `~/.pocketrf/language` (`POCKETRF_LANG=en|zh-Hans|zh-Hant|
ja|ko|es|pt|de|ru` overrides it for one run). Apps keep their
English strings: text is translated where it is drawn (patch 0013 hooks the
canvas and the GUI elements), so file names, keys and logic are untouched,
and file names or typed text are never translated.

Translations live in `i18n/<lang>.po` (`zh_Hans`, `zh_Hant`, `ja`, `ko`,
`es`, `pt`, `de`, `ru`; gettext format, compiled into the binary by
`scripts/i18n_gen.py`, which also checks that every character can be drawn).
`i18n/zh_Hans.po` is the reference catalog: the others follow its entries.

- `msgctxt "<app id>"` limits an entry to one app's screens.
- Entries flagged `c-format` match drawn text with the values filled in
  (`Keys found: %d/%d`); `%1$s` in the translation reorders them.
- Text with several lines that has no entry of its own is translated line by
  line, and every line of an entry also counts as an entry.
- One CJK character is 8 Flipper pixels wide, and Latin text keeps the
  Flipper fonts: check the width against the 128x64 layout, and keep button
  labels about as short as the English. `POCKETRF_I18N_MISSES=<file>` logs drawn text that has no
  translation and text drawn past the screen edge.

After app sources change, `scripts/i18n_extract.py build/generated/apps.cmake
build/pocketrf.pot --extra build/generated/applications.c --extra
targets/cp0/apps --extra platform --po i18n/zh_Hans.po` adds the new strings
to the catalog (with file:line references for context) and keeps the
translations. Card parsers of the NFC "supported cards" plugins (foreign
transit cards) stay in English.

The app-pack apps, their names in the Apps menu and the category folders are
translated in `i18n/packs/<lang>.po`, without `msgctxt` (one catalog for all
plugins); an entry that `i18n/<lang>.po` already translates wins. Game names,
brand names and protocol names stay in English.

## Status and limits

All firmware apps build and run, including the
Apps-menu ones shipped with the firmware (Bluetooth remote, USB remote, Snake).
Tested on a C0 with the Cap CC1101: Sub-GHz receive and transmit (checked
against a Flipper Zero), NFC reading, MIFARE Classic and ISO15693
emulation, the speaker, the keyboard and the Chinese UI. The other backends
(infrared, iButton, USB, Bluetooth, GPIO) are written against the C0 pinout
and tested on a PC (mock BlueZ); reports from real hardware are welcome.
Known limits:

- NFC: card reading works for every supported protocol. In emulation the chip
  answers anticollision itself, so the card's UID always emulates. MIFARE
  Classic emulation passes a Flipper's read (16 of 16 sectors on a 1K card).
  Its encrypted answers carry custom parity bits, which the chip cannot frame
  in card mode, so they go out in the chip's transparent mode, as on the
  Flipper: the ISO14443A waveform is clocked out of SPI0 at fc/8 with the chip
  deselected. The chip only modulates while SCLK is high, so SCLK is held high
  for the waveform through `/dev/gpiomem`; without access to it, about one
  answer in nine fails at the reader. ISO15693 (and SLIX) emulation works
  too: a Flipper reads the UID, system info and all blocks.
- Sub-GHz: TX timing comes from a realtime thread on Linux, so jitter is in
  the tens of microseconds. Fine for common OOK/2-FSK remotes.
- Rolling-code keystores: the manufacturer keystores that Unleashed ships
  (`subghz/assets/keeloq_mfcodes`, `nice_flor_s`, `alutech_at_4n`, …) are
  encrypted with the Flipper's secure-enclave key and cannot be decrypted on
  the C0, so KeeLoq and other rolling-code remotes show no manufacturer name
  and cannot be sent from a decoded key. A plain-text user keystore
  (`subghz/assets/keeloq_mfcodes_user`, Flipper format, `Encryption: 0`) is
  read normally.
- iButton: Dallas key emulation answers resets from a 1 ms poll and may be
  unreliable; reading and Cyfral/Metakom work better.
- iButton uses the line set in Settings → Cap Pins: G22 (EXT pin 5) without
  a Cap. With the official Cap G22 is the NFC chip select, so iButton is off.
- 125 kHz RFID needs an external reader (see
  [125 kHz RFID readers](#125-khz-rfid-readers)). A Chameleon Ultra on USB
  reads EM4100 tags on a real C0 ([issue #33](https://github.com/doskey/PocketRF/issues/33));
  the UART reader driver is only tested against simulated signals so far.
- USB serial cannot see the host's baud rate or DTR (ACM gadget limit).
- Bluetooth: as on the Flipper, the Bluetooth setting takes effect when you
  leave the Bluetooth settings screen. Bonds are stored by BlueZ, not in the Flipper key file; radio
  test modes are not available.

## Contributing

Issues and pull requests are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md).

## Licence

PocketRF is free software under the GNU General Public License v3.0
([LICENSE](LICENSE)), the same licence as the Flipper Zero firmware it is
built from. Third-party parts and their licences (FreeRTOS kernel port and
`printf` under MIT, the CJK glyphs under the SIL Open Font License 1.1) are
listed in [NOTICE](NOTICE).

## Author

PocketRF is made by **doskey** ([doskey.net](https://doskey.net)). The
applications are the work of Flipper Devices Inc. and the Flipper Zero
firmware contributors.
