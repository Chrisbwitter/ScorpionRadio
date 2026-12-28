# Scorpion Radio

![Scorpion Technologies logo](extras/Logo/logo.jpg)

A touchscreen internet radio for ESP32-S3 display boards, by Scorpion Technologies.

## Pick your version

| Screen | Board | Sketch | Setup guide |
| --- | --- | --- | --- |
| 2.8" (240x320) | LCDWiki ES3C28P | [`ScorpionRadio_28`](ScorpionRadio_28) | [2.8" guide](ScorpionRadio_28/README.md) |
| 3.5" (320x480) | LCDWiki ES3C35P | [`ScorpionRadio_35`](ScorpionRadio_35) | [3.5" guide](ScorpionRadio_35/README.md) |

The two boards use different screens and pins, so use the sketch that matches yours.

## What you need

> **No memory card needed.** The radio stores its settings, logo, sound and stations in the board's own memory.

| 3.5" board, front | 3.5" board, back | Speaker |
| --- | --- | --- |
| <img src="docs/images/board-3.5-front.jpg" alt="Front of the 3.5 inch board, showing the screen" width="220"> | <img src="docs/images/board-3.5-back.jpg" alt="Back of the 3.5 inch board, showing its connectors" width="220"> | <img src="docs/images/speaker.jpg" alt="Small speaker with a 2-pin plug" width="180"> |

- One of the two boards above, and a small speaker with a 2-pin 1.25 mm plug
- A USB-C cable that carries data
- **Optional:** two add-on boards for [Bluetooth headphones](docs/BLUETOOTH.md) (2.8" version only)
- **Optional:** the [start-up logo and sound files](docs/LOGO_AND_SOUND.md)

### Extra boards for Bluetooth headphones (optional, 2.8" version only)

| | Front | Back |
| --- | --- | --- |
| **KCX_BT_EMITTER V1.7** | <img src="docs/images/kcx-front.jpg" alt="Front of the KCX_BT_EMITTER Bluetooth board" width="330"> | <img src="docs/images/kcx-back.jpg" alt="Back of the KCX_BT_EMITTER V1.7, showing the pin names" width="330"> |
| **PCM5102 DAC** | <img src="docs/images/pcm5102-front.jpg" alt="Front of the PCM5102 audio board" width="330"> | <img src="docs/images/pcm5102-back.jpg" alt="Back of the PCM5102 audio board, showing the pin names" width="330"> |

**Bluetooth antenna**, which clips onto the KCX board:

<img src="docs/images/kcx-antenna.jpg" alt="Clip-on antenna for the KCX Bluetooth board" width="600">

See the [Bluetooth parts and wiring guide](docs/BLUETOOTH.md) for how to connect them.

## Install

- **Easiest:** [flash the ready-made firmware](docs/FLASHING.md) from your browser. No Arduino IDE needed. The files are on the [releases page](https://github.com/Chrisbwitter/ScorpionRadio/releases/latest).
- **To change the code:** follow the setup guide for your board above.

## Features

- 22 themes with their own backgrounds, including classic radios, tape decks and record players
- Built-in UK station list, plus station lists for 61 countries
- Pause live radio for up to about 3 minutes, and skip back or forward 15 seconds
- Charging detection, with the option to turn the screen off while charging
- Lock screen, and a rotate button for portrait or landscape
- Optional Bluetooth headphones on the 2.8" version, using two add-on boards
- No memory card needed
- On-screen Wi-Fi setup that remembers up to 5 networks
- Upload your own logo, start-up sound and station list from your phone

## Guides

- [How to use the radio](docs/USING.md)
- [Bluetooth headphones: parts and wiring](docs/BLUETOOTH.md) (2.8" version)
- [Start-up logo and sound: install ours or make your own](docs/LOGO_AND_SOUND.md)
- [Customising the logo, sound and stations](docs/CUSTOMISING.md)
- [Troubleshooting](docs/TROUBLESHOOTING.md)

## Libraries

- [LovyanGFX](https://github.com/lovyan03/LovyanGFX)
- [ESP32-audioI2S](https://github.com/schreibfaul1/ESP32-audioI2S), version 3.x or newer

Station streams are run by third parties, so addresses can change or stop working.

Country station lists come from [Radio Browser](https://www.radio-browser.info/).

## Made with the help of AI

Scorpion Radio and all the ideas behind it are by Scorpion Technologies. The code and guides were made with the help of Claude, Anthropic's AI assistant, and the radio was built and tested by Scorpion Technologies.

## Licence

Copyright (C) 2026 Scorpion Technologies.

The code is licensed under the [GNU General Public License v3.0](LICENSE). You can use, change and share it, but if you share your version you must provide its source code under the same licence. It comes with no warranty.

The ready-made firmware includes ESP32-audioI2S (GPL v3), LovyanGFX and the Arduino core for ESP32, each under its own licence.
