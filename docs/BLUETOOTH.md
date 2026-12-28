# Bluetooth headphones: parts and wiring

The ESP32-S3 cannot send music to Bluetooth headphones by itself, so the radio uses two small add-on boards:

1. The **PCM5102** turns the radio's digital sound into a normal audio signal.
2. The **KCX_BT_EMITTER** sends that audio to your headphones.

| Radio | Bluetooth |
| --- | --- |
| 2.8" (ES3C28P) | Works with the wiring below |
| 3.5" (ES3C35P) | Not supported yet. See [3.5" board](#35-board) |

## Parts for the 2.8" radio

| Part | Notes |
| --- | --- |
| LCDWiki ES3C28P | The radio board |
| KCX_BT_EMITTER **V1.7** | Older versions use a different serial speed, so they will not work with this sketch as it is |
| PCM5102 or PCM5102A I2S DAC module | Often sold as GY-PCM5102 |
| Two 4-pin 1.25 mm connector leads | For the board's expansion and UART sockets |
| Thin hook-up wire and a soldering iron | |

### KCX_BT_EMITTER V1.7

| Front | Back, with pin names |
| --- | --- |
| <img src="images/kcx-front.jpg" alt="Front of the KCX_BT_EMITTER, showing the PAIR button and TX/RX pads" width="360"> | <img src="images/kcx-back.jpg" alt="Back of the KCX_BT_EMITTER V1.7, showing the pin names" width="360"> |

Yours may come with an antenna. Its small gold connector presses onto the round socket on the front of the board:

<img src="images/kcx-antenna.jpg" alt="Clip-on antenna for the KCX Bluetooth board" width="600">

The antenna next to the board:

<img src="images/kcx-aerial.jpg" alt="KCX_BT_EMITTER beside its clip-on antenna" width="600">

### PCM5102 DAC

| Front | Back, with pin names and solder pads |
| --- | --- |
| <img src="images/pcm5102-front.jpg" alt="Front of the PCM5102 DAC, showing the pins and headphone socket" width="360"> | <img src="images/pcm5102-back.jpg" alt="Back of the PCM5102 DAC, showing pin names and pads H1L to H4L" width="360"> |

## How it connects

```mermaid
flowchart LR
  R["2.8 inch radio board"] -- "GPIO 2, 3, 14: digital sound" --> D["PCM5102 DAC"]
  D -- "Left, right, audio ground" --> K["KCX_BT_EMITTER"]
  R <-- "GPIO 43, 44, 21: control" --> K
  K -. "Bluetooth" .-> H["Headphones"]
```

## Before you start

- Unplug USB **and** the battery before wiring.
- Go by the names printed on your boards, not by wire colour or position. Layouts vary between sellers.
- Find the 3.3V and ground pins with a multimeter before connecting power. Both add-on boards use 3.3V in this wiring. LCDWiki's page does not list the voltage or pin order of these sockets.

## 1. Radio board to PCM5102

| Radio board | PCM5102 | Purpose |
| --- | --- | --- |
| GPIO 2 | BCK | Bit clock |
| GPIO 3 | LCK (marked LRCK on the back) | Left/right clock |
| GPIO 14 | DIN | Sound data |
| 3.3V | VIN | Power |
| GND | GND | Ground |
| GND | SCK | Makes the module create its own master clock |

If the small SCK pads on the PCM5102 are already bridged, SCK is connected to ground and does not need a wire.

### PCM5102 solder pads

Check the four pads on the back. Without the right settings there may be no sound.

| Pad | Setting | Controls |
| --- | --- | --- |
| H1L (FLT) | L | Filter |
| H2L (DEMP) | L | De-emphasis off |
| H3L (XSMT) | **H** | Sound unmuted |
| H4L (FMT) | L | I2S format |

## 2. PCM5102 to KCX_BT_EMITTER

| PCM5102 line out | KCX_BT_EMITTER |
| --- | --- |
| LROUT (left) | AUDIO_L |
| ROUT (right) | AUDIO_R |
| AGND (audio ground) | AGND |

Keep these three wires short. Use AGND here, not the KCX power ground, to help avoid hum.

## 3. Radio board to KCX_BT_EMITTER

| Radio board | KCX_BT_EMITTER | Purpose |
| --- | --- | --- |
| GPIO 43 (TX) | RX | Commands to the module |
| GPIO 44 (RX) | TX | Replies from the module |
| GPIO 21 | LINK | Shows when headphones are connected |
| 3.3V | +5V (the power pin) | Power |
| GND | PGND | Power ground |

TX and RX cross over: TX on one board goes to RX on the other.

This is the wiring used on the original 2.8" radio. The KCX is powered from 3.3V, even though its power pin is marked **+5V**. Some sellers list 3.5V to 5V for this module, so if yours does not start or keeps cutting out, check its seller's instructions.

If you power the KCX from 5V instead, first check with a multimeter that its **TX** and **LINK** pins stay at or below 3.3V. ESP32-S3 pins are made for 3.3V, so use a level shifter on any wire that goes higher.

The KCX module can send or receive. For headphones it must be set to transmit (**TX**), using the pads marked **TX/RX** near the PAIR button. Check your seller's instructions for which way to set them.

## 4. Connect your headphones

1. Check the wiring for shorts, then power up the radio.
2. Open **MENU > Bluetooth**. It should say **Module: KCX found**.
3. Put your headphones in pairing mode.
4. Tap **Search**, then tap your headphones in the list.
5. Wait for **Headphones: CONNECTED**.
6. Tap **Spk ON** if you want to turn the radio's own speaker off.

**Forget** removes the saved headphones so you can pair different ones.

## If it does not work

| Problem | Check |
| --- | --- |
| Module: not found | Power, ground, and that TX and RX cross over. Check the module is V1.7 |
| No headphones in the list | They are in pairing mode, close by and not connected to a phone |
| Connected but silent | H3L is set to H, SCK goes to ground, and the audio wires are correct |
| Sound on one side only | The AUDIO_L and AUDIO_R wires |
| Hiss, hum or buzz | The PCM5102 GND goes back to the radio board's ground, its AGND goes to the KCX AGND, and the audio wires are short |
| Board will not upload over the UART socket | Unplug the KCX module, because it shares GPIO 43 and 44 |

## 3.5" board

Do not copy the 2.8" wiring to the 3.5" board. It already uses GPIO 2 and 3 for the SD card, 14 for the screen and 21 for sound.

As well as GPIO 43 and 44, this setup needs four free pins: three for the PCM5102 and one for LINK. LCDWiki lists only two spare expansion pins on this board, GPIO 45 and 46. Bluetooth is therefore switched off in that sketch (`BT_FITTED` is `0`) until there is a tested pin layout.

## Sources

- [LCDWiki 2.8" board](https://www.lcdwiki.com/2.8inch_ESP32-S3_Display) and [3.5" board](https://www.lcdwiki.com/3.5inch_ESP32-S3_Display)
- [KCX_BT_EMITTER V1.7 notes by Mark-MDO47](https://github.com/Mark-MDO47/BluetoothAudioTransmitter_KCX_BT_EMITTER/tree/KCX_BT_EMITTER_V1.7)
- [PCM5102 with ESP32 by Makerguides](https://www.makerguides.com/playing-audio-with-esp32-and-pcm5102/)
