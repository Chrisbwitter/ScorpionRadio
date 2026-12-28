# Scorpion Radio: 2.8" version

For the **LCDWiki ES3C28P** board (ILI9341V display, FT6336G touch, ES8311 audio).

## What you need

- LCDWiki ES3C28P board
- Speaker, connected to the 2-pin "Horn" socket
- USB cable that carries data
- Arduino IDE

## Install

1. In the Arduino IDE, open **Boards Manager** and install **esp32 by Espressif Systems**.
2. In **Library Manager**, install **LovyanGFX**.
3. Install **ESP32-audioI2S** by schreibfaul1, version 3.x or newer.
4. Download this repository with **Code > Download ZIP** and unzip it.
5. Open `ScorpionRadio_28/ScorpionRadio_28.ino`. Keep all the files in that folder together.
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

## First start

1. Wait for the start screen. To calibrate the touchscreen, hold your finger on the screen while it shows.
2. Tap your Wi-Fi network, type the password and confirm.
3. The radio screen opens and starts playing.

You can calibrate again later from **MENU > Recalibrate touch**. No SD card is needed.

## Optional: Bluetooth headphones

This needs a KCX_BT_EMITTER V1.7 module and a PCM5102 DAC. The sketch uses these ESP32-S3 pins:

| Sketch name | GPIO |
| --- | --- |
| `KCX_RX_PIN` (ESP32 receives) | 44 |
| `KCX_TX_PIN` (ESP32 sends) | 43 |
| `KCX_LINK` | 21 |
| `DAC2_BCK` | 2 |
| `DAC2_WS` | 3 |
| `DAC2_DIN` | 14 |

Put the headphones in pairing mode, then use **MENU > Bluetooth > Search**.

Next: [how to use the radio](../docs/USING.md)
