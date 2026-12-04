# C0 Linux 与 F0 的手动联测

2026-12-05，用户在 C0（Cardputer Zero）和 F0（Flipper Zero）上完成测试，并确认以下两项均通过。C0 使用独立安装包 `filpper-c0-linux 0.1.0+linux.c8cffcd.interop1`。

| C0 页面 | 用户确认的结果 | 范围 |
|---|---|---|
| NFC Test | 通过 | 未分别记录展示 NTAG213 测试标签和检测 Type A 两个方向的结果 |
| Sub-GHz RX | 接收通过 | 观察信号强度峰值，未记录具体读数，也未验证解码或 C0 发射 |

该安装包同时启用了 `FILPPER_APP_LINUX_FURI` 和 `FILPPER_C0_INTEROP`。后者改用两项专用测试应用，保留桌面和设置，关闭插件。F0 官方 NFC 和 Sub-GHz 应用未包含在这个包里，尚未在 C0 上验证它们使用原生 Furi 的表现。
