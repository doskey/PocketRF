# PocketRF 0.5.0 (test build)

Test build for NFC IC-card support through a Chameleon Ultra. Not yet tested on real Chameleon hardware — please try it and report back.

## English

### New: NFC IC cards through a Chameleon Ultra
If your C0 has no Cap NFC chip, a Chameleon Ultra on USB now works as the 13.56 MHz front end. Previously the Chameleon only gave you 125 kHz (ID) cards; now it also reads, writes and emulates 13.56 MHz (IC / ISO14443-A) cards.

- Read: MIFARE Classic (dictionary attack), MIFARE Ultralight / NTAG (full read).
- Write: Classic and Ultralight/NTAG; Gen1a / Gen2 magic cards.
- Extract Classic keys (MFKey32): the "Detect Reader" scene reads the Chameleon's detection log and recovers keys.
- Emulate: emulate any card you read, loaded into Chameleon slot 8 (your slot data is restored on exit, nothing is overwritten in flash).
- Settings → Chameleon: new manager app showing firmware, model, active slot, battery, and each slot's HF/LF card type.

### What the Chameleon hardware cannot do
- ISO14443-A only — no ISO15693, FeliCa or ISO14443-B over the Chameleon.
- No on-device nested / darkside / hardnested cracking. Dictionary attack + MFKey32 cover most cards.

### Notes
- New UI strings are translated to Simplified Chinese; other languages show English for the new screens until the final release.
- Needs Chameleon Ultra firmware 2.2+.

## 中文

### 新增：通过 Chameleon Ultra 读取 IC 卡
如果你的 C0 没有 Cap NFC 芯片，现在接上 USB 的 Chameleon Ultra 就能当 13.56 MHz 前端用。以前接变色龙只能读 125 kHz（ID）卡，现在也能读、写、模拟 13.56 MHz（IC / ISO14443-A）卡了。

- 读卡：MIFARE Classic（字典攻击）、MIFARE Ultralight / NTAG（完整读取）。
- 写卡：Classic、Ultralight/NTAG；支持 Gen1a / Gen2 魔术卡。
- 提取 Classic 密钥（MFKey32）："检测读卡器"场景会读取变色龙的侦测日志并还原密钥。
- 模拟：可模拟任意读到的卡，加载到变色龙 8 号卡槽（退出时恢复原卡槽数据，不会覆盖 flash）。
- 设置 → Chameleon：新增管理界面，显示固件、型号、当前卡槽、电量，以及每个卡槽的 HF/LF 卡类型。

### 变色龙硬件做不到的
- 仅支持 ISO14443-A —— 通过变色龙不支持 ISO15693、FeliCa 或 ISO14443-B。
- 不支持设备端的 nested / darkside / hardnested 破解。字典攻击 + MFKey32 已覆盖大多数卡片。

### 说明
- 新界面字符串已翻译为简体中文；正式发布前，其它语言的新界面暂时显示英文。
- 需要 Chameleon Ultra 固件 2.2 及以上。
