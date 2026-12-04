# 在 Apple Silicon Mac 上构建 C0 Linux 主程序

入口是同目录的 build_mac.py。脚本会启动临时 Debian ARM64 虚拟机，编译、测试并试装 Debian 包，然后关闭虚拟机。它不连接 C0，也不会改写原工程的固件子模块。

## Mac 依赖与命令

在原生 arm64 终端中运行。需要 Git、Python 3.9 以上、QEMU，以及 macOS 自带的 SSH、curl、tar 和 hdiutil。建议预留 4 GiB 内存和 10 GB 磁盘空间。每次构建需联网访问 Debian。这个脚本只支持 Apple Silicon。

缺少 Git 时运行 xcode-select --install。装有 Homebrew 时可以运行 brew install qemu python。已有 Python 3 的机器只需安装缺少的 QEMU。

在原型分支的工程根目录运行以下命令。第一条用于新检出的仓库。已有子模块且准备保留本地修改时，可直接运行第二条。

    git submodule update --init --recursive
    python3 packaging/c0_native/build_mac.py

脚本读取主工程当前工作区里的源码，从 Git 导出固定版本的 F0 固件和嵌套子模块。忽略 upstream 内的本地修改，在临时副本里先应用工程补丁，再应用受限配置。固件版本不匹配、缺文件、构建失败、清单变化或校验失败时，脚本会报错。

镜像取自 Debian 的 Bookworm genericcloud arm64，核对 HTTPS 下载的 SHA512SUMS。缓存位于 build-c0-cache。虚拟机使用临时磁盘、密钥和仅监听本机的 SSH 端口。用完后可自行删除镜像缓存。再次构建仍需联网。由于软件包版本和时间戳会变化，两次构建的文件校验值可能不同。

## 虚拟机依赖

脚本在虚拟机内安装以下软件包，并从固定子模块构建 heatshrink。Mac 不需要交叉编译器、Docker、CMake 或 Python 第三方模块。

    build-essential binutils git cmake ninja-build pkg-config dpkg-dev
    protobuf-compiler python3-protobuf python3-pil python3-colorlog
    libasound2-dev libdbus-1-dev libdrm-dev libbsd-dev dbus-daemon

## 应用范围

- 主程序、事件循环、加载器、桌面、设置和菜单使用 Linux 原生 Furi。构建期间也编译 FreeRTOS 对照测试，安装包中没有 FreeRTOS 调度器。
- 菜单使用 F0 上游 NFC、Sub-GHz、Infrared、GPIO、U2F 和普通应用。43 个条目包含服务与启动钩子，并非 43 个独立应用。28 个插件静态链接，包含 Ultralight NDEF 解析器和普通 JavaScript 模块。
- NFC 提供公开标签读取、信息查看、保存，以及在 Add Manually 中生成 NTAG213、NTAG215、NTAG216。生成后选 More → Emulate，可以临时展示生成的标签。没有任意 UID 编辑、已保存卡片模拟、受保护扇区访问、密钥攻击或读卡器凭证采集。
- Sub-GHz 保留 Read、Frequency Analyzer、Radio Settings 和区域信息。解码器限于 Princeton、Intertechno V3 和 Honeywell WDB。没有发射、保存或重放 RAW 信号。先前的短脉冲测试文件没有协议数据，用频率分析器观察即可。
- 不包含 BadUSB、iButton、对应的自动注入模块，以及需要受限协议的插件。JavaScript 的原生 FFI 符号表为空。没有使用之前自写的联测页面。

## 输出与安装

dist 里每个新包的名称为 filpperapp_0.1.0+linux.<UTC 时间>.<提交>.c0_arm64.deb，另有同名的 .sha256 校验文件、.txt 应用清单与测试结果，以及 .menu.png 虚拟机菜单截图。脚本末尾打印新包的确切路径。

### 从 Mac 经 USB 安装

用 USB 接上 C0，开启 ADB。在 Mac 工程根目录先预检查，再安装。

    python3 packaging/c0_native/install_mac.py --dry-run
    python3 packaging/c0_native/install_mac.py

脚本按文件名中的构建时间挑选最新原生包，也可以在命令末尾指定 deb 路径。保留原文件名和同目录下的 .deb.sha256 文件，只安装自己构建或来自可信来源的包。校验值可以检测传输损坏，不能证明发布者身份。

预检查会将包临时上传到 C0 的 /tmp，核对设备型号、架构、SHA-256、包内构建清单和安装依赖，结束时清理临时目录。正式安装前，先在现有应用里按 Ctrl+Q 退出。检查目标版本，输入 y 确认。安装期间保持 USB 连接。脚本只安装这一个包，不联网补依赖，也不强制停止应用。安装后会检查 dpkg 状态、版本、主程序校验值和启动入口。同版本只校验，拒绝降级。

多台 C0 使用 -s 指定序列号。--yes 可跳过交互确认。Mac 需有 Android SDK Platform-Tools，找不到 adb 时可用 --adb 指定可执行文件或设置环境变量 ADB。C0 的 ADB shell 需要已有 root 权限，脚本不会修改设备权限。

### 在设备上手动安装

先退出 C0 上的旧应用。将新包复制到 C0，命名为 /tmp/filpper-native.deb，核对 SHA-256 后在 C0 执行以下命令。

    sudo apt install /tmp/filpper-native.deb

包名 filpperapp 与旧 FreeRTOS 包相同，安装会替换旧版及其资源。入口是 FilpperApp Linux，使用原工程相同的启动器 sudo 规则，允许 gpio 组无参数运行该程序。新数据目录是 ~/.filpper-native。旧的 ~/.filpper 和专用联测包的 ~/.filpper-linux 保持独立。单独安装的 C0 Linux 联测包不会被这个包移除。

试装和回归都在虚拟机完成。安装在 C0 后仍需验证真实屏幕、键盘、NFC 与 Sub-GHz。
