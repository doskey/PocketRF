<p align="center">
  <img src="docs/images/logo.png" alt="PocketRF" width="360">
</p>

<h3 align="center">Os apps do Flipper Zero, no seu Cardputer Zero.</h3>

<p align="center">
  As ferramentas Sub-GHz, NFC, infravermelho, iButton, Bad USB, U2F, GPIO e Bluetooth do firmware do Flipper Zero (Unleashed)<br>e cerca de 280 apps da comunidade, rodando nativamente no M5Stack Cardputer Zero.
</p>

<p align="center">
  <a href="#instalação">Instalação</a> ·
  <a href="#recursos">Recursos</a> ·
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
  <a href="README.es.md">Español</a> ·
  Português ·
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

## Sobre

O PocketRF leva os aplicativos do firmware do Flipper Zero para o M5Stack Cardputer Zero (C0, Raspberry Pi CM0, Linux aarch64): Sub-GHz, NFC, infravermelho, iButton, Bad USB, U2F, GPIO, controle Bluetooth, JavaScript e mais, com a interface em nove idiomas (inglês, chinês simplificado e tradicional, japonês, coreano, espanhol, português, alemão e russo). Desde a 0.2.0 ele é compilado a partir do [firmware Unleashed](https://github.com/DarkFlippers/unleashed-firmware) (`unlshd-097`, submódulo git) com alguns pequenos patches e uma camada de hardware para Linux, e traz como plugins os apps da comunidade do [all-the-plugins](https://github.com/xMasterX/all-the-plugins).

O PocketRF é um projeto independente. Não é afiliado à Flipper Devices Inc. nem à M5Stack, nem endossado ou patrocinado por elas. "Flipper" e "Flipper Zero" são marcas da Flipper Devices Inc.; aqui são usadas apenas para dizer de onde vêm os aplicativos.

As informações para desenvolvedores (compilação, pacotes de apps, variáveis de ambiente etc.) estão no [README em inglês](README.md).

## Aviso legal

O PocketRF serve para aprender e para testar equipamentos que são seus ou que você tem autorização para testar. Siga as leis de rádio, NFC e infravermelho do seu país e confirme que pode transmitir numa frequência antes de fazê-lo. Não use para acesso não autorizado a nada nem para interferir em dispositivos de outras pessoas. É fornecido como está, sem nenhuma garantia (seções 15 e 16 da GPLv3); o uso é por sua conta e risco.

## Recursos

- **Sub-GHz** (Cap CC1101): ler, salvar, reenviar e analisar controles comuns, analisador de frequência. Sem restrição regional por padrão (`POCKETRF_REGION` limita).
- **NFC** (ST25R3916 do Cap): ler todos os protocolos que o firmware suporta e emular cartões, incluindo MIFARE Classic e ISO15693/SLIX.
- **Infravermelho**, **iButton**, **GPIO / ponte UART / I2C**.
- **Bad USB, U2F, serial USB e controle USB** pela porta USB-C (modo dispositivo).
- **Bluetooth**: app móvel do Flipper, controle Bluetooth, BadUSB via BLE.
- Apps que vêm com o firmware (Snake, JavaScript…), sons no alto-falante do C0, teclado do C0 para navegar e digitar.
- **Pacotes de apps**: cerca de 280 apps da comunidade (jogos, utilitários, controles infravermelhos, ferramentas Sub-GHz e NFC) no menu Apps, carregados como plugins.
- **Idiomas**: inglês, chinês simplificado, chinês tradicional, japonês, coreano, espanhol, português, alemão e russo (Ajustes > Idioma). Letras acentuadas e cirílico usam o estilo das fontes do Flipper. Os apps do sistema, os apps de plugins, os nomes dos apps e as pastas de categoria estão traduzidos.
- **RFID de 125 kHz** com um leitor externo: Chameleon Ultra via USB (USB-C
  em modo Host; ler, emular e gravar T5577 com firmware 2.2 ou mais recente) ou
  um leitor UART como o RDM6300 (só ler EM4100; TX em qualquer pino EXT,
  escolhido em Configurações → Pinos Cap; módulos de 5 V precisam de divisor).
  Sem leitor, o app só indica o que conectar. Os apps de 125 kHz dos pacotes
  de apps também estão incluídos.

## Hardware

- M5Stack Cardputer Zero (C0) com a imagem Linux de fábrica.
- Para Sub-GHz e NFC: o módulo **Cap CC1101** (CC1101 + ST25R3916). Sem ele, Sub-GHz e NFC mostram a tela de "sem módulo" e o resto funciona. Troque o Cap com o aparelho desligado.
- Também funciona um Cap de terceiros com os mesmos chips (CC1101 / ST25R3916) e lógica de 3.3V. Na primeira execução você escolhe qual Cap está instalado e os pinos ficam em **Ajustes → Pinos Cap**. Até lá o Cap não é alimentado e nenhum pino é acionado. O PocketRF recusa pinos repetidos, verifica antes de acionar um pino se a placa não o prende no nível oposto, confere os IDs dos chips depois de ligar e desliga o rádio que não responde. O software não mede tensões: confira a fiação e o nível lógico antes.

## Instalação

Baixe `pocketrf_<versão>_arm64.deb` da página de [Releases](https://github.com/doskey/PocketRF/releases), copie para o C0 e execute:

    sha256sum -c pocketrf_*_arm64.deb.sha256   # verificação opcional
    sudo apt install ./pocketrf_*_arm64.deb

O PocketRF aparece então no APPLaunch. Ele precisa de SPI, GPIO, LIRC, do gadget USB e do BlueZ, por isso o pacote instala uma regra de sudoers que permite ao lançador iniciá-lo como root. Os dados (o cartão SD do Flipper) ficam em `~/.pocketrf/sd` do usuário que o iniciou.

Para desinstalar, feche o PocketRF primeiro e execute `sudo apt remove pocketrf` (o nome do pacote é todo em minúsculas: o apt diferencia maiúsculas). Seus dados em `~/.pocketrf` são mantidos; apague também essa pasta para remover tudo.

## Teclas

| Tecla | Em menus e apps | Em telas de texto e hexadecimal |
|---|---|---|
| F / X / Z / C (ou Fn + F/X/Z/C, as setas) | Cima / Baixo / Esquerda / Direita | F/X/Z/C digitam letras; as setas movem o cursor (Cima = início, Baixo = fim) |
| Enter | OK | Salvar |
| Espaço | Voltar | Digita um espaço |
| Backspace | Voltar | Apaga antes do cursor ou a seleção |
| Letras, dígitos | | Digitam no campo; Shift / Caps Lock escolhem maiúsculas |
| Shift + setas, Ctrl+A | | Selecionam texto; digitar ou Backspace substitui |
| Esc | Mostra "Segure Esc por 5 s para sair" | Voltar (cancelar) |
| Esc segurado 5 s | Sai do PocketRF | Sai do PocketRF |
| Ctrl+Q | Sai do PocketRF | Sai do PocketRF |

A mesma ajuda está em Ajustes > Ajuda no aparelho.

## Idioma

Em Ajustes > Idioma você troca toda a interface entre English (padrão), 简体中文, 繁體中文, 日本語, 한국어, Español, Português, Deutsch e Русский; a escolha fica salva em `~/.pocketrf/language`. Nomes de arquivo e o texto que você digita nunca são traduzidos, e nomes de jogos, marcas e protocolos ficam em inglês. Melhorias na tradução são bem-vindas como Pull Request em `i18n/pt.po` (apps de plugins: `i18n/packs/pt.po`).

## Contribuir

Issues e Pull Requests são bem-vindos; veja [CONTRIBUTING.md](CONTRIBUTING.md).

## Licença

O PocketRF é software livre sob a GNU General Public License v3.0 ([LICENSE](LICENSE)), a mesma licença do firmware do Flipper Zero em que se baseia. As partes de terceiros e suas licenças estão em [NOTICE](NOTICE).

## Autor

O PocketRF é feito por **doskey** ([doskey.net](https://doskey.net)). Os aplicativos são obra da Flipper Devices Inc. e dos colaboradores do firmware do Flipper Zero.
