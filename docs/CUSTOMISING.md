# Customising the logo, sound and stations

## Upload from your phone

1. Connect your phone to the same Wi-Fi as the radio.
2. Open **MENU** on the radio and find the address at the bottom.
3. Type that address into your phone's browser.
4. Upload any of these files:

| File | What it changes |
| --- | --- |
| `.jpg` | Start-up logo. Progressive JPGs do not work |
| `.wav` | Start-up sound. Keep it short |
| `.txt` | Station list |

5. Restart the radio to see the changes.

The upload page has no password, so anyone on the same Wi-Fi can use it. Use the radio on a network you trust.

For sizes, formats and ready-made files, see [Start-up logo and sound](LOGO_AND_SOUND.md).

## Station list format

Put one station on each line, with the name and stream address separated by `|`:

```text
My Station|http://example.com/stream.mp3
Another Station|https://example.com/live
```

To change the list built into the sketch, edit `stations.h` and upload the sketch again.
