# FreeRTOS 移植层提速

2026-12-06 在 C0（Cardputer Zero，CM0，Linux 6.18.39+rpt-rpi-v8，ondemand 调频）上实测。旧版是 FreeRTOS 官方 POSIX 移植（`POCKETRF_FREERTOS_PORT=threads`，`port_threads.c`），新版是 `port.c`（默认）。两版都是 Release、关闭调试断言，与安装包相同。基准程序是 [bench.c](bench.c)（`furi_bench`），每版跑 2 轮，两轮相差不到 1%。

## 改了什么

旧版每个任务一个 pthread。切换任务要用条件变量唤醒一个线程、再让当前线程睡下，C0 上约 15 µs 一次；每个临界区还要调用两次 `pthread_sigmask`。

新版所有任务都在启动调度器的那一个内核线程上运行，各自一个栈：

- 切换任务只保存、恢复被调用者保存的寄存器并换栈（aarch64 与 x86_64 汇编），不进内核。
- 中断屏蔽是软件计数。时钟信号在临界区里到达时只记下待处理，退出最外层临界区时补跑，相当于 Cortex-M 上降低 BASEPRI 后挂起的中断立即触发。
- 1 kHz 时钟用 POSIX 定时器，只发给调度器线程（`SIGEV_THREAD_ID`），HAL 的其它 pthread 不会再收到它。
- FreeRTOS 内核、优先级抢占和同一时刻只运行一个任务的语义不变。就绪优先级改用位图（`configUSE_PORT_OPTIMISED_TASK_SELECTION`）。

代价：所有任务共用一份 C 库线程状态。`errno` 在每次切换时保存、恢复；glibc 的每线程 malloc 缓存不能在中途被打断后由另一个任务接着用，所以分配器在屏蔽时钟时运行（`port.c` 末尾替换了 `malloc` 一族）。几个任务共用的 `FILE` 流仍要用 Furi 互斥锁保护，和以前一样。HAL 里原来放在 `__thread` 里的按任务状态改成按任务记录（`cp0_self()`）。

## 结果

整段循环计时（不含逐次读时钟的开销），单位 µs：

| 操作 | 旧 | 新 | 倍数 |
|---|---:|---:|---:|
| 两任务 yield 往返（两次切换） | 31.10 | 0.358 | 87× |
| 高优先级任务被唤醒（P50） | 17.06 | 0.521 | 33× |
| FreeRTOS 临界区进出 | 1.42 | 0.045 | 32× |
| 两任务消息队列往返 | 66.68 | 2.66 | 25× |
| 线程标志往返（P50） | 43.70 | 1.667 | 26× |
| 信号量往返（P50） | 64.24 | 2.47 | 26× |
| 事件标志往返（P50） | 41.51 | 1.719 | 24× |
| 互斥锁无竞争获取 + 释放 | 6.14 | 0.449 | 14× |
| FreeRTOS 队列同线程放 + 取 | 3.17 | 0.260 | 12× |
| 整套基准 CPU 时间，ms | 20,586 | 848 | 24× |

原始输出在 [results/c0-2026-12-06-freertos.txt](results/c0-2026-12-06-freertos.txt)。

### 为什么不是 100×

旧版的时间几乎全花在内核里（线程唤醒、信号屏蔽）。新版已经不进内核，剩下的是 FreeRTOS 自己的队列和调度代码在 A53 上的执行时间：同一线程放一条、取一条要 0.26 µs，Furi 包一层后 0.53 µs。一次队列往返至少有两次阻塞收发和两次切换，约 2.7 µs。要再快 4 倍只能绕开 FreeRTOS 的队列实现，那就不再是 FreeRTOS 版了。纯切换（yield 往返 87×）已接近 100×。

`furi_delay_ms(1)` 两版都约 2 ms：上游 `furi_delay_ms` 会多加一个节拍，Flipper 上也一样，不是移植层的问题。空闲时进程每秒用 CPU 约 22 ms，两版相同，主要是 1 kHz 时钟和 Cp0Irq 每节拍的轮询。

## 正确性

- Furi 官方套件（9 个用例、712 条断言）：x86 连续 30 轮、C0 上 8 轮全过；smoke 与 BLE 端到端测试（模拟 BlueZ、RPC、HID）通过。
- 整机无头模式随机按键（9 个种子、每个 500 次按键）：新旧版在每个种子上的结果完全一致；出现的崩溃都是云端没有射频硬件时的既有问题（Sub-GHz、BadUSB BLE），以及一处两版都有的 DesktopSrv 断言。
- C0 实机（测试包 `0.1.0+git20261206094654.2deb700`，Doskey 2026-12-06）：C0 读 MIFARE Classic 门卡 8 次，每次 16/16；C0 模拟保存的门卡，Z0 多次读取，每次 16/16。

## 复现

```sh
cmake -B build-new -G Ninja -DPOCKETRF_FURI_ONLY=ON -DCMAKE_BUILD_TYPE=Release -DPOCKETRF_DEBUG=OFF
cmake -B build-old -G Ninja -DPOCKETRF_FURI_ONLY=ON -DCMAKE_BUILD_TYPE=Release -DPOCKETRF_DEBUG=OFF -DPOCKETRF_FREERTOS_PORT=threads
cmake --build build-new --target furi_bench && cmake --build build-old --target furi_bench
build-old/furi_bench; build-new/furi_bench
```

交叉编译加 `-DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux-gnu.cmake`。
