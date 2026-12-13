<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">Las apps de Flipper Zero, en tu Cardputer Zero.</h3>

<p align="center">
  Las herramientas Sub-GHz, NFC, infrarrojos, iButton, Bad USB, U2F, GPIO y Bluetooth del firmware de Flipper Zero (Unleashed)<br>y unas 280 apps de la comunidad, funcionando de forma nativa en el M5Stack Cardputer Zero.
</p>

<p align="center">
  <a href="#instalación">Instalación</a> ·
  <a href="#funciones">Funciones</a> ·
  <a href="#hardware">Hardware</a> ·
  <a href="#teclas">Teclas</a> ·
  <a href="#aviso-legal">Aviso legal</a> ·
  <a href="CONTRIBUTING.md">Contribuir</a>
  <br>
  <a href="README.md">English</a> ·
  <a href="README.zh-CN.md">简体中文</a> ·
  <a href="README.zh-TW.md">繁體中文</a> ·
  <a href="README.ja.md">日本語</a> ·
  <a href="README.ko.md">한국어</a> ·
  Español ·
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

## Acerca de

PocketRF lleva las aplicaciones del firmware de Flipper Zero al M5Stack Cardputer Zero (C0, Raspberry Pi CM0, Linux aarch64): Sub-GHz, NFC, infrarrojos, iButton, Bad USB, U2F, GPIO, mando Bluetooth, JavaScript y más, con la interfaz en nueve idiomas (inglés, chino simplificado y tradicional, japonés, coreano, español, portugués, alemán y ruso). Desde la 0.2.0 se compila a partir del [firmware Unleashed](https://github.com/DarkFlippers/unleashed-firmware) (`unlshd-097`, submódulo de git) con unos pocos parches y una capa de hardware para Linux, e incluye como plugins las apps de la comunidad de [all-the-plugins](https://github.com/xMasterX/all-the-plugins).

PocketRF es un proyecto independiente. No está afiliado a Flipper Devices Inc. ni a M5Stack, ni cuenta con su aval o patrocinio. «Flipper» y «Flipper Zero» son marcas de Flipper Devices Inc.; aquí solo se usan para indicar de dónde vienen las aplicaciones.

La información para desarrolladores (compilación, paquetes de apps, variables de entorno, etc.) está en el [README en inglés](README.md).

## Aviso legal

PocketRF sirve para aprender y para probar equipos que te pertenecen o que tienes permiso para probar. Respeta las leyes de radio, NFC e infrarrojos de tu país y asegúrate de que puedes transmitir en una frecuencia antes de hacerlo. No lo uses para acceder sin permiso a nada ni para interferir con dispositivos ajenos. Se ofrece tal cual, sin ninguna garantía (secciones 15 y 16 de la GPLv3); lo usas bajo tu propia responsabilidad.

## Funciones

- **Sub-GHz** (Cap CC1101): leer, guardar, reenviar y analizar mandos habituales, analizador de frecuencias. Sin restricción regional por defecto (`POCKETRF_REGION` la activa).
- **NFC** (ST25R3916 del Cap): leer todos los protocolos que admite el firmware y emular tarjetas, incluidas MIFARE Classic e ISO15693/SLIX.
- **Infrarrojos**, **iButton**, **GPIO / puente UART / I2C**.
- **Bad USB, U2F, serie USB y mando USB** por el puerto USB-C (modo dispositivo).
- **Bluetooth**: app móvil de Flipper, mando Bluetooth, BadUSB por BLE.
- Apps incluidas en el firmware (Snake, JavaScript…), sonido por el altavoz del C0, teclado del C0 para navegar y escribir.
- **Paquetes de apps**: unas 280 apps de la comunidad (juegos, utilidades, mandos de infrarrojos, herramientas Sub-GHz y NFC) en el menú Apps, cargadas como plugins.
- **Idiomas**: inglés, chino simplificado, chino tradicional, japonés, coreano, español, portugués, alemán y ruso (Ajustes > Idioma). Las letras con tilde y el cirílico usan el estilo de las fuentes de Flipper. Están traducidas las apps del sistema, las apps de plugins, los nombres de las apps y las carpetas de categorías.
- **RFID de 125 kHz** con un lector externo: Chameleon Ultra por USB (USB-C
  en modo Host; leer, emular y escribir T5577 con firmware 2.2 o superior) o un
  lector UART como el RDM6300 (solo leer EM4100; TX a cualquier pin EXT, se
  elige en Ajustes → Pines Cap; los módulos de 5 V necesitan un divisor). Sin
  lector, la app solo indica qué conectar. También se incluyen las apps de
  125 kHz de los paquetes de apps.

## Hardware

- M5Stack Cardputer Zero (C0) con su imagen Linux de fábrica.
- Para Sub-GHz y NFC: el módulo **Cap CC1101** (CC1101 + ST25R3916). Sin él, Sub-GHz y NFC muestran su pantalla de «sin módulo» y el resto funciona. Cambia el Cap con el equipo apagado.
- También sirve un Cap de terceros con los mismos chips (CC1101 / ST25R3916) y lógica de 3.3V. En el primer arranque eliges qué Cap tienes y los pines se configuran en **Ajustes → Pines Cap**. Hasta entonces el Cap no recibe alimentación y no se maneja ningún pin. PocketRF rechaza pines repetidos, comprueba antes de manejar un pin que la placa no lo tenga fijado al nivel contrario, verifica los ID de los chips tras encenderlo y apaga la radio que no responde. El software no puede medir tensiones: revisa el cableado y el nivel lógico antes.

## Instalación

Descarga `pocketrf_<versión>_arm64.deb` de la página de [Releases](https://github.com/doskey/PocketRF/releases), cópialo al C0 y ejecuta:

    sha256sum -c pocketrf_*_arm64.deb.sha256   # comprobación opcional
    sudo apt install ./pocketrf_*_arm64.deb

PocketRF aparece entonces en APPLaunch. Necesita SPI, GPIO, LIRC, el gadget USB y BlueZ, así que el paquete instala una regla de sudoers que permite al lanzador iniciarlo como root. Los datos (la tarjeta SD de Flipper) se guardan en `~/.pocketrf/sd` del usuario que lo inicia.

Para desinstalar, cierra antes PocketRF y ejecuta `sudo apt remove pocketrf` (el nombre del paquete va en minúsculas: apt distingue mayúsculas). Tus datos en `~/.pocketrf` se conservan; borra también esa carpeta para eliminarlo todo.

## Teclas

| Tecla | En menús y apps | En pantallas de texto y hexadecimal |
|---|---|---|
| F / X / Z / C (o Fn + F/X/Z/C, las flechas) | Arriba / Abajo / Izquierda / Derecha | F/X/Z/C escriben letras; las flechas mueven el cursor (Arriba = inicio, Abajo = final) |
| Enter | OK | Guardar |
| Espacio | Atrás | Escribe un espacio |
| Retroceso | Atrás | Borra antes del cursor o la selección |
| Letras, dígitos | | Escriben en el campo; Shift / Bloq Mayús eligen mayúsculas |
| Shift + flechas, Ctrl+A | | Seleccionan texto; escribir o Retroceso lo sustituye |
| Esc | Muestra «Mantén Esc 5 s para salir» | Atrás (cancelar) |
| Esc mantenido 5 s | Sale de PocketRF | Sale de PocketRF |
| Ctrl+Q | Sale de PocketRF | Sale de PocketRF |

La misma ayuda está en Ajustes > Ayuda en el dispositivo.

## Idioma

En Ajustes > Idioma puedes cambiar toda la interfaz entre English (predeterminado), 简体中文, 繁體中文, 日本語, 한국어, Español, Português, Deutsch y Русский; la elección se guarda en `~/.pocketrf/language`. Los nombres de archivo y el texto que escribes nunca se traducen, y los nombres de juegos, marcas y protocolos se dejan en inglés. Se agradecen mejoras de la traducción como Pull Request a `i18n/es.po` (apps de plugins: `i18n/packs/es.po`).

## Contribuir

Issues y Pull Requests son bienvenidos; consulta [CONTRIBUTING.md](CONTRIBUTING.md).

## Licencia

PocketRF es software libre bajo la GNU General Public License v3.0 ([LICENSE](LICENSE)), la misma licencia que el firmware de Flipper Zero del que parte. Las partes de terceros y sus licencias están en [NOTICE](NOTICE).

## Autor

PocketRF lo hace **doskey** ([doskey.net](https://doskey.net)). Las aplicaciones son obra de Flipper Devices Inc. y de los colaboradores del firmware de Flipper Zero.
