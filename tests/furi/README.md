# Linux 原生 Furi 原型与 FreeRTOS 基线

2026-12-04 在同一台 arm64 Linux 虚拟机上，两种实现都通过了官方 Furi 套件。本文保留首版原型的数据。后续原生队列的性能、CPU 开销和复现方法见[队列优化实测](queue.md)。

项目中 C0 指 Cardputer Zero，F0 指 Flipper Zero。默认构建和安装包继续使用 FreeRTOS。原型分支上的 `linux-app` 预设已经把原生 Furi 接到完整程序，见[运行记录、截图和命令](app.md)。

## 日常开发

主分支的注释标签 `v0.1.0-freertos` 指向 `c11a82b`，包含硬件移植和官方测试。Linux 原生 Furi 的开发分支是 `codex/linux-furi-prototype`。

在 Linux 上从仓库根目录运行。需要 Git、GCC/G++、CMake 3.20 以上、Ninja、Python 3 和支持 `pthread_cond_clockwait`、`mallinfo2` 的 glibc。核心测试无需外设、root 权限、蓝牙服务或应用资源。与项目的常规构建一样，CMake 会在本地子模块工作区应用仓库补丁。建议使用干净副本。

```sh
git submodule update --init --recursive
cmake --preset linux-furi
cmake --build --preset linux-furi
ctest --preset linux-furi
```

这个预设只选中原生端的官方套件、smoke、附加检查、队列并发和线程生命周期测试。输出目录为 `build-linux-furi`。修改代码后重跑最后两条命令即可。

## 复现双后端对照

```sh
git submodule update --init --recursive
cmake -G Ninja -B build-furi -DFILPPER_FURI_ONLY=ON -DFILPPER_TEST_LINUX_FURI=ON
cmake --build build-furi
ctest --test-dir build-furi --output-on-failure
python3 tests/furi/compare.py build-furi --rounds 20 > build-furi/pairs.csv
```

在新的构建目录里省略 `FILPPER_TEST_LINUX_FURI=ON` 可以只测试 FreeRTOS。保留两个选项时，CTest 应列出 8 项。对照脚本每轮变换执行顺序，逐个启动独立进程，遇到超时、失败或断言数量变化就退出。CSV 写入标准输出，进度和中位数写入标准错误。

## 同一套测试如何接入

- `furi_official` 直接编译固件 1.5.1 的 MinUnit Furi 套件。9 个用例涵盖框架自检、服务注册、发布订阅、内存、事件循环、自取消订阅、标准输入输出、线程 errno 和同步原语。测试中的队列、流、标志位和信号量由各自后端提供。
- `furi_smoke` 保留项目原有的线程、队列、锁和延时检查。
- `furi_contracts` 增加递归锁、等待全部标志、超时、复用线程、回调顺序、释放计时器和队列往返检查。附加检查不计入官方 712 条断言。

先在 `3174a57` 上接入官方测试，得到基线提交 `e07a8b1`。FreeRTOS 的官方套件和 smoke 连续通过 10 轮。随后检查工具发现两处问题，正式对照使用了两端相同的修正，见 `d3eb578`。

1. 固件 stdio 测试需要线程自己的输入输出回调。测试使用固件包装函数，并在 `ungetc` 中提供带终止符的单字节输入。原包装函数只传入一个栈字节，1.5.1 的字符串函数会先调用 `strlen`。地址检查器在两端均复现了越界读取。原生实现现在也能直接处理没有终止符的输入。FreeRTOS 的改动限于测试适配，原固件的 unread 函数保持不变。
2. 线程检查器发现官方事件循环测试在打印日志时读取另一线程正在更新的计数器。补丁 0009 让各线程只打印自己的计数。两端保留全部操作、断言和线程结束后的计数比较。

官方事件循环和测试直接调用 FreeRTOS 的第 2 号通知槽。原生版通过私有头文件将它映射到位掩码和 `eventfd`，包括测试中故意遗留的通知。符号表检查确认原生测试程序没有 FreeRTOS 调度器或 `setitimer`。

## 首版原型对照结果

