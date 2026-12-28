# Troubleshooting

| Problem | Try this |
| --- | --- |
| The sketch does not build | Check that ESP32-audioI2S is version 3.x or newer and all files are in the sketch folder |
| The screen stays blank or garbled | Check that you used the sketch for your board |
| The radio restarts or files do not save | Check the PSRAM, Flash Size and Partition Scheme settings |
| Touch is out of line on the 2.8" board | Use **MENU > Recalibrate touch** |
| Touch is reversed on the 3.5" board | Set `TOUCH_FLIP` to `1` in the sketch |
| Wi-Fi will not connect | Check the password and use a 2.4 GHz network |
| A station does not play | Try another one. The stream may be offline or its address may have changed |
| Your logo does not show | Save it as a standard JPG, not a progressive one |

## Before giving the board away

Wi-Fi passwords are saved on the board, not in this code. In the Arduino IDE, set **Tools > Erase All Flash Before Sketch Upload** to **Enabled**, then upload the sketch again.
