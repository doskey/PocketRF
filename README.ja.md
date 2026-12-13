<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">Flipper Zero のアプリを、あなたの Cardputer Zero に。</h3>

<p align="center">
  Flipper Zero ファームウェア（Unleashed）の Sub-GHz、NFC、赤外線、iButton、Bad USB、U2F、GPIO、Bluetooth ツールと<br>約 280 本のコミュニティアプリが、M5Stack Cardputer Zero 上でネイティブに動きます。
</p>

<p align="center">
  <a href="#インストール">インストール</a> ·
  <a href="#機能">機能</a> ·
  <a href="#ハードウェア">ハードウェア</a> ·
  <a href="#キー操作">キー操作</a> ·
  <a href="#免責事項">免責事項</a> ·
  <a href="CONTRIBUTING.md">コントリビュート</a>
  <br>
  <a href="README.md">English</a> ·
  <a href="README.zh-CN.md">简体中文</a> ·
  <a href="README.zh-TW.md">繁體中文</a> ·
  日本語 ·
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
  <img src="docs/images/main-menu-zh.png" alt="PocketRF" width="720">
  <br>
  <img src="docs/images/menus-en.png" alt="PocketRF" width="720">
</p>

## 概要

PocketRF は Flipper Zero ファームウェアのアプリを M5Stack Cardputer Zero（C0、Raspberry Pi CM0、aarch64 Linux）に移植したものです。Sub-GHz、NFC、赤外線、iButton、Bad USB、U2F、GPIO、Bluetooth リモート、JavaScript などが使え、UI は 9 言語（英語、簡体字中国語、繁体字中国語、日本語、韓国語、スペイン語、ポルトガル語、ドイツ語、ロシア語）に対応しています。0.2.0 からは [Unleashed ファームウェア](https://github.com/DarkFlippers/unleashed-firmware)（`unlshd-097`、git サブモジュール）に少数のパッチと Linux 用ハードウェア層を加えてビルドしており、[all-the-plugins](https://github.com/xMasterX/all-the-plugins) のコミュニティアプリをプラグインとして同梱しています。

PocketRF は独立したプロジェクトで、Flipper Devices Inc. や M5Stack とは無関係であり、その承認や支援も受けていません。「Flipper」「Flipper Zero」は Flipper Devices Inc. の商標で、ここではアプリの出所を示すためだけに使っています。

ビルド方法、アプリパックの仕組み、環境変数などの開発者向け情報は [英語版 README](README.md) を参照してください。

## 免責事項

PocketRF は学習と、自分が所有する機器または許可を得た機器のテストのためのものです。お住まいの地域の電波・NFC・赤外線に関する法律を守り、送信する前にその周波数で送信してよいことを確認してください。不正アクセスや他人の機器への妨害には使わないでください。本ソフトウェアは無保証で現状のまま提供されます（GPLv3 第 15 条・第 16 条）。利用は自己責任でお願いします。

## 機能

- **Sub-GHz**（Cap CC1101）：一般的なリモコン信号の受信・保存・再送・解析、周波数アナライザー。初期状態では地域制限なし（`POCKETRF_REGION` で制限できます）。
- **NFC**（Cap の ST25R3916）：ファームウェアが対応する全プロトコルの読み取り、MIFARE Classic や ISO15693/SLIX を含むカードのエミュレーション。
- **赤外線**、**iButton**、**GPIO / UART ブリッジ / I2C**。
- USB-C ポート（デバイスモード）経由の **Bad USB、U2F、USB シリアル、USB リモート**。
- **Bluetooth**：Flipper モバイルアプリ、Bluetooth リモート、BLE 経由の BadUSB。
- ファームウェア付属アプリ（Snake、JavaScript など）、C0 スピーカーでの音、C0 キーボードでの操作と文字入力。
- **アプリパック**：約 280 本のコミュニティアプリ（ゲーム、ツール、赤外線リモコン、Sub-GHz・NFC ツール）を Apps メニューにプラグインとして収録。
- **言語**：英語、簡体字中国語、繁体字中国語、日本語、韓国語、スペイン語、ポルトガル語、ドイツ語、ロシア語（設定 → 言語）。日本語・韓国語・繁体字中国語はそれぞれの地域の字形で、C0 の液晶にくっきり表示されます。システムアプリ、プラグインアプリ、アプリ名、カテゴリフォルダーまで翻訳済みです。
- **125 kHz RFID**（外付けリーダー経由）：USB 接続の Chameleon Ultra（USB-C を Host モードに。読み取り・エミュレート・T5577 書き込み、書き込みはファームウェア 2.2 以降）、または RDM6300 などの UART リーダー（EM4100 読み取りのみ。TX は任意の EXT ピンに接続し、設定 → Capピン でそのピンを選択。5 V モジュールには分圧が必要）。リーダーがない場合、アプリは接続すべきものを表示するだけです。アプリパックの 125 kHz アプリも含まれます。

## ハードウェア

- 標準の Linux イメージが入った M5Stack Cardputer Zero（C0）。
- Sub-GHz と NFC には **Cap CC1101** モジュール（CC1101 + ST25R3916）が必要です。ない場合、Sub-GHz と NFC は「モジュールなし」の画面になり、それ以外の機能は動きます。Cap の抜き差しは電源を切ってから行ってください。
- 同じチップ（CC1101 / ST25R3916）で 3.3V ロジックのサードパーティ Cap も使えます。初回起動時にどの Cap を付けているかを選び、ピンは **設定 → Capピン** で設定します。選ぶまでは Cap に電源を入れず、どのピンも駆動しません。ピンの重複、駆動前の衝突（ボード側がピンを逆レベルに固定していないか）、起動後のチップ ID を確認し、応答しない無線はオフにします。電圧はソフトでは測れないので、配線とロジックレベルは事前に確認してください。

## インストール

[Releases](https://github.com/doskey/PocketRF/releases) ページから `pocketrf_<version>_arm64.deb` をダウンロードして C0 にコピーし、次を実行します：

    sha256sum -c pocketrf_*_arm64.deb.sha256   # 任意のチェック
    sudo apt install ./pocketrf_*_arm64.deb

これで APPLaunch に PocketRF が表示されます。SPI、GPIO、LIRC、USB ガジェット、BlueZ を使うため、パッケージはランチャーが PocketRF を root で起動できる sudoers ルールをインストールします。データ（Flipper の SD カード）は起動したユーザーの `~/.pocketrf/sd` に保存されます。

アンインストールするには、まず PocketRF を終了してから `sudo apt remove pocketrf` を実行します（パッケージ名はすべて小文字です。apt は大文字と小文字を区別します）。`~/.pocketrf` のデータは残るので、完全に消す場合はそのフォルダーも削除してください。

## キー操作

| キー | メニューとアプリ | 文字・16 進入力画面 |
|---|---|---|
| F / X / Z / C（または Fn + F/X/Z/C の矢印キー） | 上 / 下 / 左 / 右 | F/X/Z/C は文字入力、矢印キーでカーソル移動（上 = 先頭、下 = 末尾） |
| Enter | OK | 保存 |
| Space | 戻る | スペースを入力 |
| Backspace | 戻る | カーソル前の文字または選択範囲を削除 |
| 英字、数字 | | 入力欄に入力。Shift / Caps Lock で大文字・小文字 |
| Shift + 矢印、Ctrl+A | | テキストを選択。入力や Backspace で置き換え |
| Esc | 「Esc を 5 秒長押しで終了」と表示 | 戻る（キャンセル） |
| Esc を 5 秒長押し | PocketRF を終了 | PocketRF を終了 |
| Ctrl+Q | PocketRF を終了 | PocketRF を終了 |

同じ説明は本体の 設定 → ヘルプ にもあります。

## 言語

設定 → 言語 で UI 全体を English（既定）、简体中文、繁體中文、日本語、한국어、Español、Português、Deutsch、Русский に切り替えられます。選択は `~/.pocketrf/language` に保存されます。ファイル名や入力した文字は翻訳されません。ゲーム名、ブランド名、プロトコル名は英語のままです。翻訳の改善は `i18n/ja.po`（プラグインアプリは `i18n/packs/ja.po`）への Pull Request で歓迎します。

## コントリビュート

Issue と Pull Request を歓迎します。[CONTRIBUTING.md](CONTRIBUTING.md) を参照してください。

## ライセンス

PocketRF は GNU General Public License v3.0（[LICENSE](LICENSE)）のフリーソフトウェアで、元になった Flipper Zero ファームウェアと同じライセンスです。サードパーティ部分とそのライセンスは [NOTICE](NOTICE) にあります。

## 作者

PocketRF の作者は **doskey**（[doskey.net](https://doskey.net)）です。アプリ本体は Flipper Devices Inc. と Flipper Zero ファームウェアのコントリビューターによるものです。