实现提交为 `b9a102d`，固件子模块为 `9e810dc3`。环境为 Apple Silicon 上的 QEMU/HVF，4 个虚拟 CPU，Debian 12 arm64，Linux 6.1.0-57-cloud-arm64，glibc 2.36，GCC 12.2，RelWithDebInfo，Furi 调试断言开启。运行期间没有连接 CardputerZero。

两端各完成 20 轮，官方套件每轮 9 个用例、712 条断言、0 失败。smoke 和附加检查每轮均通过。[逐轮数据](results/debian12-arm64.csv)

| 指标，取各轮中位数 | FreeRTOS | Linux 原生 |
|---|---:|---:|
| 官方套件实际耗时 | 1008.53 ms | 136.30 ms |
| 官方套件进程 CPU 时间 | 602.58 ms | 181.95 ms |
| 空闲等待 500 个节拍的实际耗时 | 499.86 ms | 508.42 ms |
| 空闲期间进程 CPU 时间 | 7.274 ms | 0.073 ms |
| 空闲期间上下文切换 | 503 次 | 1 次 |
| 消息往返 P50 | 30.29 μs | 28.73 μs |
| 消息往返 P99 | 70.63 μs | 55.66 μs |

官方 errno 用例启动 16 个线程，合计主动让出 CPU 约 8 万次。原生线程可以并行运行，`sched_yield` 也不保证切到另一个线程。套件耗时差异受这些因素影响。CPU 时间按进程内所有线程求和，因此可能超过实际耗时。

空闲测量在计时器服务已启动、外设和图形界面未启动时进行。上下文切换数取自 `getrusage`，无法据此计算设备唤醒次数或功耗。原生版空闲等待也有超时偏差。队列测试使用两条容量为 1 的队列，每轮预热 100 次，测量 2,000 次请求与应答。P99 是每轮第 99 百分位的中位数。以上结果不衡量外设响应、NFC 时序或最坏情况延迟。

## 首版原型额外验证

- 调试断言开启和 Release 关闭调试断言时，两套后端均通过全部 6 项 CTest。
- 原生端的 3 项测试分别在 ASan + UBSan、TSan 下连续通过 5 轮。FreeRTOS 官方套件单独通过 ASan + UBSan。没有对 FreeRTOS 信号调度器做 TSan 验收。
- 在虚拟机副本中临时反转框架自检断言，两端都报告 1 个失败并返回退出码 1。还原后重跑通过。
- 默认完整程序编译通过，4 项测试全部通过，包括模拟蓝牙。Debian 12 的完整构建额外使用了 libdrm 头文件路径别名、提供 `strlcpy/strlcat` 的 libbsd，以及从子模块编译的 heatshrink 工具。核心测试无需这些依赖。

以下命令也包含当前版本新增的队列和生命周期测试。

```sh
for sanitizer in address,undefined thread; do
    b="build-furi-${sanitizer%%,*}"
    cmake -G Ninja -B "$b" -DFILPPER_FURI_ONLY=ON -DFILPPER_TEST_LINUX_FURI=ON \
        -DCMAKE_C_FLAGS="-fno-omit-frame-pointer -fsanitize=$sanitizer"
    cmake --build "$b" --target furi_official_linux furi_smoke_linux furi_contracts_linux furi_queue_linux furi_lifecycle_linux
    UBSAN_OPTIONS=halt_on_error=1 TSAN_OPTIONS=halt_on_error=1 \
        ctest --test-dir "$b" -R '_linux$' --repeat until-fail:5 --output-on-failure
done
```

## 原型边界

原生版使用 pthread、线程本地存储、条件变量、单调时钟和 `eventfd/ppoll`。复用官方事件循环、服务注册、发布订阅、日志与字符串代码。普通计时器有独立服务线程，释放时等待正在执行的回调结束。

- 线程优先级只记录为元数据。支持服务线程和线程自行挂起，未模拟优先级继承、任意挂起其他线程、全局暂停调度和硬件中断。
- 临界区只协调使用同一把锁的代码。跨线程共享数据需要单独审查。普通计时器同步修改调度表、合并错过的周期，与 FreeRTOS 命令队列的细节有差异。
- 官方测试只覆盖部分 Furi 行为。桌面和 HAL 事件分发已经接入原生版，C0 真机仍需单独验证。
