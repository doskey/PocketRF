<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">Flipper Zero 앱을 Cardputer Zero에서.</h3>

<p align="center">
  Flipper Zero 펌웨어(Unleashed)의 Sub-GHz, NFC, 적외선, iButton, Bad USB, U2F, GPIO, 블루투스 도구와<br>약 280개의 커뮤니티 앱이 M5Stack Cardputer Zero에서 네이티브로 실행됩니다.
</p>

<p align="center">
  <a href="#설치">설치</a> ·
  <a href="#기능">기능</a> ·
  <a href="#하드웨어">하드웨어</a> ·
  <a href="#키-조작">키 조작</a> ·
  <a href="#면책-조항">면책 조항</a> ·
  <a href="CONTRIBUTING.md">기여하기</a>
  <br>
  <a href="README.md">English</a> ·
  <a href="README.zh-CN.md">简体中文</a> ·
  <a href="README.zh-TW.md">繁體中文</a> ·
  <a href="README.ja.md">日本語</a> ·
  한국어 ·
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

## 소개

PocketRF는 Flipper Zero 펌웨어의 앱을 M5Stack Cardputer Zero(C0, Raspberry Pi CM0, aarch64 Linux)로 옮긴 프로젝트입니다. Sub-GHz, NFC, 적외선, iButton, Bad USB, U2F, GPIO, 블루투스 리모컨, JavaScript 등을 쓸 수 있고, UI는 9개 언어(영어, 중국어 간체, 중국어 번체, 일본어, 한국어, 스페인어, 포르투갈어, 독일어, 러시아어)를 지원합니다. 0.2.0부터는 [Unleashed 펌웨어](https://github.com/DarkFlippers/unleashed-firmware)(`unlshd-097`, git 서브모듈)에 작은 패치들과 Linux 하드웨어 계층을 더해 빌드하며, [all-the-plugins](https://github.com/xMasterX/all-the-plugins)의 커뮤니티 앱을 플러그인으로 함께 제공합니다.

PocketRF는 독립 프로젝트이며 Flipper Devices Inc. 또는 M5Stack과 관계가 없고, 그들의 승인이나 후원을 받지 않았습니다. "Flipper"와 "Flipper Zero"는 Flipper Devices Inc.의 상표이며, 여기서는 앱의 출처를 밝히기 위해서만 사용합니다.

빌드 방법, 앱 팩 구조, 환경 변수 등 개발자용 정보는 [영어 README](README.md)를 참고하세요.

## 면책 조항

PocketRF는 학습과, 본인이 소유하거나 테스트 허가를 받은 장비를 시험하기 위한 도구입니다. 거주 지역의 전파·NFC·적외선 관련 법을 지키고, 송신하기 전에 해당 주파수에서 송신해도 되는지 확인하세요. 무단 접근이나 다른 사람의 기기를 방해하는 데 사용하지 마세요. 이 소프트웨어는 어떠한 보증도 없이 있는 그대로 제공되며(GPLv3 제15조, 제16조), 사용에 따른 책임은 사용자에게 있습니다.

## 기능

- **Sub-GHz**(Cap CC1101): 일반 리모컨 신호의 수신, 저장, 재전송, 분석, 주파수 분석기. 기본적으로 지역 제한 없음(`POCKETRF_REGION`으로 제한 가능).
- **NFC**(Cap의 ST25R3916): 펌웨어가 지원하는 모든 프로토콜 읽기, MIFARE Classic과 ISO15693/SLIX를 포함한 카드 에뮬레이션.
- **적외선**, **iButton**, **GPIO / UART 브리지 / I2C**.
- USB-C 포트(디바이스 모드)를 통한 **Bad USB, U2F, USB 시리얼, USB 리모컨**.
- **블루투스**: Flipper 모바일 앱, 블루투스 리모컨, BLE를 통한 BadUSB.
- 펌웨어 기본 앱(Snake, JavaScript 등), C0 스피커 소리, C0 키보드로 조작과 문자 입력.
- **앱 팩**: 약 280개의 커뮤니티 앱(게임, 도구, 적외선 리모컨, Sub-GHz·NFC 도구)을 Apps 메뉴에 플러그인으로 수록.
- **언어**: 영어, 중국어 간체, 중국어 번체, 일본어, 한국어, 스페인어, 포르투갈어, 독일어, 러시아어(설정 → 언어). 한글과 한자는 C0 LCD에 맞춰 선명하게 그립니다. 시스템 앱, 플러그인 앱, 앱 이름, 카테고리 폴더까지 모두 번역되어 있습니다.
- **125 kHz RFID**(외부 리더 사용): USB로 연결한 Chameleon Ultra(USB-C를 Host 모드로. 읽기, 에뮬레이션, T5577 쓰기 — 쓰기는 펌웨어 2.2 이상), 또는 RDM6300 같은 UART 리더(EM4100 읽기만. TX를 원하는 EXT 핀에 연결하고 설정 → Cap 핀에서 그 핀을 고릅니다. 5 V 모듈은 분압 회로가 필요합니다). 리더가 없으면 앱은 무엇을 연결해야 하는지만 보여 줍니다. 앱 팩의 125 kHz 앱도 포함됩니다.

## 하드웨어

- 기본 Linux 이미지가 설치된 M5Stack Cardputer Zero(C0).
- Sub-GHz와 NFC에는 **Cap CC1101** 모듈(CC1101 + ST25R3916)이 필요합니다. 없으면 Sub-GHz와 NFC는 "모듈 없음" 화면을 보여 주고 나머지 기능은 정상 동작합니다. Cap은 전원을 끈 상태에서 교체하세요.
- 같은 칩(CC1101 / ST25R3916)을 쓰는 3.3V 로직의 타사 Cap도 쓸 수 있습니다. 처음 실행할 때 어떤 Cap인지 고르고, 핀은 **설정 → Cap 핀**에서 정합니다. 고르기 전에는 Cap에 전원을 넣지 않고 어떤 핀도 구동하지 않습니다. 핀 중복, 구동 전 충돌(보드가 핀을 반대 레벨로 잡고 있는지), 전원 후 칩 ID를 확인하고, 응답하지 않는 무선은 끕니다. 전압은 소프트웨어로 잴 수 없으니 배선과 로직 레벨은 미리 확인하세요.

## 설치

[Releases](https://github.com/doskey/PocketRF/releases) 페이지에서 `pocketrf_<version>_arm64.deb`를 내려받아 C0에 복사한 뒤 다음을 실행합니다:

    sha256sum -c pocketrf_*_arm64.deb.sha256   # 선택 사항: 무결성 확인
    sudo apt install ./pocketrf_*_arm64.deb

그러면 APPLaunch에 PocketRF가 나타납니다. SPI, GPIO, LIRC, USB 가젯, BlueZ를 사용하기 때문에 패키지는 런처가 PocketRF를 root로 실행할 수 있도록 sudoers 규칙을 설치합니다. 데이터(Flipper SD 카드)는 실행한 사용자의 `~/.pocketrf/sd`에 저장됩니다.

제거하려면 먼저 PocketRF를 종료한 다음 `sudo apt remove pocketrf`를 실행하세요(패키지 이름은 모두 소문자입니다. apt는 대소문자를 구분합니다). `~/.pocketrf`의 데이터는 남아 있으므로, 완전히 지우려면 이 폴더도 삭제하세요.

## 키 조작

| 키 | 메뉴와 앱 | 문자·16진수 입력 화면 |
|---|---|---|
| F / X / Z / C (또는 Fn + F/X/Z/C 화살표 키) | 위 / 아래 / 왼쪽 / 오른쪽 | F/X/Z/C는 글자 입력, 화살표 키로 커서 이동(위 = 처음, 아래 = 끝) |
| Enter | OK | 저장 |
| Space | 뒤로 | 공백 입력 |
| Backspace | 뒤로 | 커서 앞 글자 또는 선택 영역 삭제 |
| 영문자, 숫자 | | 입력란에 입력. Shift / Caps Lock으로 대소문자 |
| Shift + 화살표, Ctrl+A | | 텍스트 선택. 입력하거나 Backspace로 바꾸기 |
| Esc | "Esc를 5초 누르면 종료" 표시 | 뒤로(취소) |
| Esc 5초 길게 | PocketRF 종료 | PocketRF 종료 |
| Ctrl+Q | PocketRF 종료 | PocketRF 종료 |

같은 설명은 기기의 설정 → 도움말에도 있습니다.

## 언어

설정 → 언어에서 UI 전체를 English(기본), 简体中文, 繁體中文, 日本語, 한국어, Español, Português, Deutsch, Русский 중에서 바꿀 수 있습니다. 선택은 `~/.pocketrf/language`에 저장됩니다. 파일 이름과 입력한 글자는 번역되지 않으며, 게임 이름, 브랜드 이름, 프로토콜 이름은 영어로 남겨 둡니다. 번역 개선은 `i18n/ko.po`(플러그인 앱은 `i18n/packs/ko.po`)에 대한 Pull Request로 환영합니다.

## 기여하기

Issue와 Pull Request를 환영합니다. [CONTRIBUTING.md](CONTRIBUTING.md)를 참고하세요.

## 라이선스

PocketRF는 GNU General Public License v3.0([LICENSE](LICENSE))을 따르는 자유 소프트웨어로, 기반이 된 Flipper Zero 펌웨어와 같은 라이선스입니다. 서드파티 구성 요소와 그 라이선스는 [NOTICE](NOTICE)에 있습니다.

## 만든 사람

PocketRF는 **doskey**([doskey.net](https://doskey.net))가 만들었습니다. 앱 자체는 Flipper Devices Inc.와 Flipper Zero 펌웨어 기여자들의 작업입니다.
