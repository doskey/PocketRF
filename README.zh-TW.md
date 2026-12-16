<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">把 Flipper Zero 的應用裝進 Cardputer Zero。</h3>

<p align="center">
  Sub-GHz、NFC、紅外、iButton、Bad USB、U2F、GPIO、藍牙等工具，<br>
  來自 Flipper Zero 韌體（Unleashed）和約 280 個社群應用，原生執行在 M5Stack Cardputer Zero 上。
</p>

<p align="center">
  <a href="#安裝">安裝</a> ·
  <a href="#功能">功能</a> ·
  <a href="#硬體要求">硬體</a> ·
  <a href="#按鍵">按鍵</a> ·
  <a href="#編譯">編譯</a> ·
  <a href="#免責宣告">免責宣告</a> ·
  <a href="CONTRIBUTING.md">參與貢獻</a>
  <br>
  <a href="README.md">English</a> ·
  <a href="README.zh-CN.md">简体中文</a> ·
  繁體中文 ·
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
  <img src="docs/images/main-menu-zh.png" alt="C0 上的 PocketRF 中文主選單" width="720">
  <br>
  <img src="docs/images/menus-en.png" alt="PocketRF 英文選單" width="720">
</p>

## 簡介

PocketRF 把 Flipper Zero 韌體裡的應用移植到 M5Stack Cardputer Zero（C0，樹莓派 CM0，aarch64 Linux）上：Sub-GHz、NFC、紅外、iButton、Bad USB、U2F、GPIO、藍牙遙控、JavaScript 等，介面支援 9 種語言（英文、簡體中文、繁體中文、日文、韓文、西班牙文、葡萄牙文、德文、俄文）。從 0.2.0 起基於 [Unleashed 韌體](https://github.com/DarkFlippers/unleashed-firmware)（`unlshd-097`，git 子模組；之前的版本基於官方韌體），加上少量補丁和一層 Linux 硬體適配，並以外掛形式附帶 [all-the-plugins](https://github.com/xMasterX/all-the-plugins) 的社群應用（見[應用包](#應用包)）。

PocketRF 是獨立專案，與 Flipper Devices Inc. 和 M5Stack 均無關，也未獲其認可或贊助。"Flipper" 和 "Flipper Zero" 是 Flipper Devices Inc. 的商標，這裡只用來說明應用的來源。

## 免責宣告

本軟體僅供學習，以及測試你自己擁有或獲准測試的裝置。使用無線電、NFC 和紅外功能時請遵守當地法律法規，發射前確認你有權使用相應頻段。請勿用於未經授權的訪問，或干擾他人裝置。本軟體按原樣提供，不附帶任何擔保（見 GPLv3 第 15、16 條），使用風險由使用者自負。

## 功能

- **Sub-GHz**（Cap CC1101）：讀取、儲存、重放和分析常見遙控訊號，頻率分析器。預設不限制地區（可用 `POCKETRF_REGION` 限制）。
- **NFC**（Cap 上的 ST25R3916）：讀取韌體支援的全部協議；模擬卡片，包括 MIFARE Classic 和 ISO15693/SLIX。
- **紅外**、**iButton**、**GPIO / UART 橋 / I2C**。
- **Bad USB、U2F、USB 序列埠、USB 遙控**，走 USB-C 口（裝置模式）。
- **藍牙**：Flipper 手機 App、藍牙遙控、BLE 版 BadUSB。
- 韌體自帶的應用（貪吃蛇、JavaScript 等），C0 揚聲器提示音，用 C0 鍵盤導航和輸入文字。
- **應用包**：約 280 個社群應用（遊戲、工具、紅外遙控、Sub-GHz 和 NFC 工具），在 Apps 選單裡，以外掛方式載入。
- **語言**：英文、簡體中文、繁體中文、日文、韓文、西班牙文、葡萄牙文、德文和俄文（設定 → 語言），中日韓字形按 C0 螢幕單獨繪製，清晰銳利。系統應用、外掛應用、應用名稱和分類資料夾都已翻譯。
- **125 kHz RFID**，透過外接讀卡機：USB 接 Chameleon Ultra（讀取、模擬、寫 T5577），或 RDM6300 等 UART 讀卡機（讀 EM4100）。見 [125 kHz RFID 讀卡機](#125-khz-rfid-讀卡機)。

## 硬體要求

- M5Stack Cardputer Zero（C0），使用原廠 Linux 系統。
- Sub-GHz 和 NFC 需要 **Cap CC1101** 模組（CC1101 + ST25R3916），或使用同款晶片的第三方 Cap（見 [Cap 設定](#cap-設定)）。沒有這類模組時，Sub-GHz 和 NFC 顯示"未連線模組"，其他功能照常可用。

### 引腳和實現方式

| 功能 | 硬體 | 實現方式 |
|---|---|---|
| Sub-GHz | Cap CC1101（CC1101 接 `/dev/spidev0.1`，GDO0 G15，射頻開關 G14；其他 Cap 見 設定 → Cap 腳位） | 上游 CC1101 驅動，非同步接收靠 GPIO 邊沿捕獲，非同步發射靠即時脈衝執行緒 |
| NFC | Cap CC1101（ST25R3916 接 `/dev/spidev0.2`，IRQ G23） | 上游 ST25R3916 驅動 |
| 紅外 | 內建紅外（發射 G12，接收 G13） | LIRC（`/dev/lirc*`），備用 GPIO |
| iButton | 沒有 Cap 時用 G22 上的 1-Wire（設定 → Cap 腳位） | GPIO，模擬用即時執行緒 |
| BadUSB、U2F、USB 序列埠、USB 遙控 | USB-C（裝置模式） | configfs gadget `pocketrf`（HID、ACM） |
| 藍牙（手機 App、藍牙遙控、BLE 版 BadUSB） | 內建 BLE | 通過 D-Bus 呼叫 BlueZ（GATT 應用、廣播、配對代理） |
| GPIO、UART 橋、I2C | Grove / GPIO 排針 | gpiochip、termios、i2c-dev |
| 125 kHz RFID | USB 接 Chameleon Ultra/Lite（Host 模式），或 TX 接 EXT 腳位的 UART 讀卡機（設定 → Cap 腳位） | Chameleon USB 序列埠協定；UART 9600 鮑率 EM4100 幀 |

### 125 kHz RFID 讀卡機

C0 沒有 125 kHz 線圈，所以 125 kHz RFID 應用要透過外接讀卡機工作。沒有讀卡機時（沒插 Chameleon，也沒設定 UART 讀卡機），應用只提示需要連接什麼，不提供讀取、模擬和寫入。

- **Chameleon Ultra**，接在 USB 埠上。C0 的 USB-C 埠要切到 Host 模式。讀取：EM4100（含 16/32 位元變體）、HID Prox（H10301）、ioProx、Viking、PAC/Stanley 和 Jablotron。模擬：同樣這些協定。寫入 T5577 卡：需要 2.2 或更新的韌體（寫完會讀回校驗）。PocketRF 會把 Chameleon 切到讀卡模式，模擬時佔用第 8 個卡槽；PocketRF 釋放 Chameleon 時，會恢復這個卡槽、目前卡槽和裝置模式。Chameleon Lite 沒有讀卡功能，接 Lite 時只能模擬已儲存的卡。
- **UART 讀卡機**（RDM6300、Seeed Grove 125 kHz 讀卡機、ID-12LA 等以 9600 鮑率傳送 `STX + 10 位十六進位 + 校驗 + ETX` 的讀卡機）：只能讀 EM4100。把讀卡機的 TX 接到 G7、G14、G15、G22、G23、G26 中任意一個（G15 是 Grove 的 RX 腳），再在 **設定 → Cap 腳位 → 125 kHz UART 讀卡機 → 讀卡機 TX 腳位** 裡選這個腳位。也可以選 Cap 正在用的腳位：儲存前會提示確認，接線由你自己負責。PocketRF 在這個腳位上只接收（根據腳位電平變化的時間戳實現軟體序列埠），C0 從不驅動它。內部 I2C（G2/G3）和 SPI 腳位不能選：佔用它們會讓鍵盤或螢幕停止工作。這類模組很多是 5 V 的：TX 要加分壓（例如 1 kΩ / 2 kΩ），因為 C0 只能接 3.3 V。

額外讀取模式只保留 Read ASK（一般）；PSK、FDX-B（動物標籤）和 RAW 讀取需要線圈，不提供。帶密碼寫入也不提供。

125 kHz 的應用包應用也都裝上了（應用 → RFID、工具、GPIO）。EM4100 密鑰產生器、FDX-B Maker、KyberWrite、T5577 MultiWriter 和 T5577 Raw Writer 透過上面的讀卡機讀寫；寫 T5577 需要 Chameleon Ultra，需要讀回 T5577 的步驟會提示沒有回應。DCF77 發射器、DCF77 時鐘偽造、RFID 金屬探測器和 MagSpoof 要驅動 F0 自帶的線圈，在 C0 上開啟時只會提示沒有線圈。

### Cap 設定

第一次啟動時，PocketRF 會詢問裝的是哪種 Cap：官方 CC1101 Cap、第三方 Cap，還是沒有 Cap。回答之前，Cap 介面上的任何腳位都不會上電或被驅動。之後可以在 **設定 → Cap 腳位** 裡修改；設定儲存在 `~/.pocketrf/int/cap.conf`，儲存後 PocketRF 會自動重新啟動生效。

第三方 Cap 必須使用同款晶片（Sub-GHz 用 CC1101，NFC 用 ST25R3916），且為 3.3 V 邏輯。可以設定：CC1101 片選（G7，或由 PocketRF 驅動的其他腳位）、GDO0、天線開關（無、官方接法，或兩根腳位加每個頻段的電平）、NFC 中斷（NFC 片選固定為 G22）、選用的電源致能腳位及其有效電平、5 V 輸出（預設關閉）以及 iButton 腳位。可選腳位為 G7（只能做 CC1101 片選）、G14、G15、G22、G23、G26；內部 I2C（G2/G3）、SPI 和紅外線腳位不能選。

為防止燒壞板卡，PocketRF 會：

- 拒絕同一腳位被用兩次的設定；
- 驅動任何腳位之前，先分別開上拉和下拉讀一次，若板卡把它固定在相反電平就不驅動；
- 上電後檢查晶片 ID，晶片不回應的那一路射頻直接關閉（都不回應就給 Cap 斷電），CC1101 回應之前絕不發射；
- 如果上次檢測過程中 PocketRF 中斷了，下次啟動時不給 Cap 上電；
- 禁止其他應用（GPIO、WiFi 類應用）使用 Cap 佔用的腳位。

軟體無法測量電壓：給第三方板卡上電前，請自行確認接線和邏輯電平。新設定的首次檢測結果會在重新啟動後顯示，也可以在 **狀態** 裡查看。

#### 為 Cardputer-Adv 設計的 Cap

很多第三方 Cap 上印的是 ESP32-S3 Cardputer-Adv 的腳位名稱。C0 的 EXT 排針排列相同，所以這類 Cap 能插上，但標籤指的是另一組腳位。Cap 腳位表單裡每個腳位都帶 EXT 排針編號（`G14/P12` = EXT 第 12 針上的 G14），按排針編號對應：

| EXT 排針 | 1 | 3 | 5 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Cardputer-Adv 標籤 | G3 | G4 | G6 | G40 | G8 | G14 | G9 | G39 | G13 | G5 | G15 |
| C0 腳位 | G26 | G23 | G22 | G11 (SCK) | G2 (SDA) | G10 (MOSI) | G3 (SCL) | G9 (MISO) | G14 | G7 | G15 |

第 2、4、6 針在兩者上都是 5 V 輸入、GND、5 V 輸出。

常見的 **NRF24L01 + CC1101** Cap（標籤：CC1101 CS G15、GDO0 G13；nRF24 CS G04、CE G03）有單獨的選項 **設定 → Cap 腳位 → NRF24+CC1101 Cap**：CC1101 片選 G15、GDO0 G14、無天線開關、開啟 5 V 輸出，並把 nRF24 的片選 G23 一直拉高（**其他片選**），讓 nRF24 不佔用共用的 SPI 匯流排。PocketRF 本身不使用 nRF24。這塊板子選「官方 CC1101 Cap」是不能用的：官方設定的 CC1101 片選在 G7。

使用官方 Cap 時，啟動會開啟 G26（電源）和 5 V 輸出，並載入 NFC 的裝置樹覆蓋層。退出後兩者都保持不變：螢幕和 Cap 共用 SPI0 和 3.3 V 電源，斷開會讓螢幕反色或卡住。退出時會恢復 UART 引腳功能，並按板子的螢幕韌體重新發送螢幕反色設定（和 Cap 初始化之後一樣）。Cap 不支援熱插拔，請關機後再更換。沒有 Cap 時，Sub-GHz 和 NFC 顯示正常的"未連線模組"介面。

## 安裝

從 [Releases](https://github.com/doskey/PocketRF/releases) 頁面下載 `pocketrf_<版本>_arm64.deb`，拷到 C0 上執行：

    sha256sum -c pocketrf_*_arm64.deb.sha256   # 可選：校驗
    sudo apt install ./pocketrf_*_arm64.deb

裝好後在 APPLaunch 裡就能看到 PocketRF。它要用到 SPI、GPIO、LIRC、USB gadget 和 BlueZ，所以安裝包會加一條 sudoers 規則，允許啟動器（`gpio` 組成員）以 root 身份啟動它。資料（相當於 Flipper 的 SD 卡）在啟動使用者的 `~/.pocketrf/sd`。

解除安裝：先退出 PocketRF（確保沒有程序在執行），再執行 `sudo apt remove pocketrf`（包名全是小寫；apt 區分大小寫，寫成 `PocketRF` 會提示找不到）。這會刪除應用，但保留 `~/.pocketrf` 裡的資料；要徹底清除可一併刪掉該目錄。

PocketRF 以前叫 FilpperApp、FlipperApp。安裝 `pocketrf` 會替換舊包，首次啟動時會把 `~/.flipper` 或 `~/.filpper` 移到 `~/.pocketrf`。環境變數現在統一為 `POCKETRF_*`（以前是 `FILPPER_*`/`FLIPPER_*`）。

## 按鍵

| 按鍵 | 選單和應用中 | 文字、十六進位制輸入介面中 |
|---|---|---|
| F / X / Z / C（或 Fn + F/X/Z/C 方向鍵） | 上 / 下 / 左 / 右 | F/X/Z/C 輸入字母；方向鍵移動游標（上 = 開頭，下 = 末尾） |
| Enter | 確定 | 儲存 |
| 空格 | 返回 | 輸入空格（相當於 Flipper 鍵盤的 Shift+_） |
| Backspace | 返回 | 刪除游標前的字元或選中的文字 |
| 字母、數字 | | 直接輸入，同時點亮軟鍵盤上對應的鍵；Shift / Caps Lock 切換大小寫 |
| Shift + 方向鍵、Ctrl+A | | 選擇文字，輸入或 Backspace 會替換選中內容 |
| Esc | 提示"按住 Esc 5 秒退出" | 返回（取消） |
| 按住 Esc 5 秒 | 退出 PocketRF | 退出 PocketRF |
| Ctrl+Q | 退出 PocketRF | 退出 PocketRF |

裝置上的"設定 → 幫助"裡有同樣的按鍵說明。

Sym 層的符號由鍵盤驅動以借用的鍵碼發出（Sym+E 是 `KEY_SCROLLLOCK`），PocketRF 用和驅動控制台鍵位表相同的對照表把它們還原成字元，所以 Sym+E 輸入 `_`。Flipper 鍵盤沒有的字元（如 `-`、`.`）會被忽略，以保證名稱對各應用有效。

![設定 → 幫助](docs/images/settings-help.png)

## 編譯

在 x86_64 主機或 C0 上：

    git submodule update --init --recursive
    sudo apt install cmake ninja-build protobuf-compiler python3-pil libasound2-dev libdbus-1-dev
    cmake -B build -G Ninja && cmake --build build

打包（生成 `dist/pocketrf_<版本>_<架構>.deb`）：

    packaging/build_deb.sh                 # 本機架構
    ARCH=arm64 packaging/build_deb.sh      # 交叉編譯，需要 gcc-aarch64-linux-gnu

交叉編譯時 arm64 庫來自 `CARDPUTER_SYSROOT=<BSP sysroot>` 或 `POCKETRF_DEPS_ROOT=<目錄>`；都沒設定時，`packaging/fetch_arm64_deps.sh` 會把 Ubuntu 24.04 的 arm64 開發包解到 `build-deps-arm64/`。

在 Apple Silicon Mac 上可以用 `packaging/mac/build_mac.py` 在臨時 Debian arm64 虛擬機器裡執行 `build_deb.sh`、測試，並無介面啟動一次裝好的包，再用 `packaging/mac/install_mac.py` 通過 USB ADB 裝到 C0 上，詳見 [packaging/mac/README.md](packaging/mac/README.md)。

測試：`ctest --test-dir build` 會執行 furi 冒煙測試和藍牙測試（`tests/ble/run.sh`：在私有 D-Bus 總線上用模擬的 BlueZ 扮演手機，通過序列埠服務做一次 RPC ping，然後切到藍牙遙控應用並檢查 HID 按鍵報告）。

## 應用包

Unleashed 的應用包（[all-the-plugins](https://github.com/xMasterX/all-the-plugins)，子模組 `packs/all-the-plugins`）不連結進 PocketRF 本體。每個應用單獨編譯成一個共享庫：`apps/<分類>/<appid>.fap`（應用自己的外掛為 `apps_data/<appid>/plugins/<名字>.fal`），安裝在 `/usr/lib/pocketrf/fap`，啟動時連結到 SD 卡目錄，所以 Apps 選單、檔案管理和應用自己的檔案路徑都和 Flipper 上一樣。

- `packs/apps.list` 列出要編譯的應用：去掉了需要接在 Flipper GPIO 排針上的外設的應用（C0 沒有這個排針）和 iButton。大多數 ESP32/ESP8266 WiFi 板應用未編譯，但有兩個通過程序內的「虛擬板」改用 C0 自帶 WiFi 執行：**WiFi Scanner** 和 **ESP32 WiFi Marauder**（掃描和 Marauder 命令列；需要監聽模式的命令——嗅探、deauth、信標/探測包偽造、PMKID 抓取——會被拒絕，因為 BCM43439 晶片做不到）。另有 6 個能編譯但在 C0 上無法執行的應用也去掉了：Catacombs Of The Damned（詛咒地下墓穴）、Maze of doom（厄運迷宮）、Flipcraft、Furious Birds（憤怒的鳥）、Reaction test（反應測試）和 Super-chip。
- 只有能編譯成 aarch64 Linux 程式碼、且用到的每個符號 PocketRF 都提供的應用才會打包（`scripts/stage_packs.py`）；直接操作 STM32 暫存器或定時器的應用會被去掉。打包和去掉的清單在 `/usr/share/doc/pocketrf/app-packs.txt`。
- 每個檔案帶有 Flipper 應用清單（名稱、圖示、API 版本）和 PocketRF ABI 標記。為其他韌體 API 主版本、更新的次版本或其他 ABI 編譯的外掛會被拒絕載入並提示錯誤，而不是崩潰。Flipper Zero 的 `.fap` 檔案（ARM Thumb 程式碼）不能在 C0 上執行，會提示這一點。
- 編譯：CMake 目標 `pocketrf_packs`（`ninja -k 0 pocketrf_packs`），再執行 `scripts/stage_packs.py`；`packaging/build_deb.sh` 會自動做這兩步（`PACKS=0` 跳過）。

## 工作原理

韌體的 `furi` 執行時跑在單個 Linux 程序裡的 FreeRTOS 上：所有任務共用一個核心執行緒，在使用者態切換棧，和在微控制器上一樣（[細節和測量資料](tests/furi/freertos-speed.md)）。`targets/cp0/furi_hal` 是 `furi_hal` 的 Linux 實現（spidev、GPIO 字元裝置、LIRC、USB gadget configfs、BlueZ D-Bus、termios、ALSA）。128x64 的介面放大 2.5 倍鋪滿 320x170 螢幕的寬度。

## 環境變數

| 變數 | 預設值 | 含義 |
|---|---|---|
| `POCKETRF_HOME` | `~/.pocketrf` | 資料根目錄（`sd/` 相當於 Flipper 的 SD 卡） |
| `POCKETRF_SD` | `$POCKETRF_HOME/sd` | 用作 `/ext` 的目錄 |
| `POCKETRF_DISPLAY` | 自動 | `fbdev`、`sdl` 或 `headless` |
| `POCKETRF_FBDEV` | `/dev/fb0` | 幀緩衝裝置 |
| `POCKETRF_SCALE` | `fit` | `fit`：2.5 倍，320x160；`fill`：320x170，拉伸；`2`：2 倍，256x128，畫素均勻 |
| `POCKETRF_DRM` | `POCKETRF_FBDEV` 對應的顯示卡 | fbdev 後端：通過 DRM 繪製，使 CC1101 讀取 RSSI 時暫停重新整理螢幕；`/dev/dri/cardN` 指定顯示卡，`0` 改為直接寫幀緩衝 |
| `POCKETRF_CJK_FONT` | `/usr/share/pocketrf/fonts/pocketrf-cjk.bin` | 中日韓字形檔案 |
| `POCKETRF_KEYBOARD` | 自動 | evdev 鍵盤裝置 |
| `POCKETRF_SCRIPT` | | 按鍵/截圖指令碼（任何顯示後端都可用） |
| `POCKETRF_LOG_LEVEL` | 已儲存的設定 | 本次執行的日誌級別：`trace`、`debug`、`info`、`warn`、`error` |
| `POCKETRF_REGION` | 未設定（不限制） | `EU`/`US`/`JP` 把 Sub-GHz 限制在該地區的頻段規劃內 |
| `POCKETRF_CAP_POWER` | `1` | `0` 不控制 Cap 電源 |
| `POCKETRF_CAP_PROFILE` | `int/cap.conf` | 本次執行改用 `official` 或 `none`（測試、復原用） |
| `POCKETRF_NFC_OVERLAY` | `1` | `0` 不載入 `spi0-spidev2-gpio22-overlay` 覆蓋層 |
| `POCKETRF_SPI_SUBGHZ` / `POCKETRF_SPI_NFC` | `/dev/spidev0.1` / `/dev/spidev0.2` | Cap 的 SPI 裝置 |
| `POCKETRF_SPI_MAX_HZ` | | SPI 時鐘上限 |
| `POCKETRF_GPIOCHIP` | 自動 | GPIO 字元裝置 |
| `POCKETRF_IR_TX` / `POCKETRF_IR_RX` | 第一個 LIRC 裝置 | LIRC 裝置，或 `gpio` |
| `POCKETRF_USB_UDC` | 第一個 UDC | USB 裝置控制器 |
| `POCKETRF_USB_CLI` | `0` | `1` 同時把 Flipper 命令列作為 USB 序列埠提供 |
| `POCKETRF_BT` | `1` | `0` 關閉藍牙 |
| `POCKETRF_BT_ADAPTER` | `/org/bluez/hci0` | BlueZ 介面卡 |
| `POCKETRF_NAME` | 主機名 | 裝置名（BLE 名稱、關於頁面） |
| `POCKETRF_NO_RT` | 未設定 | `1` 關閉即時（SCHED_FIFO）執行緒 |
| `POCKETRF_AUDIO_DEVICE` | `default` | 揚聲器使用的 ALSA 裝置 |
| `POCKETRF_I2C_EXTERNAL` | 未設定（無） | 外部 I2C 匯流排，如 `/dev/i2c-1`。預設關閉：在 C0 上它是鍵盤、電量計和時鐘共用的內部匯流排，掃描它的應用可能把匯流排弄卡 |
| `POCKETRF_UART_USART` | `/dev/serial0` | GPIO 序列埠 |
| `POCKETRF_CHAMELEON_TTY` | 自動（USB 6868:8686） | Chameleon 序列埠裝置 |
| `POCKETRF_LF_UART` | 未設定（用 Cap 腳位裡設定的腳位） | 改從這個序列埠裝置讀 125 kHz UART 讀卡機（USB 序列埠轉接器、測試） |

## 中文和其他非 ASCII 文字

Flipper 的字型只有 ASCII。它們畫不了的 UTF-8 文字（檔名和中文介面）用 `fonts/pocketrf-cjk.bin` 顯示，這個字形檔案由 Fusion Pixel Font 轉換而來（OFL-1.1，見 `fonts/README.md`）。一箇中日韓字元佔 8x8 個 Flipper 畫素，和 Flipper 字型的行高相同，所以佈局不變。在 128x64 畫面裡它是 8 px 字形；在螢幕上則用 10 px 字形放大兩倍（20 個螢幕畫素），按螢幕本身的解析度繪製，而不是用較模糊的 2.5 倍縮放。`POCKETRF_SCALE=2` 時直接使用放大兩倍的 8 px 字形。粗體（FontPrimary）文字會加粗一個螢幕畫素。

日文、韓文和繁體中文使用各自的字形（`fonts/pocketrf-cjk-<ja|ko|zh_tw>.bin`，只包含和基礎字型不同的字形），共用的漢字會按該語言讀者習慣的寫法顯示。帶重音的拉丁字母（西、葡、德文）和西里爾字母用 Flipper 風格的字型繪製（`platform/cp0_latin.c`）：有現成 u8g2 字型的直接使用，沒有的就在 Flipper 字母上疊加重音符號，與周圍的英文風格一致。

## 語言

"設定 → 語言"可以把整個介面切換為英文（預設）、簡體中文、繁體中文、日本語、한국어、Español、Português、Deutsch 或 Русский；選擇儲存在 `~/.pocketrf/language`（`POCKETRF_LANG=en|zh-Hans|zh-Hant|ja|ko|es|pt|de|ru` 可以在單次執行時覆蓋）。應用本身保留英文字串：文字在繪製時翻譯（補丁 0013 掛接了畫布和 GUI 控制元件），所以檔名、按鍵和程式邏輯都不受影響，檔名和輸入的文字永遠不會被翻譯。

翻譯在 `i18n/<語言>.po` 裡（`zh_Hans`、`zh_Hant`、`ja`、`ko`、`es`、`pt`、`de`、`ru`；gettext 格式，由 `scripts/i18n_gen.py` 編譯程序序，它還會檢查每個字元都能顯示）。`i18n/zh_Hans.po` 是基準目錄，其他語言按它的條目翻譯：

- `msgctxt "<應用 id>"` 讓一個條目只用於該應用的介面。
- 標記為 `c-format` 的條目匹配已填入數值的繪製文字（`Keys found: %d/%d`）；譯文裡可以用 `%1$s` 調整順序。
- 沒有單獨條目的多行文字會逐行翻譯，每個條目的每一行也都算作一個條目。
- 一箇中日韓字元寬 8 個 Flipper 畫素，拉丁文字沿用 Flipper 字型：請按 128x64 的佈局檢查寬度，按鈕文字儘量和英文一樣短。`POCKETRF_I18N_MISSES=<檔案>` 會記錄沒有翻譯的繪製文字，以及超出螢幕邊緣的文字。

應用原始碼改動後，執行 `scripts/i18n_extract.py build/generated/apps.cmake build/pocketrf.pot --extra build/generated/applications.c --extra targets/cp0/apps --extra platform --po i18n/zh_Hans.po` 把新字串加入翻譯目錄（附帶檔案和行號作為上下文），已有譯文保持不變。NFC"支援的卡片"外掛裡的卡片解析器（外國交通卡）保留英文。

應用包裡的應用、它們在 Apps 選單裡的名稱和分類資料夾在 `i18n/packs/<語言>.po` 裡翻譯，不使用 `msgctxt`（所有外掛共用一個目錄）；`i18n/<語言>.po` 已經翻譯的條目優先。遊戲名、品牌名和協議名保留英文。

## 現狀和限制

所有韌體應用都能編譯執行，包括韌體自帶、在 Apps 選單裡的應用（藍牙遙控、USB 遙控、貪吃蛇）。已在裝了 Cap CC1101 的 C0 上實測：Sub-GHz 收發（與 Z0 互測）、NFC 讀卡、MIFARE Classic 和 ISO15693 模擬、揚聲器、鍵盤和中文介面。其他功能（紅外、iButton、USB、藍牙、GPIO）按 C0 引腳編寫，在 PC 上測過（藍牙用模擬的 BlueZ），歡迎反饋實機結果。主要限制：

- NFC：所有支援的協議都能讀卡。模擬時由晶片自己應答防衝突，所以卡片 UID 總能模擬。MIFARE Classic 模擬能通過 Flipper 讀卡（1K 卡 16/16 個扇區）。它的加密應答帶自定義校驗位，晶片在卡模式下無法組幀，所以和 Flipper 一樣改用晶片的透明模式傳送：晶片不選中時，以 fc/8 從 SPI0 輸出 ISO14443A 波形。晶片只在 SCLK 為高電平時調變，所以傳送波形期間通過 `/dev/gpiomem` 把 SCLK 保持為高；沒有它的訪問許可權時，大約九分之一的應答會在讀卡器端失敗。ISO15693（及 SLIX）模擬也能用：Flipper 能讀出 UID、系統資訊和所有資料塊。
- Sub-GHz：發射時序由 Linux 即時執行緒產生，抖動在幾十微秒級，常見 OOK/2-FSK 遙控沒問題。
- 滾動碼金鑰庫：Unleashed 自帶的廠商金鑰庫（`subghz/assets/keeloq_mfcodes`、`nice_flor_s`、`alutech_at_4n` 等）是用 Flipper 安全晶片的金鑰加密的，C0 上無法解密，所以 KeeLoq 等滾動碼遙控不顯示廠商名，也不能用解出的金鑰傳送。明文的使用者金鑰庫（`subghz/assets/keeloq_mfcodes_user`，Flipper 格式，`Encryption: 0`）可以正常讀取。
- iButton：Dallas 鑰匙模擬以 1 ms 輪詢響應復位，可能不穩定；讀取和 Cyfral/Metakom 效果更好。
- iButton 使用 設定 → Cap 腳位 裡設定的腳位：沒有 Cap 時為 G22（EXT 第 5 腳）。官方 Cap 用 G22 做 NFC 片選，所以裝官方 Cap 時 iButton 關閉。
- 125 kHz RFID 需要外接讀卡機（見 [125 kHz RFID 讀卡機](#125-khz-rfid-讀卡機)）；已有使用者在真實 C0 上用 USB 連接的 Chameleon Ultra 讀出 EM4100 卡（[issue #33](https://github.com/doskey/PocketRF/issues/33)）；UART 讀卡機驅動目前只用模擬訊號測過。
- USB 序列埠無法獲取主機的波特率和 DTR（ACM gadget 的限制）。
- 藍牙：和 Flipper 上一樣，藍牙設定在離開藍牙設定介面時生效。配對資訊由 BlueZ 儲存，不在 Flipper 的金鑰檔案裡；沒有射頻測試模式。

## 參與貢獻

歡迎提交 Issue 和 Pull Request，見 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 許可證

PocketRF 是自由軟體，以 GNU 通用公共許可證第 3 版（[LICENSE](LICENSE)）釋出，與它所基於的 Flipper Zero 韌體相同。第三方元件及其許可證（FreeRTOS 移植層和 `printf` 為 MIT，中日韓字形為 SIL Open Font License 1.1）見 [NOTICE](NOTICE)。

## 作者

PocketRF 由 **doskey** 製作（[doskey.net](https://doskey.net)）。其中的應用出自 Flipper Devices Inc. 和 Flipper Zero 韌體的貢獻者。
