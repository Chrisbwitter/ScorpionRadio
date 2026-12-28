# Scorpion Radio: 2.8" version

For the **LCDWiki ES3C28P** board (ILI9341V display, FT6336G touch, ES8311 audio).

Just want to use the radio? [Flash the ready-made firmware](../docs/FLASHING.md) instead. The steps below are for building it yourself.

## What you need

- LCDWiki ES3C28P board
- Speaker, connected to the 2-pin "Horn" socket

  <img src="../docs/images/speaker.jpg" alt="Small speaker with a 2-pin plug" width="160">

- USB cable that carries data
- **No memory card needed**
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

You can calibrate again later from **MENU > Recalibrate touch**.

## Optional: Bluetooth headphones

You need two add-on boards: a **KCX_BT_EMITTER V1.7** and a **PCM5102 DAC**. See the [parts list and wiring guide](../docs/BLUETOOTH.md).

To add the start-up logo and sound, see [Start-up logo and sound](../docs/LOGO_AND_SOUND.md).

Next: [how to use the radio](../docs/USING.md)
