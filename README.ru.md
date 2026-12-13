<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">Приложения Flipper Zero на вашем Cardputer Zero.</h3>

<p align="center">
  Инструменты Sub-GHz, NFC, ИК, iButton, Bad USB, U2F, GPIO и Bluetooth из прошивки Flipper Zero (Unleashed)<br>и около 280 приложений сообщества, работающие нативно на M5Stack Cardputer Zero.
</p>

<p align="center">
  <a href="#установка">Установка</a> ·
  <a href="#возможности">Возможности</a> ·
  <a href="#оборудование">Оборудование</a> ·
  <a href="#клавиши">Клавиши</a> ·
  <a href="#отказ-от-ответственности">Отказ от ответственности</a> ·
  <a href="CONTRIBUTING.md">Участие</a>
  <br>
  <a href="README.md">English</a> ·
  <a href="README.zh-CN.md">简体中文</a> ·
  <a href="README.zh-TW.md">繁體中文</a> ·
  <a href="README.ja.md">日本語</a> ·
  <a href="README.ko.md">한국어</a> ·
  <a href="README.es.md">Español</a> ·
  <a href="README.pt.md">Português</a> ·
  <a href="README.de.md">Deutsch</a> ·
  Русский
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

## О проекте

PocketRF переносит приложения прошивки Flipper Zero на M5Stack Cardputer Zero (C0, Raspberry Pi CM0, Linux aarch64): Sub-GHz, NFC, ИК, iButton, Bad USB, U2F, GPIO, Bluetooth-пульт, JavaScript и другое, с интерфейсом на девяти языках (английский, китайский упрощённый и традиционный, японский, корейский, испанский, португальский, немецкий, русский). Начиная с 0.2.0 он собирается из [прошивки Unleashed](https://github.com/DarkFlippers/unleashed-firmware) (`unlshd-097`, git-подмодуль) с небольшими патчами и слоем оборудования для Linux и включает приложения сообщества из [all-the-plugins](https://github.com/xMasterX/all-the-plugins) в виде плагинов.

PocketRF — независимый проект. Он не связан с Flipper Devices Inc. или M5Stack и не одобрен и не спонсируется ими. «Flipper» и «Flipper Zero» — товарные знаки Flipper Devices Inc.; здесь они используются только чтобы указать, откуда взяты приложения.

Информация для разработчиков (сборка, пакеты приложений, переменные окружения и т. д.) — в [английском README](README.md).

## Отказ от ответственности

PocketRF предназначен для обучения и для проверки оборудования, которое принадлежит вам или которое вам разрешено тестировать. Соблюдайте законы о радио, NFC и ИК в вашей стране и перед передачей убедитесь, что вам разрешено передавать на этой частоте. Не используйте его для несанкционированного доступа или для помех чужим устройствам. Программа предоставляется как есть, без каких-либо гарантий (разделы 15 и 16 GPLv3); вы используете её на свой риск.

## Возможности

- **Sub-GHz** (Cap CC1101): приём, сохранение, повтор и анализ распространённых пультов, анализатор частот. По умолчанию без региональных ограничений (`POCKETRF_REGION` их включает).
- **NFC** (ST25R3916 на Cap): чтение всех протоколов, которые знает прошивка, и эмуляция карт, включая MIFARE Classic и ISO15693/SLIX.
- **ИК-порт**, **iButton**, **GPIO / UART-мост / I2C**.
- **Bad USB, U2F, USB-последовательный порт и USB-пульт** через порт USB-C (режим устройства).
- **Bluetooth**: мобильное приложение Flipper, Bluetooth-пульт, BadUSB через BLE.
- Приложения из прошивки (Snake, JavaScript…), звук через динамик C0, клавиатура C0 для навигации и ввода текста.
- **Пакеты приложений**: около 280 приложений сообщества (игры, утилиты, ИК-пульты, инструменты Sub-GHz и NFC) в меню Apps, загружаются как плагины.
- **Языки**: английский, китайский упрощённый, китайский традиционный, японский, корейский, испанский, португальский, немецкий и русский (Настройки > Язык). Кириллица рисуется в стиле шрифтов Flipper. Переведены системные приложения, плагины, названия приложений и папки категорий.
- **RFID 125 кГц** через внешний ридер: Chameleon Ultra по USB (USB-C в
  режиме Host; чтение, эмуляция, запись T5577 с прошивкой 2.2 и новее) или
  UART-ридер вроде RDM6300 (только чтение EM4100; TX на любой пин EXT,
  выбирается в Настройки → Пины Cap; модулям на 5 В нужен делитель). Без
  ридера приложение лишь подсказывает, что подключить. Приложения 125 кГц из
  пакетов приложений тоже включены.

## Оборудование

- M5Stack Cardputer Zero (C0) со штатным образом Linux.
- Для Sub-GHz и NFC нужен модуль **Cap CC1101** (CC1101 + ST25R3916). Без него Sub-GHz и NFC показывают экран «нет модуля», остальное работает. Меняйте Cap только при выключенном устройстве.
- Подойдёт и сторонний Cap с теми же чипами (CC1101 / ST25R3916) и логикой 3.3В. При первом запуске вы выбираете, какой Cap стоит, а пины задаются в **Настройки → Пины Cap**. До этого на Cap не подаётся питание и ни один пин не управляется. PocketRF не даёт занять пин дважды, перед управлением пином проверяет, не держит ли его плата в противоположном уровне, после включения проверяет ID чипов и выключает радиочасть, которая не отвечает. Напряжение программа измерить не может: проверьте проводку и уровень логики заранее.

## Установка

Скачайте `pocketrf_<версия>_arm64.deb` со страницы [Releases](https://github.com/doskey/PocketRF/releases), скопируйте на C0 и выполните:

    sha256sum -c pocketrf_*_arm64.deb.sha256   # необязательная проверка
    sudo apt install ./pocketrf_*_arm64.deb

После этого PocketRF появится в APPLaunch. Ему нужны SPI, GPIO, LIRC, USB-гаджет и BlueZ, поэтому пакет устанавливает правило sudoers, позволяющее лаунчеру запускать его от root. Данные (SD-карта Flipper) хранятся в `~/.pocketrf/sd` пользователя, который его запустил.

Чтобы удалить, сначала закройте PocketRF, затем выполните `sudo apt remove pocketrf` (имя пакета строчными буквами: apt различает регистр). Данные в `~/.pocketrf` сохраняются; удалите и эту папку для полной очистки.

## Клавиши

| Клавиша | В меню и приложениях | На экранах ввода текста и HEX |
|---|---|---|
| F / X / Z / C (или Fn + F/X/Z/C, стрелки) | Вверх / Вниз / Влево / Вправо | F/X/Z/C вводят буквы; стрелки двигают курсор (Вверх = в начало, Вниз = в конец) |
| Enter | OK | Сохранить |
| Пробел | Назад | Вводит пробел |
| Backspace | Назад | Удаляет символ перед курсором или выделение |
| Буквы, цифры | | Вводят текст в поле; Shift / Caps Lock выбирают регистр |
| Shift + стрелки, Ctrl+A | | Выделяют текст; ввод или Backspace заменяют его |
| Esc | Показывает «Удерживайте Esc 5 с для выхода» | Назад (отмена) |
| Esc 5 с | Выход из PocketRF | Выход из PocketRF |
| Ctrl+Q | Выход из PocketRF | Выход из PocketRF |

Та же справка есть на устройстве в Настройки > Справка.

## Язык

В Настройки > Язык весь интерфейс переключается между English (по умолчанию), 简体中文, 繁體中文, 日本語, 한국어, Español, Português, Deutsch и Русский; выбор сохраняется в `~/.pocketrf/language`. Имена файлов и введённый текст никогда не переводятся, названия игр, брендов и протоколов остаются на английском. Улучшения перевода приветствуются в виде Pull Request к `i18n/ru.po` (плагины: `i18n/packs/ru.po`).

## Участие

Issue и Pull Request приветствуются; см. [CONTRIBUTING.md](CONTRIBUTING.md).

## Лицензия

PocketRF — свободное ПО под GNU General Public License v3.0 ([LICENSE](LICENSE)), той же лицензией, что и прошивка Flipper Zero, на которой он основан. Сторонние компоненты и их лицензии перечислены в [NOTICE](NOTICE).

## Автор

PocketRF делает **doskey** ([doskey.net](https://doskey.net)). Сами приложения — работа Flipper Devices Inc. и участников разработки прошивки Flipper Zero.
