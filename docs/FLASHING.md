# Flash the ready-made firmware

This is the easiest way to install Scorpion Radio. You do not need the Arduino IDE, any libraries or any board settings.

## 1. Download the right file

| Your board | File |
| --- | --- |
| 2.8" LCDWiki ES3C28P | [`ScorpionRadio_2.8inch.bin`](../firmware/ScorpionRadio_2.8inch.bin) |
| 3.5" LCDWiki ES3C35P | [`ScorpionRadio_3.5inch.bin`](../firmware/ScorpionRadio_3.5inch.bin) |

You can also get both files from the [releases page](https://github.com/Chrisbwitter/ScorpionRadio/releases/latest). If you use the links above, choose **Download raw file** on the page that opens. The files are for these boards only.

**Flashing clears the Wi-Fi details and settings saved on the radio.**

## 2. Flash it from your browser

Use Chrome or Edge on a computer. Other browsers and phones may not support this.

1. Connect the board with a USB cable that carries data.
2. Open [Espressif's web flasher](https://espressif.github.io/esptool-js/).
3. In the **Program** section, click **Connect** and choose the board's port.
4. Set **Flash Address** to `0x0`.
5. Choose the `.bin` file you downloaded.
6. Click **Program** and wait for it to finish. Do not unplug the board.
7. Press the board's reset button, or unplug it and plug it back in.

## Or use Espressif's Flash Download Tool (Windows)

1. Choose **ESP32-S3** as the chip type, **Develop** as the work mode and **USB** as the load mode.
2. Add the `.bin` file, tick its box and set its address to `0x0`.
3. Tick **DoNotChgBin** so the tool keeps the settings already in the file.
4. Choose the board's COM port and click **START**.

## Or use esptool

Replace `COM5` with your board's port, and use the file for your board:

```text
esptool --chip esp32s3 --port COM5 write-flash 0x0 ScorpionRadio_2.8inch.bin
```

## If the board is not found

1. Try another USB cable. Many only charge.
2. Close the Arduino IDE and anything else using the port.
3. Hold **BOOT**, press and release **RESET**, then let go of **BOOT**. Try connecting again.

## If the screen stays blank

- Check that you used the file for your board.
- Check that the address was `0x0`.
- Erase the flash with the same tool, then flash the file again. This also removes any logo, sound or station list you uploaded.

Next: choose your Wi-Fi on the screen, then see [how to use the radio](USING.md).
