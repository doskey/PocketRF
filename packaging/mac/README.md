# 在 Apple Silicon Mac 上构建和安装 PocketRF

`build_mac.py` 在一台用完即弃的 Debian 12 arm64 虚拟机里调用 `packaging/build_deb.sh`，编译、跑测试、试装并无界面启动一次，最后把 arm64 的 deb 放进 `dist/`。整个过程不连接 C0，也不改动工作区和 `upstream` 子模块。`install_mac.py` 再通过 USB ADB 把包装到 C0 上。

## 准备

在原生 arm64 终端里运行，需要 Git、Python 3.9 以上和 QEMU，以及 macOS 自带的 ssh、curl、tar、hdiutil。建议预留 4 GiB 内存和 10 GB 磁盘。

    xcode-select --install          # 没有 Git 时
    brew install qemu               # 必需
    brew install android-platform-tools   # 安装到 C0 时需要 adb

## 构建

在仓库任意目录运行均可：

    git submodule update --init --recursive
    python3 packaging/mac/build_mac.py

脚本会导出当前工作区的文件（已跟踪的和新建但未被忽略的，包括未提交的修改），`upstream` 及其嵌套子模块则取仓库固定的提交，而不是本地检出的状态。导出的源码在虚拟机里依次执行：

1. 安装编译依赖，运行 `packaging/build_deb.sh`（Release，`POCKETRF_DEBUG=OFF`）。
2. 编译其余目标并运行 `ctest`（Furi 测试和 BLE 端到端测试）。
3. 用 apt 安装这个 deb，确认 `dpkg --verify` 通过。
4. 用 `POCKETRF_DISPLAY=headless` 启动已安装的程序，进入菜单，截图后退出。

产物在 `dist/`：

- `pocketrf_<版本>_arm64.deb`
- `.sha256` 校验文件
- `.txt` 构建清单（Debian 镜像和源码校验值、编译器、依赖库、测试结果）
- `.menu.png` 虚拟机里的菜单截图

版本号和 `build_deb.sh` 的规则相同：`0.1.0+git<提交时间>.<提交>`。工作区有未提交的修改时，末尾会再加上 `.dirty<构建时间>`，这样每次重新构建都会得到更高的版本号。

Debian 镜像缓存在 `build-c0-cache/`（已被忽略）。首次构建会下载约 400 MB，之后每次都会先核对 SHA-512。虚拟机每次构建仍需联网安装依赖。`POCKETRF_ROOT` 可以指定另一份检出。

## 安装到 C0

用 USB 连接 C0 并开启 ADB，先预检查再安装：

    python3 packaging/mac/install_mac.py --dry-run
    python3 packaging/mac/install_mac.py

默认选 `dist/` 里最新的包，也可以在末尾指定 deb 路径。预检查会把包上传到 C0 的 `/tmp`，然后核对以下内容：设备型号和架构、SHA-256、包名和版本、控制文件，以及 apt 的安装计划。安装计划只允许安装 pocketrf，以及替换旧的 filpperapp/flipperapp 包。检查结束后会删除临时文件。

正式安装前，先在 C0 上按 Ctrl+Q 退出正在运行的应用。安装后会核对 dpkg 状态、版本、主程序校验值和启动器入口。版本相同时只做校验，不重装；版本更低时拒绝安装。

其他选项：

- 多台设备用 `-s <序列号>` 指定。
- `--yes` 跳过确认。
- 找不到 adb 时用 `--adb` 或环境变量 `ADB` 指定。

C0 的 ADB shell 需要本身就是 root，脚本不会提权。

虚拟机里的测试不涉及真实屏幕、键盘、NFC 和 Sub-GHz，装到 C0 后仍需上机验证。
