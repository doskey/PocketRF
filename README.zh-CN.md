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
  <a href="README.md">English</a> · 简体中文
</p>

<p align="center">
  <a href="LICENSE"><img alt="license: GPLv3" src="https://img.shields.io/badge/license-GPLv3-blue"></a>
  <img alt="platform: Cardputer Zero (arm64)" src="https://img.shields.io/badge/platform-Cardputer%20Zero%20%28arm64%29-orange">
  <a href="https://github.com/doskey/PocketRF/releases"><img alt="release" src="https://img.shields.io/github/v/release/doskey/PocketRF"></a>
  <a href="https://github.com/doskey/PocketRF/stargazers"><img alt="stars" src="https://img.shields.io/github/stars/doskey/PocketRF"></a>
  <img alt="language: English | 简体中文" src="https://img.shields.io/badge/UI-English%20%7C%20%E7%AE%80%E4%BD%93%E4%B8%AD%E6%96%87-lightgrey">
</p>

<p align="center">
  <img src="docs/images/main-menu-zh.png" alt="C0 上的 PocketRF 中文主菜单" width="720">
  <br>
  <img src="docs/images/menus-en.png" alt="PocketRF 英文菜单" width="720">
</p>

## 简介

PocketRF 把 Flipper Zero 固件里的应用移植到 M5Stack Cardputer Zero（C0，树莓派 CM0，aarch64 Linux）上：Sub-GHz、NFC、红外、iButton、Bad USB、U2F、GPIO、蓝牙遥控、JavaScript 等，界面可选英文或简体中文。从 0.2.0 起基于 [Unleashed 固件](https://github.com/DarkFlippers/unleashed-firmware)（`unlshd-097`，git 子模块；之前的版本基于官方固件），加上少量补丁和一层 Linux 硬件适配，并以插件形式附带 [all-the-plugins](https://github.com/xMasterX/all-the-plugins) 的社区应用（见[应用包](#应用包)）。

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
- **语言**：英文和简体中文（设置 → 语言），中文字形按 C0 屏幕单独绘制，清晰锐利。系统应用、插件应用、应用名称和分类文件夹都有中文。
- 125 kHz RFID 没有移植（C0 没有这个硬件）。

## 硬件要求

- M5Stack Cardputer Zero（C0），使用原厂 Linux 系统。
- Sub-GHz 和 NFC 需要 **Cap CC1101** 模块（CC1101 + ST25R3916）。没有这个模块时，Sub-GHz 和 NFC 显示"未连接模块"，其他功能照常可用。
- Cap 不支持热插拔，请关机后再更换。

引脚和各功能的实现方式见[英文 README](README.md#pins-and-backends)。

## 安装

从 [Releases](https://github.com/doskey/PocketRF/releases) 页面下载 `pocketrf_<版本>_arm64.deb`，拷到 C0 上运行：

    sha256sum -c pocketrf_*_arm64.deb.sha256   # 可选：校验
    sudo apt install ./pocketrf_*_arm64.deb

装好后在 APPLaunch 里就能看到 PocketRF。它要用到 SPI、GPIO、LIRC、USB gadget 和 BlueZ，所以安装包会加一条 sudoers 规则，允许启动器（`gpio` 组成员）以 root 身份启动它。数据（相当于 Flipper 的 SD 卡）在启动用户的 `~/.pocketrf/sd`。

卸载：先退出 PocketRF（确保没有进程在运行），再运行 `sudo apt remove pocketrf`（包名全是小写；apt 区分大小写，写成 `PocketRF` 会提示找不到）。这会删除应用，但保留 `~/.pocketrf` 里的数据；要彻底清除可一并删掉该目录。

PocketRF 以前叫 FilpperApp、FlipperApp。安装 `pocketrf` 会替换旧包，首次启动时会把 `~/.flipper` 或 `~/.filpper` 移到 `~/.pocketrf`。

## 按键

| 按键 | 菜单和应用中 | 文字、十六进制输入界面中 |
|---|---|---|
| F / X / Z / C（或 Fn + F/X/Z/C 方向键） | 上 / 下 / 左 / 右 | F/X/Z/C 输入字母；方向键移动光标（上 = 开头，下 = 末尾） |
| Enter | 确定 | 保存 |
| 空格 | 返回 | 输入空格 |
| Backspace | 返回 | 删除光标前的字符或选中的文字 |
| 字母、数字 | | 直接输入，同时点亮软键盘上对应的键；Shift / Caps Lock 切换大小写 |
| Shift + 方向键、Ctrl+A | | 选择文字，输入或 Backspace 会替换选中内容 |
| Esc | 提示"按住 Esc 5 秒退出" | 返回（取消） |
| 按住 Esc 5 秒 | 退出 PocketRF | 退出 PocketRF |
| Ctrl+Q | 退出 PocketRF | 退出 PocketRF |

设备上的"设置 → 帮助"里有同样的按键说明。Sym+E 输入下划线 `_`；Flipper 键盘没有的字符（如 `-`、`.`）会被忽略，以保证文件名对各应用有效。

## 编译

在 x86_64 主机或 C0 上：

    git submodule update --init --recursive
    sudo apt install cmake ninja-build protobuf-compiler python3-pil libasound2-dev libdbus-1-dev
    cmake -B build -G Ninja && cmake --build build

打包（生成 `dist/pocketrf_<版本>_<架构>.deb`）：

    packaging/build_deb.sh                 # 本机架构
    ARCH=arm64 packaging/build_deb.sh      # 交叉编译，需要 gcc-aarch64-linux-gnu

交叉编译时 arm64 库来自 `CARDPUTER_SYSROOT=<BSP sysroot>` 或 `POCKETRF_DEPS_ROOT=<目录>`；都没设置时，`packaging/fetch_arm64_deps.sh` 会把 Ubuntu 24.04 的 arm64 开发包解到 `build-deps-arm64/`。

在 Apple Silicon Mac 上可以用 `packaging/mac/build_mac.py` 在临时 Debian arm64 虚拟机里编译、测试并打包，再用 `packaging/mac/install_mac.py` 通过 USB ADB 装到 C0 上，详见 [packaging/mac/README.md](packaging/mac/README.md)。

测试：`ctest --test-dir build`。

## 应用包

Unleashed 的应用包（[all-the-plugins](https://github.com/xMasterX/all-the-plugins)，子模块 `packs/all-the-plugins`）不链接进 PocketRF 本体。每个应用单独编译成一个共享库：`apps/<分类>/<appid>.fap`（应用自己的插件为 `apps_data/<appid>/plugins/<名字>.fal`），安装在 `/usr/lib/pocketrf/fap`，启动时链接到 SD 卡目录，所以 Apps 菜单、文件管理和应用自己的文件路径都和 Flipper 上一样。

- `packs/apps.list` 列出要编译的应用：去掉了需要接在 Flipper GPIO 排针上的外设的应用（C0 没有这个排针）、125 kHz RFID 和 iButton。大多数 ESP32/ESP8266 WiFi 板应用未编译，但有两个通过进程内的「虚拟板」改用 C0 自带 WiFi 运行：**WiFi Scanner** 和 **ESP32 WiFi Marauder**（扫描和 Marauder 命令行；需要监听模式的命令——嗅探、deauth、信标/探测包伪造、PMKID 抓取——会被拒绝，因为 BCM43439 芯片做不到）。另有 6 个能编译但在 C0 上无法运行的应用也去掉了：Catacombs Of The Damned（诅咒地下墓穴）、Maze of doom（厄运迷宫）、Flipcraft、Furious Birds（愤怒的鸟）、Reaction test（反应测试）和 Super-chip。
- 只有能编译成 aarch64 Linux 代码、且用到的每个符号 PocketRF 都提供的应用才会打包（`scripts/stage_packs.py`）；直接操作 STM32 寄存器或定时器的应用会被去掉。打包和去掉的清单在 `/usr/share/doc/pocketrf/app-packs.txt`。
- 每个文件带有 Flipper 应用清单（名称、图标、API 版本）和 PocketRF ABI 标记。为其他固件 API 主版本、更新的次版本或其他 ABI 编译的插件会被拒绝加载并提示错误，而不是崩溃。Flipper Zero 的 `.fap` 文件（ARM Thumb 代码）不能在 C0 上运行，会提示这一点。
- 编译：CMake 目标 `pocketrf_packs`（`ninja -k 0 pocketrf_packs`），再运行 `scripts/stage_packs.py`；`packaging/build_deb.sh` 会自动做这两步（`PACKS=0` 跳过）。

## 工作原理

固件的 `furi` 运行时跑在单个 Linux 进程里的 FreeRTOS 上：所有任务共用一个内核线程，在用户态切换栈，和在单片机上一样（[细节和测量数据](tests/furi/freertos-speed.md)）。`targets/cp0/furi_hal` 是 `furi_hal` 的 Linux 实现（spidev、GPIO 字符设备、LIRC、USB gadget configfs、BlueZ D-Bus、termios、ALSA）。128x64 的界面放大 2.5 倍铺满 320x170 屏幕。环境变量、中文字形和翻译流程见[英文 README](README.md)。

## 现状和限制

除 125 kHz RFID 外，所有固件应用都能编译运行。已在装了 Cap CC1101 的 C0 上实测：Sub-GHz 收发（与 Z0 互测）、NFC 读卡、MIFARE Classic 和 ISO15693 模拟、扬声器、键盘和中文界面。其他功能（红外、iButton、USB、蓝牙、GPIO）按 C0 引脚编写，在 PC 上用模拟环境测过，欢迎反馈实机结果。主要限制：

- Sub-GHz：发射时序由 Linux 实时线程产生，抖动在几十微秒级，常见 OOK/2-FSK 遥控没问题。
- 滚动码密钥库：Unleashed 自带的厂商密钥库（`subghz/assets/keeloq_mfcodes`、`nice_flor_s`、`alutech_at_4n` 等）是用 Flipper 安全芯片的密钥加密的，C0 上无法解密，所以 KeeLoq 等滚动码遥控不显示厂商名，也不能用解出的密钥发送。明文的用户密钥库（`subghz/assets/keeloq_mfcodes_user`，Flipper 格式，`Encryption: 0`）可以正常读取。
- iButton 使用 G22，而 Cap CC1101 用 G22 做 NFC 片选，所以装着这个 Cap 时 iButton 不可用。Dallas 钥匙模拟可能不稳定。
- USB 串口无法获取主机的波特率和 DTR。
- 蓝牙配对信息由 BlueZ 保存；没有射频测试模式。

## 参与贡献

欢迎提交 Issue 和 Pull Request，见 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 许可证

PocketRF 是自由软件，以 GNU 通用公共许可证第 3 版（[LICENSE](LICENSE)）发布，与它所基于的 Flipper Zero 固件相同。第三方组件及其许可证（FreeRTOS 移植层和 `printf` 为 MIT，中日韩字形为 SIL Open Font License 1.1）见 [NOTICE](NOTICE)。

## 作者

PocketRF 由 **doskey** 制作（[doskey.net](https://doskey.net)）。其中的应用出自 Flipper Devices Inc. 和 Flipper Zero 固件的贡献者。
