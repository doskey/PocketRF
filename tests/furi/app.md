# Linux 原生 Furi 完整程序实测

在 `codex/linux-furi-prototype` 的 `adf2ef4` 上，`filpper` 已能用 Linux 原生 Furi 启动桌面、打开和退出应用、保存设置。默认构建和安装包仍用 FreeRTOS。项目中 C0 指 Cardputer Zero，F0 指 Flipper Zero。

## 运行方法

按[项目说明](../../README.md#build)安装依赖，在 Linux 上使用干净的仓库副本。配置时会把仓库补丁应用到固件子模块工作区。

```sh
cmake --preset linux-app
cmake --build --preset linux-app
ctest --preset linux-app
```

输出为 `build-linux-app/filpper` 和同目录的 `resources`。日常开发可以只运行 `ctest --preset linux-app -L app`，核心测试另有 `linux-furi` 预设。桌面测试使用临时存储，蓝牙测试使用私有 D-Bus 和模拟的 BlueZ。在有图形界面的 Linux 主机上，先安装 `libsdl2-dev`，重新配置并构建，再交互运行。

```sh
FILPPER_DISPLAY=sdl FILPPER_HOME="$(mktemp -d)" ./build-linux-app/filpper
```

## 运行记录

环境为 Apple Silicon 上的 QEMU/HVF，4 个虚拟 CPU，Debian 12 arm64，GCC 12.2，glibc 2.36。测试采用无显示器模式，使用 F0 的 GUI、应用加载器、输入和存储服务。应用清单生成器报告 45 个应用与服务条目、62 个插件。启动日志中有 11 个服务，显示 `Furi runtime: Linux`。原生程序的符号表中有 `linux_loop_notify`，没有 `vTaskStartScheduler` 或 `setitimer`。对照程序有 `vTaskStartScheduler`。

| 桌面 | 主菜单 | 首次打开显示设置 | 新进程重新打开 |
|---|---|---|---|
| ![桌面](results/app-arm64/desktop.png) | ![主菜单](results/app-arm64/menu.png) | ![对比度为 0](results/app-arm64/before.png) | ![对比度为 −1](results/app-arm64/restored.png) |

截图直接来自程序的 128 × 64 帧缓冲。脚本把对比度从 0 调至 −1，退出该应用并重新打开，再结束整个进程并重新启动。三次打开都检查了加载器的返回码。修改后、重新打开和重启后的设置画面逐像素一致。桌面动画因每次随机选择而不同。

| 验证范围 | 结果 |
|---|---|
| Linux 完整构建，含两种后端的核心测试、桌面和蓝牙模拟 | 10 项连续通过 3 轮 |
| 同分支默认 FreeRTOS 完整构建 | 5 项通过 |
| 官方 Furi 套件 | 两端每轮 9 个用例，712 条断言，0 失败 |
| Linux 核心的 5 项测试 | TSan 和 ASan + UBSan 各通过 5 轮 |
| Linux 主程序的桌面与蓝牙模拟 | TSan 各通过 5 轮，ASan 各通过 1 轮 |

蓝牙模拟验证了 RPC ping 响应和两个 HID 报告。检查器覆盖的是主程序，模拟对端使用普通构建。没有逐个运行清单中的全部应用和插件。

### SDL 窗口

另外构建了带 SDL2 的原生版，在 Xvfb 虚拟显示器上运行两次。两次均通过 X11 键盘事件进入设置、更改对比度、返回桌面并用 Ctrl+Q 退出。没有使用内置按键脚本。下图直接取自 640 × 340 的 SDL 窗口。启用 SDL2 的构建也通过了 10 项回归测试。

| 桌面 | 显示设置 |
|---|---|
| ![桌面动画](results/app-arm64/window.png) | ![修改后的显示设置](results/app-arm64/window-changed.png) |

## 桌面 CPU 开销

同一份应用源码分别链接 FreeRTOS 和 Linux Furi。每端先启动一次以初始化临时 SD 目录，然后交替先后顺序，跑 6 对独立进程。脚本等待 3 秒、抓取桌面画面并退出。统计包含启动和退出，蓝牙关闭。CPU 时间为进程所有线程的用户态和内核态时间之和。

| 指标，各轮中位数 | FreeRTOS | Linux 原生 |
|---|---:|---:|
| 实际耗时 | 3,009.55 ms | 3,008.99 ms |
| CPU 时间 | 226.16 ms | 78.91 ms |
| 上下文切换 | 15,499 | 6,028.5 |

原生端 CPU 时间减少约 65%。应用仍有输入、显示和 HAL 轮询。原生端各轮上下文切换从 5,893 到 15,498 次，波动较大。此测试没有测量交互延迟、功耗或外设响应。[逐轮数据](results/app-arm64/idle.csv)

```sh
cmake -G Ninja -B build-freertos -DFILPPER_APP_LINUX_FURI=OFF
cmake --build build-freertos
python3 -B tests/desktop_idle.py build-freertos build-linux-app
```

## 实现与限制

- `FILPPER_APP_LINUX_FURI=ON` 为主程序、HAL、蓝牙和支持库选择同一个原生后端。服务运行在 pthread 上。退出回调可以自行释放线程，也可以通知加载器，等待回调结束后由加载器回收。
- 线程检查发现了界面、输入、回调注销和服务初始化中的并发问题。补丁 0010 至 0013 还修正了 F0 电池图标、动画帧、压缩图片拷贝及蓝牙与 RPC 的共享数据访问。这些补丁应用于原型分支的两种构建。
- 优先级仅作为元数据保留。内核锁只协调使用同一把锁的代码，挂起只支持线程自行挂起。线程列表不提供 MCU 中断占用或栈使用峰值，单线程堆用量也无法精确统计。
- 测试没有连接 C0 或 F0。虚拟机没有真实屏幕、键盘、蓝牙、USB 和无线外设。外设初始化日志可能报告设备不可用。本次结果不能验证硬件时序、真实连接以及长时间使用稳定性。
