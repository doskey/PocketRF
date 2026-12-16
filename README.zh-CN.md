<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">把 Flipper Zero 的应用装进 Cardputer Zero。</h3>

<p align="center">
  Sub-GHz、NFC、红外、iButton、Bad USB、U2F、GPIO、蓝牙等工具，<br>
  来自 Flipper Zero 固件（Unleashed）和约 280 个社区应用，原生运行在 M5Stack Cardputer Zero 上。
</p>

<p align="center">
  <a href="#安装">安装</a> ·
  <a href="#功能">功能</a> ·
  <a href="#硬件要求">硬件</a> ·
  <a href="#按键">按键</a> ·
  <a href="#编译">编译</a> ·
  <a href="#免责声明">免责声明</a> ·
  <a href="CONTRIBUTING.md">参与贡献</a>
  <br>
  <a href="README.md">English</a> ·
  简体中文 ·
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
  <img src="docs/images/main-menu-zh.png" alt="C0 上的 PocketRF 中文主菜单" width="720">
  <br>
  <img src="docs/images/menus-en.png" alt="PocketRF 英文菜单" width="720">
</p>

## 简介

PocketRF 把 Flipper Zero 固件里的应用移植到 M5Stack Cardputer Zero（C0，树莓派 CM0，aarch64 Linux）上：Sub-GHz、NFC、红外、iButton、Bad USB、U2F、GPIO、蓝牙遥控、JavaScript 等，界面支持 9 种语言（英文、简体中文、繁体中文、日文、韩文、西班牙文、葡萄牙文、德文、俄文）。从 0.2.0 起基于 [Unleashed 固件](https://github.com/DarkFlippers/unleashed-firmware)（`unlshd-097`，git 子模块；之前的版本基于官方固件），加上少量补丁和一层 Linux 硬件适配，并以插件形式附带 [all-the-plugins](https://github.com/xMasterX/all-the-plugins) 的社区应用（见[应用包](#应用包)）。

PocketRF 是独立项目，与 Flipper Devices Inc. 和 M5Stack 均无关，也未获其认可或赞助。"Flipper" 和 "Flipper Zero" 是 Flipper Devices Inc. 的商标，这里只用来说明应用的来源。

## 免责声明

本软件仅供学习，以及测试你自己拥有或获准测试的设备。使用无线电、NFC 和红外功能时请遵守当地法律法规，发射前确认你有权使用相应频段。请勿用于未经授权的访问，或干扰他人设备。本软件按原样提供，不附带任何担保（见 GPLv3 第 15、16 条），使用风险由使用者自负。

## 功能

- **Sub-GHz**（Cap CC1101）：读取、保存、重放和分析常见遥控信号，频率分析器。默认不限制地区（可用 `POCKETRF_REGION` 限制）。
- **NFC**（Cap 上的 ST25R3916）：读取固件支持的全部协议；模拟卡片，包括 MIFARE Classic 和 ISO15693/SLIX。
- **红外**、**iButton**、**GPIO / UART 桥 / I2C**。
- **Bad USB、U2F、USB 串口、USB 遥控**，走 USB-C 口（设备模式）。
- **蓝牙**：Flipper 手机 App、蓝牙遥控、BLE 版 BadUSB。
- 固件自带的应用（贪吃蛇、JavaScript 等），C0 扬声器提示音，用 C0 键盘导航和输入文字。
- **应用包**：约 280 个社区应用（游戏、工具、红外遥控、Sub-GHz 和 NFC 工具），在 Apps 菜单里，以插件方式加载。
- **语言**：英文、简体中文、繁体中文、日文、韩文、西班牙文、葡萄牙文、德文和俄文（设置 → 语言），中日韩字形按 C0 屏幕单独绘制，清晰锐利。系统应用、插件应用、应用名称和分类文件夹都已翻译。
- **125 kHz RFID**，通过外接读卡器：USB 接 Chameleon Ultra（读取、模拟、写 T5577），或 RDM6300 等 UART 读卡器（读 EM4100）。见 [125 kHz RFID 读卡器](#125-khz-rfid-读卡器)。

## 硬件要求

- M5Stack Cardputer Zero（C0），使用原厂 Linux 系统。
- Sub-GHz 和 NFC 需要 **Cap CC1101** 模块（CC1101 + ST25R3916），或使用同款芯片的第三方 Cap（见 [Cap 设置](#cap-设置)）。没有这类模块时，Sub-GHz 和 NFC 显示"未连接模块"，其他功能照常可用。

### 引脚和实现方式

| 功能 | 硬件 | 实现方式 |
|---|---|---|
| Sub-GHz | Cap CC1101（CC1101 接 `/dev/spidev0.1`，GDO0 G15，射频开关 G14；其他 Cap 见 设置 → Cap 管脚） | 上游 CC1101 驱动，异步接收靠 GPIO 边沿捕获，异步发射靠实时脉冲线程 |
| NFC | Cap CC1101（ST25R3916 接 `/dev/spidev0.2`，IRQ G23） | 上游 ST25R3916 驱动 |
| 红外 | 内置红外（发射 G12，接收 G13） | LIRC（`/dev/lirc*`），备用 GPIO |
| iButton | 没有 Cap 时用 G22 上的 1-Wire（设置 → Cap 管脚） | GPIO，模拟用实时线程 |
| BadUSB、U2F、USB 串口、USB 遥控 | USB-C（设备模式） | configfs gadget `pocketrf`（HID、ACM） |
| 蓝牙（手机 App、蓝牙遥控、BLE 版 BadUSB） | 内置 BLE | 通过 D-Bus 调用 BlueZ（GATT 应用、广播、配对代理） |
| GPIO、UART 桥、I2C | Grove / GPIO 排针 | gpiochip、termios、i2c-dev |
| 125 kHz RFID | USB 接 Chameleon Ultra/Lite（Host 模式），或 TX 接 EXT 管脚的 UART 读卡器（设置 → Cap 管脚） | Chameleon USB 串口协议；UART 9600 波特率 EM4100 帧 |

### 125 kHz RFID 读卡器

C0 没有 125 kHz 线圈，所以 125 kHz RFID 应用要通过外接读卡器工作。没有读卡器时（没插 Chameleon，也没设置 UART 读卡器），应用只提示需要连接什么，不提供读取、模拟和写入。

- **Chameleon Ultra**，接在 USB 口上。C0 的 USB-C 口要切到 Host 模式。读取：EM4100（含 16/32 位变体）、HID Prox（H10301）、ioProx、Viking、PAC/Stanley 和 Jablotron。模拟：同样这些协议。写入 T5577 卡：需要 2.2 或更新的固件（写完会读回校验）。PocketRF 会把 Chameleon 切到读卡模式，模拟时占用第 8 个卡槽；PocketRF 释放 Chameleon 时，会恢复这个卡槽、当前卡槽和设备模式。Chameleon Lite 没有读卡功能，接 Lite 时只能模拟已保存的卡。
- **UART 读卡器**（RDM6300、Seeed Grove 125 kHz 读卡器、ID-12LA 等以 9600 波特率发送 `STX + 10 位十六进制 + 校验 + ETX` 的读卡器）：只能读 EM4100。把读卡器的 TX 接到 G7、G14、G15、G22、G23、G26 中任意一个（G15 是 Grove 的 RX 脚），再在 **设置 → Cap 管脚 → 125 kHz UART 读卡器 → 读卡器 TX 管脚** 里选这个管脚。也可以选 Cap 正在用的管脚：保存前会提示确认，接线由你自己负责。PocketRF 在这个管脚上只接收（根据管脚电平变化的时间戳实现软件串口），C0 从不驱动它。内部 I2C（G2/G3）和 SPI 管脚不能选：占用它们会让键盘或屏幕停止工作。这类模块很多是 5 V 的：TX 要加分压（例如 1 kΩ / 2 kΩ），因为 C0 只能接 3.3 V。

额外读取模式只保留 Read ASK（常规）；PSK、FDX-B（动物标签）和 RAW 读取需要线圈，不提供。带密码写入也不提供。

125 kHz 的应用包应用也都装上了（应用 → RFID、工具、GPIO）。EM4100 密钥生成器、FDX-B Maker、KyberWrite、T5577 MultiWriter 和 T5577 Raw Writer 通过上面的读卡器读写；写 T5577 需要 Chameleon Ultra，需要读回 T5577 的步骤会提示没有响应。DCF77 发射器、DCF77 时钟伪造、RFID 金属探测器和 MagSpoof 要驱动 F0 自带的线圈，在 C0 上打开时只会提示没有线圈。

### Cap 设置

第一次启动时，PocketRF 会问装的是哪种 Cap：官方 CC1101 Cap、第三方 Cap，还是没有 Cap。回答之前，Cap 接口上的任何管脚都不会上电或被驱动。之后可以在 **设置 → Cap 管脚** 里修改；设置保存在 `~/.pocketrf/int/cap.conf`，保存后 PocketRF 会自动重启生效。

第三方 Cap 必须使用同款芯片（Sub-GHz 用 CC1101，NFC 用 ST25R3916），且为 3.3 V 逻辑。可以设置：CC1101 片选（G7，或由 PocketRF 驱动的其他管脚）、GDO0、天线开关（无、官方接法，或两根管脚加每个频段的电平）、NFC 中断（NFC 片选固定为 G22）、可选的电源使能管脚及其有效电平、5 V 输出（默认关闭）以及 iButton 管脚。可选管脚为 G7（只能做 CC1101 片选）、G14、G15、G22、G23、G26；内部 I2C（G2/G3）、SPI 和红外管脚不能选。

为防止烧坏板卡，PocketRF 会：

- 拒绝同一管脚被用两次的配置；
- 驱动任何管脚之前，先分别开上拉和下拉读一次，若板卡把它固定在相反电平就不驱动；
- 上电后检查芯片 ID，芯片不应答的那一路射频直接关闭（都不应答就给 Cap 断电），CC1101 应答之前绝不发射；
- 如果上次检测过程中 PocketRF 中断了，下次启动时不给 Cap 上电；
- 禁止其他应用（GPIO、WiFi 类应用）使用 Cap 占用的管脚。

软件无法测量电压：给第三方板卡上电前，请自己确认接线和逻辑电平。新配置的首次检测结果会在重启后显示，也可以在 **状态** 里查看。

#### 为 Cardputer-Adv 设计的 Cap

很多第三方 Cap 上印的是 ESP32-S3 Cardputer-Adv 的管脚名。C0 的 EXT 排针排列相同，所以这类 Cap 能插上，但标签指的是另一组管脚。Cap 管脚表单里每个管脚都带 EXT 排针号（`G14/P12` = EXT 第 12 针上的 G14），按排针号对应：

| EXT 排针 | 1 | 3 | 5 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Cardputer-Adv 标签 | G3 | G4 | G6 | G40 | G8 | G14 | G9 | G39 | G13 | G5 | G15 |
| C0 管脚 | G26 | G23 | G22 | G11 (SCK) | G2 (SDA) | G10 (MOSI) | G3 (SCL) | G9 (MISO) | G14 | G7 | G15 |

第 2、4、6 针在两者上都是 5 V 输入、GND、5 V 输出。

常见的 **NRF24L01 + CC1101** Cap（标签：CC1101 CS G15、GDO0 G13；nRF24 CS G04、CE G03）有单独的选项 **设置 → Cap 管脚 → NRF24+CC1101 Cap**：CC1101 片选 G15、GDO0 G14、无天线开关、打开 5 V 输出，并把 nRF24 的片选 G23 一直拉高（**其它片选**），让 nRF24 不占用共享的 SPI 总线。PocketRF 本身不使用 nRF24。这块板子选“官方 CC1101 Cap”是不能用的：官方配置的 CC1101 片选在 G7。

使用官方 Cap 时，启动会打开 G26（电源）和 5 V 输出，并加载 NFC 的设备树覆盖层。退出后两者都保持不变：屏幕和 Cap 共用 SPI0 和 3.3 V 电源，断开会让屏幕反色或卡住。退出时会恢复 UART 引脚功能，并按板子的屏幕固件重新发送屏幕反色设置（和 Cap 初始化之后一样）。Cap 不支持热插拔，请关机后再更换。没有 Cap 时，Sub-GHz 和 NFC 显示正常的"未连接模块"界面。

## 安装

从 [Releases](https://github.com/doskey/PocketRF/releases) 页面下载 `pocketrf_<版本>_arm64.deb`，拷到 C0 上运行：

    sha256sum -c pocketrf_*_arm64.deb.sha256   # 可选：校验
    sudo apt install ./pocketrf_*_arm64.deb

装好后在 APPLaunch 里就能看到 PocketRF。它要用到 SPI、GPIO、LIRC、USB gadget 和 BlueZ，所以安装包会加一条 sudoers 规则，允许启动器（`gpio` 组成员）以 root 身份启动它。数据（相当于 Flipper 的 SD 卡）在启动用户的 `~/.pocketrf/sd`。

卸载：先退出 PocketRF（确保没有进程在运行），再运行 `sudo apt remove pocketrf`（包名全是小写；apt 区分大小写，写成 `PocketRF` 会提示找不到）。这会删除应用，但保留 `~/.pocketrf` 里的数据；要彻底清除可一并删掉该目录。

PocketRF 以前叫 FilpperApp、FlipperApp。安装 `pocketrf` 会替换旧包，首次启动时会把 `~/.flipper` 或 `~/.filpper` 移到 `~/.pocketrf`。环境变量现在统一为 `POCKETRF_*`（以前是 `FILPPER_*`/`FLIPPER_*`）。

## 按键

| 按键 | 菜单和应用中 | 文字、十六进制输入界面中 |
|---|---|---|
| F / X / Z / C（或 Fn + F/X/Z/C 方向键） | 上 / 下 / 左 / 右 | F/X/Z/C 输入字母；方向键移动光标（上 = 开头，下 = 末尾） |
| Enter | 确定 | 保存 |
| 空格 | 返回 | 输入空格（相当于 Flipper 键盘的 Shift+_） |
| Backspace | 返回 | 删除光标前的字符或选中的文字 |
| 字母、数字 | | 直接输入，同时点亮软键盘上对应的键；Shift / Caps Lock 切换大小写 |
| Shift + 方向键、Ctrl+A | | 选择文字，输入或 Backspace 会替换选中内容 |
| Esc | 提示"按住 Esc 5 秒退出" | 返回（取消） |
| 按住 Esc 5 秒 | 退出 PocketRF | 退出 PocketRF |
| Ctrl+Q | 退出 PocketRF | 退出 PocketRF |

设备上的"设置 → 帮助"里有同样的按键说明。

Sym 层的符号由键盘驱动以借用的键码发出（Sym+E 是 `KEY_SCROLLLOCK`），PocketRF 用和驱动控制台键位表相同的对照表把它们还原成字符，所以 Sym+E 输入 `_`。Flipper 键盘没有的字符（如 `-`、`.`）会被忽略，以保证名称对各应用有效。

![设置 → 帮助](docs/images/settings-help.png)

## 编译

在 x86_64 主机或 C0 上：

    git submodule update --init --recursive
    sudo apt install cmake ninja-build protobuf-compiler python3-pil libasound2-dev libdbus-1-dev
    cmake -B build -G Ninja && cmake --build build

打包（生成 `dist/pocketrf_<版本>_<架构>.deb`）：

    packaging/build_deb.sh                 # 本机架构
    ARCH=arm64 packaging/build_deb.sh      # 交叉编译，需要 gcc-aarch64-linux-gnu

交叉编译时 arm64 库来自 `CARDPUTER_SYSROOT=<BSP sysroot>` 或 `POCKETRF_DEPS_ROOT=<目录>`；都没设置时，`packaging/fetch_arm64_deps.sh` 会把 Ubuntu 24.04 的 arm64 开发包解到 `build-deps-arm64/`。

在 Apple Silicon Mac 上可以用 `packaging/mac/build_mac.py` 在临时 Debian arm64 虚拟机里运行 `build_deb.sh`、测试，并无界面启动一次装好的包，再用 `packaging/mac/install_mac.py` 通过 USB ADB 装到 C0 上，详见 [packaging/mac/README.md](packaging/mac/README.md)。

测试：`ctest --test-dir build` 会运行 furi 冒烟测试和蓝牙测试（`tests/ble/run.sh`：在私有 D-Bus 总线上用模拟的 BlueZ 扮演手机，通过串口服务做一次 RPC ping，然后切到蓝牙遥控应用并检查 HID 按键报告）。

## 应用包

Unleashed 的应用包（[all-the-plugins](https://github.com/xMasterX/all-the-plugins)，子模块 `packs/all-the-plugins`）不链接进 PocketRF 本体。每个应用单独编译成一个共享库：`apps/<分类>/<appid>.fap`（应用自己的插件为 `apps_data/<appid>/plugins/<名字>.fal`），安装在 `/usr/lib/pocketrf/fap`，启动时链接到 SD 卡目录，所以 Apps 菜单、文件管理和应用自己的文件路径都和 Flipper 上一样。

- `packs/apps.list` 列出要编译的应用：去掉了需要接在 Flipper GPIO 排针上的外设的应用（C0 没有这个排针）和 iButton。大多数 ESP32/ESP8266 WiFi 板应用未编译，但有两个通过进程内的「虚拟板」改用 C0 自带 WiFi 运行：**WiFi Scanner** 和 **ESP32 WiFi Marauder**（扫描和 Marauder 命令行；需要监听模式的命令——嗅探、deauth、信标/探测包伪造、PMKID 抓取——会被拒绝，因为 BCM43439 芯片做不到）。另有 6 个能编译但在 C0 上无法运行的应用也去掉了：Catacombs Of The Damned（诅咒地下墓穴）、Maze of doom（厄运迷宫）、Flipcraft、Furious Birds（愤怒的鸟）、Reaction test（反应测试）和 Super-chip。
- 只有能编译成 aarch64 Linux 代码、且用到的每个符号 PocketRF 都提供的应用才会打包（`scripts/stage_packs.py`）；直接操作 STM32 寄存器或定时器的应用会被去掉。打包和去掉的清单在 `/usr/share/doc/pocketrf/app-packs.txt`。
- 每个文件带有 Flipper 应用清单（名称、图标、API 版本）和 PocketRF ABI 标记。为其他固件 API 主版本、更新的次版本或其他 ABI 编译的插件会被拒绝加载并提示错误，而不是崩溃。Flipper Zero 的 `.fap` 文件（ARM Thumb 代码）不能在 C0 上运行，会提示这一点。
- 编译：CMake 目标 `pocketrf_packs`（`ninja -k 0 pocketrf_packs`），再运行 `scripts/stage_packs.py`；`packaging/build_deb.sh` 会自动做这两步（`PACKS=0` 跳过）。

## 工作原理

固件的 `furi` 运行时跑在单个 Linux 进程里的 FreeRTOS 上：所有任务共用一个内核线程，在用户态切换栈，和在单片机上一样（[细节和测量数据](tests/furi/freertos-speed.md)）。`targets/cp0/furi_hal` 是 `furi_hal` 的 Linux 实现（spidev、GPIO 字符设备、LIRC、USB gadget configfs、BlueZ D-Bus、termios、ALSA）。128x64 的界面放大 2.5 倍铺满 320x170 屏幕的宽度。

## 环境变量

| 变量 | 默认值 | 含义 |
|---|---|---|
| `POCKETRF_HOME` | `~/.pocketrf` | 数据根目录（`sd/` 相当于 Flipper 的 SD 卡） |
| `POCKETRF_SD` | `$POCKETRF_HOME/sd` | 用作 `/ext` 的目录 |
| `POCKETRF_DISPLAY` | 自动 | `fbdev`、`sdl` 或 `headless` |
| `POCKETRF_FBDEV` | `/dev/fb0` | 帧缓冲设备 |
| `POCKETRF_SCALE` | `fit` | `fit`：2.5 倍，320x160；`fill`：320x170，拉伸；`2`：2 倍，256x128，像素均匀 |
| `POCKETRF_DRM` | `POCKETRF_FBDEV` 对应的显卡 | fbdev 后端：通过 DRM 绘制，使 CC1101 读取 RSSI 时暂停刷新屏幕；`/dev/dri/cardN` 指定显卡，`0` 改为直接写帧缓冲 |
| `POCKETRF_CJK_FONT` | `/usr/share/pocketrf/fonts/pocketrf-cjk.bin` | 中日韩字形文件 |
| `POCKETRF_KEYBOARD` | 自动 | evdev 键盘设备 |
| `POCKETRF_SCRIPT` | | 按键/截图脚本（任何显示后端都可用） |
| `POCKETRF_LOG_LEVEL` | 已保存的设置 | 本次运行的日志级别：`trace`、`debug`、`info`、`warn`、`error` |
| `POCKETRF_REGION` | 未设置（不限制） | `EU`/`US`/`JP` 把 Sub-GHz 限制在该地区的频段规划内 |
| `POCKETRF_CAP_POWER` | `1` | `0` 不控制 Cap 电源 |
| `POCKETRF_CAP_PROFILE` | `int/cap.conf` | 本次运行改用 `official` 或 `none`（测试、恢复用） |
| `POCKETRF_NFC_OVERLAY` | `1` | `0` 不加载 `spi0-spidev2-gpio22-overlay` 覆盖层 |
| `POCKETRF_SPI_SUBGHZ` / `POCKETRF_SPI_NFC` | `/dev/spidev0.1` / `/dev/spidev0.2` | Cap 的 SPI 设备 |
| `POCKETRF_SPI_MAX_HZ` | | SPI 时钟上限 |
| `POCKETRF_GPIOCHIP` | 自动 | GPIO 字符设备 |
| `POCKETRF_IR_TX` / `POCKETRF_IR_RX` | 第一个 LIRC 设备 | LIRC 设备，或 `gpio` |
| `POCKETRF_USB_UDC` | 第一个 UDC | USB 设备控制器 |
| `POCKETRF_USB_CLI` | `0` | `1` 同时把 Flipper 命令行作为 USB 串口提供 |
| `POCKETRF_BT` | `1` | `0` 关闭蓝牙 |
| `POCKETRF_BT_ADAPTER` | `/org/bluez/hci0` | BlueZ 适配器 |
| `POCKETRF_NAME` | 主机名 | 设备名（BLE 名称、关于页面） |
| `POCKETRF_NO_RT` | 未设置 | `1` 关闭实时（SCHED_FIFO）线程 |
| `POCKETRF_AUDIO_DEVICE` | `default` | 扬声器使用的 ALSA 设备 |
| `POCKETRF_I2C_EXTERNAL` | 未设置（无） | 外部 I2C 总线，如 `/dev/i2c-1`。默认关闭：在 C0 上它是键盘、电量计和时钟共用的内部总线，扫描它的应用可能把总线弄卡 |
| `POCKETRF_UART_USART` | `/dev/serial0` | GPIO 串口 |
| `POCKETRF_CHAMELEON_TTY` | 自动（USB 6868:8686） | Chameleon 串口设备 |
| `POCKETRF_LF_UART` | 未设置（用 Cap 管脚里设定的管脚） | 改从这个串口设备读 125 kHz UART 读卡器（USB 串口转接器、测试） |

## 中文和其他非 ASCII 文字

Flipper 的字体只有 ASCII。它们画不了的 UTF-8 文字（文件名和中文界面）用 `fonts/pocketrf-cjk.bin` 显示，这个字形文件由 Fusion Pixel Font 转换而来（OFL-1.1，见 `fonts/README.md`）。一个中日韩字符占 8x8 个 Flipper 像素，和 Flipper 字体的行高相同，所以布局不变。在 128x64 画面里它是 8 px 字形；在屏幕上则用 10 px 字形放大两倍（20 个屏幕像素），按屏幕本身的分辨率绘制，而不是用较模糊的 2.5 倍缩放。`POCKETRF_SCALE=2` 时直接使用放大两倍的 8 px 字形。粗体（FontPrimary）文字会加粗一个屏幕像素。

日文、韩文和繁体中文使用各自的字形（`fonts/pocketrf-cjk-<ja|ko|zh_tw>.bin`，只包含和基础字体不同的字形），共用的汉字会按该语言读者习惯的写法显示。带重音的拉丁字母（西、葡、德文）和西里尔字母用 Flipper 风格的字体绘制（`platform/cp0_latin.c`）：有现成 u8g2 字体的直接使用，没有的就在 Flipper 字母上叠加重音符号，与周围的英文风格一致。

## 语言

"设置 → 语言"可以把整个界面切换为英文（默认）、简体中文、繁體中文、日本語、한국어、Español、Português、Deutsch 或 Русский；选择保存在 `~/.pocketrf/language`（`POCKETRF_LANG=en|zh-Hans|zh-Hant|ja|ko|es|pt|de|ru` 可以在单次运行时覆盖）。应用本身保留英文字符串：文字在绘制时翻译（补丁 0013 挂接了画布和 GUI 控件），所以文件名、按键和程序逻辑都不受影响，文件名和输入的文字永远不会被翻译。

翻译在 `i18n/<语言>.po` 里（`zh_Hans`、`zh_Hant`、`ja`、`ko`、`es`、`pt`、`de`、`ru`；gettext 格式，由 `scripts/i18n_gen.py` 编译进程序，它还会检查每个字符都能显示）。`i18n/zh_Hans.po` 是基准目录，其他语言按它的条目翻译：

- `msgctxt "<应用 id>"` 让一个条目只用于该应用的界面。
- 标记为 `c-format` 的条目匹配已填入数值的绘制文字（`Keys found: %d/%d`）；译文里可以用 `%1$s` 调整顺序。
- 没有单独条目的多行文字会逐行翻译，每个条目的每一行也都算作一个条目。
- 一个中日韩字符宽 8 个 Flipper 像素，拉丁文字沿用 Flipper 字体：请按 128x64 的布局检查宽度，按钮文字尽量和英文一样短。`POCKETRF_I18N_MISSES=<文件>` 会记录没有翻译的绘制文字，以及超出屏幕边缘的文字。

应用源码改动后，运行 `scripts/i18n_extract.py build/generated/apps.cmake build/pocketrf.pot --extra build/generated/applications.c --extra targets/cp0/apps --extra platform --po i18n/zh_Hans.po` 把新字符串加入翻译目录（附带文件和行号作为上下文），已有译文保持不变。NFC"支持的卡片"插件里的卡片解析器（外国交通卡）保留英文。

应用包里的应用、它们在 Apps 菜单里的名称和分类文件夹在 `i18n/packs/<语言>.po` 里翻译，不使用 `msgctxt`（所有插件共用一个目录）；`i18n/<语言>.po` 已经翻译的条目优先。游戏名、品牌名和协议名保留英文。

## 现状和限制

所有固件应用都能编译运行，包括固件自带、在 Apps 菜单里的应用（蓝牙遥控、USB 遥控、贪吃蛇）。已在装了 Cap CC1101 的 C0 上实测：Sub-GHz 收发（与 Z0 互测）、NFC 读卡、MIFARE Classic 和 ISO15693 模拟、扬声器、键盘和中文界面。其他功能（红外、iButton、USB、蓝牙、GPIO）按 C0 引脚编写，在 PC 上测过（蓝牙用模拟的 BlueZ），欢迎反馈实机结果。主要限制：

- NFC：所有支持的协议都能读卡。模拟时由芯片自己应答防冲突，所以卡片 UID 总能模拟。MIFARE Classic 模拟能通过 Flipper 读卡（1K 卡 16/16 个扇区）。它的加密应答带自定义校验位，芯片在卡模式下无法组帧，所以和 Flipper 一样改用芯片的透明模式发送：芯片不选中时，以 fc/8 从 SPI0 输出 ISO14443A 波形。芯片只在 SCLK 为高电平时调制，所以发送波形期间通过 `/dev/gpiomem` 把 SCLK 保持为高；没有它的访问权限时，大约九分之一的应答会在读卡器端失败。ISO15693（及 SLIX）模拟也能用：Flipper 能读出 UID、系统信息和所有数据块。
- Sub-GHz：发射时序由 Linux 实时线程产生，抖动在几十微秒级，常见 OOK/2-FSK 遥控没问题。
- 滚动码密钥库：Unleashed 自带的厂商密钥库（`subghz/assets/keeloq_mfcodes`、`nice_flor_s`、`alutech_at_4n` 等）是用 Flipper 安全芯片的密钥加密的，C0 上无法解密，所以 KeeLoq 等滚动码遥控不显示厂商名，也不能用解出的密钥发送。明文的用户密钥库（`subghz/assets/keeloq_mfcodes_user`，Flipper 格式，`Encryption: 0`）可以正常读取。
- iButton：Dallas 钥匙模拟以 1 ms 轮询响应复位，可能不稳定；读取和 Cyfral/Metakom 效果更好。
- iButton 使用 设置 → Cap 管脚 里设定的管脚：没有 Cap 时为 G22（EXT 第 5 脚）。官方 Cap 用 G22 做 NFC 片选，所以装官方 Cap 时 iButton 关闭。
- 125 kHz RFID 需要外接读卡器（见 [125 kHz RFID 读卡器](#125-khz-rfid-读卡器)）；已有用户在真实 C0 上用 USB 连接的 Chameleon Ultra 读出 EM4100 卡（[issue #33](https://github.com/doskey/PocketRF/issues/33)）；UART 读卡器驱动目前只用模拟信号测过。
- USB 串口无法获取主机的波特率和 DTR（ACM gadget 的限制）。
- 蓝牙：和 Flipper 上一样，蓝牙设置在离开蓝牙设置界面时生效。配对信息由 BlueZ 保存，不在 Flipper 的密钥文件里；没有射频测试模式。

## 参与贡献

欢迎提交 Issue 和 Pull Request，见 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 许可证

PocketRF 是自由软件，以 GNU 通用公共许可证第 3 版（[LICENSE](LICENSE)）发布，与它所基于的 Flipper Zero 固件相同。第三方组件及其许可证（FreeRTOS 移植层和 `printf` 为 MIT，中日韩字形为 SIL Open Font License 1.1）见 [NOTICE](NOTICE)。

## 作者

PocketRF 由 **doskey** 制作（[doskey.net](https://doskey.net)）。其中的应用出自 Flipper Devices Inc. 和 Flipper Zero 固件的贡献者。
