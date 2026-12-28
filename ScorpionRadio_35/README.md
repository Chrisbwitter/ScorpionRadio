# Scorpion Radio: 3.5" version

For the **LCDWiki ES3C35P** board (320x480 ST77922 display, ES8311 audio).

Just want to use the radio? [Flash the ready-made firmware](../docs/FLASHING.md) instead. The steps below are for building it yourself.

## What you need

- LCDWiki ES3C35P board
- Small speaker with a 2-pin 1.25 mm plug, for the **SPEAKER** socket
- USB cable that carries data
- **No memory card needed.** You can use one for the logo and sound, but you can also upload those from your phone
- Arduino IDE

| Front | Back | Speaker |
| --- | --- | --- |
| <img src="../docs/images/board-3.5-front.jpg" alt="Front of the 3.5 inch board, showing the screen" width="240"> | <img src="../docs/images/board-3.5-back.jpg" alt="Back of the 3.5 inch board, showing its connectors" width="240"> | <img src="../docs/images/speaker.jpg" alt="Small speaker with a 2-pin plug" width="190"> |

### Sockets on the back

| Label | Use |
| --- | --- |
| USB-C | Power and flashing |
| SPEAKER | Speaker |
| BAT | 3.7V lithium battery (optional). Check + and - against the board before connecting |
| microSD slot | Optional card for the start-up logo and sound |
| BOOT and RESET | Buttons used if the board is not found when flashing |

## Install

1. In the Arduino IDE, open **Boards Manager** and install **esp32 by Espressif Systems**.
2. In **Library Manager**, install **LovyanGFX**.
3. Install **ESP32-audioI2S** by schreibfaul1, version 3.x or newer.
4. Download this repository with **Code > Download ZIP** and unzip it.
5. Open `ScorpionRadio_35/ScorpionRadio_35.ino`. Keep all the files in that folder together.
6. Connect the board and choose its port under **Tools > Port**.
7. Set these options in the **Tools** menu:

| Setting | Value |
| --- | --- |
| Board | ESP32S3 Dev Module |
| Flash Size | 16MB |
| PSRAM | OPI PSRAM |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| USB CDC On Boot | Enabled |

8. Click **Upload**.

The partition scheme matters: the radio keeps its files in that part of the flash.

Comments at the top of the sketch mention copying `LGFX_ES3C35P.hpp` and `stations.h` from other projects. Both are already included here.

## First start

1. Wait for the start screen to finish.
2. Tap your Wi-Fi network, type the password and confirm.
3. The radio screen opens and starts playing.

If taps land on the opposite side of the screen, change `TOUCH_FLIP` to `1` near the top of the sketch and upload again.

## Optional: SD card

Copy the [`Logo`](../extras/Logo) folder onto the card to use its start screen and sound. See [Start-up logo and sound](../docs/LOGO_AND_SOUND.md) for the steps and how to make your own.

## Bluetooth

Bluetooth headphones are not supported on this board yet, because it does not have enough spare pins on its connectors. The [Bluetooth guide](../docs/BLUETOOTH.md#35-board) explains why.

Next: [how to use the radio](../docs/USING.md)
