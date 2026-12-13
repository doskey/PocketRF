<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">Flipper-Zero-Apps auf deinem Cardputer Zero.</h3>

<p align="center">
  Die Sub-GHz-, NFC-, Infrarot-, iButton-, Bad-USB-, U2F-, GPIO- und Bluetooth-Tools der Flipper-Zero-Firmware (Unleashed)<br>und rund 280 Community-Apps, nativ auf dem M5Stack Cardputer Zero.
</p>

<p align="center">
  <a href="#installation">Installation</a> ·
  <a href="#funktionen">Funktionen</a> ·
  <a href="#hardware">Hardware</a> ·
  <a href="#tasten">Tasten</a> ·
  <a href="#haftungsausschluss">Haftungsausschluss</a> ·
  <a href="CONTRIBUTING.md">Mitmachen</a>
  <br>
  <a href="README.md">English</a> ·
  <a href="README.zh-CN.md">简体中文</a> ·
  <a href="README.zh-TW.md">繁體中文</a> ·
  <a href="README.ja.md">日本語</a> ·
  <a href="README.ko.md">한국어</a> ·
  <a href="README.es.md">Español</a> ·
  <a href="README.pt.md">Português</a> ·
  Deutsch ·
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

## Über PocketRF

PocketRF bringt die Anwendungen der Flipper-Zero-Firmware auf den M5Stack Cardputer Zero (C0, Raspberry Pi CM0, aarch64-Linux): Sub-GHz, NFC, Infrarot, iButton, Bad USB, U2F, GPIO, Bluetooth-Fernbedienung, JavaScript und mehr, mit einer Oberfläche in neun Sprachen (Englisch, vereinfachtes und traditionelles Chinesisch, Japanisch, Koreanisch, Spanisch, Portugiesisch, Deutsch, Russisch). Seit 0.2.0 wird es aus der [Unleashed-Firmware](https://github.com/DarkFlippers/unleashed-firmware) (`unlshd-097`, Git-Submodul) mit einigen kleinen Patches und einer Linux-Hardwareschicht gebaut und liefert die Community-Apps von [all-the-plugins](https://github.com/xMasterX/all-the-plugins) als Plugins mit.

PocketRF ist ein unabhängiges Projekt. Es steht in keiner Verbindung zu Flipper Devices Inc. oder M5Stack und wird von ihnen weder unterstützt noch gesponsert. „Flipper“ und „Flipper Zero“ sind Marken von Flipper Devices Inc.; sie werden hier nur genannt, um die Herkunft der Anwendungen anzugeben.

Informationen für Entwickler (Bauen, App-Pakete, Umgebungsvariablen usw.) stehen in der [englischen README](README.md).

## Haftungsausschluss

PocketRF dient zum Lernen und zum Testen von Geräten, die dir gehören oder die du testen darfst. Beachte die Funk-, NFC- und Infrarotgesetze deines Landes und stelle vor dem Senden sicher, dass du auf der Frequenz senden darfst. Nutze es nicht für unbefugten Zugriff oder um Geräte anderer zu stören. Es wird ohne jede Gewährleistung bereitgestellt (Abschnitte 15 und 16 der GPLv3); die Nutzung erfolgt auf eigenes Risiko.

## Funktionen

- **Sub-GHz** (Cap CC1101): gängige Fernbedienungen empfangen, speichern, erneut senden und analysieren, Frequenzanalysator. Standardmäßig ohne Regionsbeschränkung (`POCKETRF_REGION` schränkt ein).
- **NFC** (ST25R3916 auf dem Cap): alle Protokolle lesen, die die Firmware kennt, und Karten emulieren, auch MIFARE Classic und ISO15693/SLIX.
- **Infrarot**, **iButton**, **GPIO / UART-Brücke / I2C**.
- **Bad USB, U2F, USB-Seriell und USB-Fernbedienung** über den USB-C-Anschluss (Gerätemodus).
- **Bluetooth**: Flipper-App fürs Handy, Bluetooth-Fernbedienung, BadUSB über BLE.
- Mitgelieferte Firmware-Apps (Snake, JavaScript …), Töne über den C0-Lautsprecher, die C0-Tastatur zum Navigieren und Tippen.
- **App-Pakete**: rund 280 Community-Apps (Spiele, Werkzeuge, Infrarot-Fernbedienungen, Sub-GHz- und NFC-Tools) im Apps-Menü, als Plugins geladen.
- **Sprachen**: Englisch, vereinfachtes Chinesisch, traditionelles Chinesisch, Japanisch, Koreanisch, Spanisch, Portugiesisch, Deutsch und Russisch (Einstellungen > Sprache). Umlaute, ß und Kyrillisch erscheinen im Stil der Flipper-Schriften. System-Apps, Plugin-Apps, App-Namen und Kategorieordner sind übersetzt.
- **125-kHz-RFID** über einen externen Leser: Chameleon Ultra per USB
  (USB-C im Host-Modus; lesen, emulieren, T5577 schreiben ab Firmware 2.2) oder
  ein UART-Leser wie RDM6300 (nur EM4100 lesen; TX an einen frei wählbaren
  EXT-Pin, unter Einstellungen → Cap-Pins einstellen; 5-V-Module brauchen
  einen Spannungsteiler). Ohne Leser zeigt die App nur, was anzuschließen
  ist. Die 125-kHz-Apps aus den App-Paketen sind ebenfalls dabei.

## Hardware

- M5Stack Cardputer Zero (C0) mit dem mitgelieferten Linux-Image.
- Für Sub-GHz und NFC: das **Cap CC1101**-Modul (CC1101 + ST25R3916). Ohne Modul zeigen Sub-GHz und NFC ihren „Kein Modul“-Bildschirm, alles andere funktioniert. Caps nur im ausgeschalteten Zustand wechseln.
- Auch eine Fremd-Cap mit denselben Chips (CC1101 / ST25R3916) und 3.3V-Logik geht. Beim ersten Start wählst du, welche Cap steckt; die Pins stellst du unter **Einstellungen → Cap-Pins** ein. Bis dahin bekommt die Cap keinen Strom und kein Pin wird getrieben. PocketRF lehnt doppelt belegte Pins ab, prüft vor dem Treiben eines Pins, ob die Platine ihn auf den anderen Pegel zieht, prüft nach dem Einschalten die Chip-IDs und schaltet ein Funkteil ab, das nicht antwortet. Spannungen kann Software nicht messen: Verdrahtung und Logikpegel vorher prüfen.

## Installation

Lade `pocketrf_<Version>_arm64.deb` von der [Releases](https://github.com/doskey/PocketRF/releases)-Seite, kopiere es auf den C0 und führe aus:

    sha256sum -c pocketrf_*_arm64.deb.sha256   # optionale Prüfung
    sudo apt install ./pocketrf_*_arm64.deb

Danach erscheint PocketRF in APPLaunch. Es braucht SPI, GPIO, LIRC, das USB-Gadget und BlueZ, deshalb installiert das Paket eine sudoers-Regel, mit der der Launcher es als root startet. Die Daten (die Flipper-SD-Karte) liegen in `~/.pocketrf/sd` des Benutzers, der es startet.

Zum Deinstallieren zuerst PocketRF beenden, dann `sudo apt remove pocketrf` ausführen (der Paketname ist kleingeschrieben: apt unterscheidet Groß- und Kleinschreibung). Deine Daten in `~/.pocketrf` bleiben erhalten; lösche auch diesen Ordner, um alles zu entfernen.

## Tasten

| Taste | In Menüs und Apps | In Text- und Hex-Eingaben |
|---|---|---|
| F / X / Z / C (oder Fn + F/X/Z/C, die Pfeiltasten) | Hoch / Runter / Links / Rechts | F/X/Z/C tippen Buchstaben; die Pfeiltasten bewegen den Cursor (Hoch = Anfang, Runter = Ende) |
| Enter | OK | Speichern |
| Leertaste | Zurück | Tippt ein Leerzeichen |
| Rücktaste | Zurück | Löscht vor dem Cursor oder die Auswahl |
| Buchstaben, Ziffern | | Tippen ins Feld; Shift / Feststelltaste wählen Groß-/Kleinschreibung |
| Shift + Pfeile, Strg+A | | Text markieren; Tippen oder Rücktaste ersetzt ihn |
| Esc | Zeigt „Esc 5 s halten zum Beenden“ | Zurück (abbrechen) |
| Esc 5 s gehalten | Beendet PocketRF | Beendet PocketRF |
| Strg+Q | Beendet PocketRF | Beendet PocketRF |

Dieselbe Hilfe steht auf dem Gerät unter Einstellungen > Hilfe.

## Sprache

Unter Einstellungen > Sprache wechselst du die ganze Oberfläche zwischen English (Standard), 简体中文, 繁體中文, 日本語, 한국어, Español, Português, Deutsch und Русский; die Wahl wird in `~/.pocketrf/language` gespeichert. Dateinamen und eingetippter Text werden nie übersetzt, Spiele-, Marken- und Protokollnamen bleiben englisch. Verbesserungen der Übersetzung sind als Pull Request für `i18n/de.po` (Plugin-Apps: `i18n/packs/de.po`) willkommen.

## Mitmachen

Issues und Pull Requests sind willkommen; siehe [CONTRIBUTING.md](CONTRIBUTING.md).

## Lizenz

PocketRF ist freie Software unter der GNU General Public License v3.0 ([LICENSE](LICENSE)), derselben Lizenz wie die Flipper-Zero-Firmware, auf der es aufbaut. Fremdbestandteile und ihre Lizenzen stehen in [NOTICE](NOTICE).

## Autor

PocketRF wird von **doskey** ([doskey.net](https://doskey.net)) entwickelt. Die Anwendungen stammen von Flipper Devices Inc. und den Mitwirkenden der Flipper-Zero-Firmware.
