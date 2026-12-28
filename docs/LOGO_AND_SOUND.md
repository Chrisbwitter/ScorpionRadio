# Start-up logo and sound

The radio can show a logo and play a sound when it starts. Use the Scorpion Technologies files included here, or make your own.

![Scorpion Technologies start-up logo](../extras/Logo/logo.jpg)

## Get the included files

The files are in [`extras/Logo`](../extras/Logo):

- `logo.jpg`: the start-up logo
- `logo.wav`: the start-up sound

On the repository's main page, choose **Code > Download ZIP**, unzip it and open `extras`, then `Logo`.

If you do not install these files, the radio uses its built-in logo and chime.

## Install them

### From a phone or computer (both versions)

1. Connect the radio to Wi-Fi.
2. Connect your phone or computer to the same Wi-Fi.
3. Tap **MENU** on the radio. Its IP address is at the bottom of the screen, for example `http://192.168.1.50`.
4. Type the address shown on **your** radio into your browser, including `http://`. The upload page opens.
5. Under **Start-up logo**, choose `logo.jpg` and tap **Upload logo**.
6. Under **Start-up sound**, choose `logo.wav` and tap **Upload sound**.
7. Restart the radio.

The files are saved inside the radio, so you only need to do this once.

### From an SD card (3.5" version only)

1. Use a card formatted as FAT32.
2. Copy the whole `Logo` folder to the top level of the card. It should look like this:

```text
SD card
└── Logo
    ├── logo.jpg
    └── logo.wav
```

3. Turn the radio off, insert the card and turn it back on. Leave the card in.

Files uploaded from a browser are used before files on the card. The 2.8" version does not read the logo or sound from an SD card.

## Make your own

### What the files need to be

| | Logo | Sound |
| --- | --- | --- |
| Format | JPG, saved as standard (baseline), **not progressive** | WAV, uncompressed 16-bit PCM |
| Will not work | PNG, GIF, WebP, progressive JPG | MP3, M4A, AAC |
| Name on an SD card | `logo.jpg` | `logo.wav` |
| Suggested settings | See the sizes below | Mono, 24000 Hz |
| Suggested length | | 2 to 5 seconds. The radio stops it at about 8 seconds |
| Suggested file size | Under 200 KB | Under 400 KB |

Files uploaded from a browser can have any name, as long as they end in `.jpg` or `.wav`.

### Logo sizes

| Radio | Upright | Sideways |
| --- | --- | --- |
| 2.8" | 240 x 320 pixels | 320 x 240 pixels |
| 3.5" | 320 x 480 pixels | 480 x 320 pixels |

Other sizes work too. The radio scales the picture to fit, keeps its shape and fills any gaps with black. The loading bar covers a small area near the bottom, so keep important details away from there.

Changing a file's name from `.png` to `.jpg` or `.mp3` to `.wav` does not convert it. Use one of the methods below.

### Make a logo with Paint (Windows)

1. Open your picture in Paint.
2. Choose **Resize**, then **Pixels**, and enter a size that fits your screen.
3. Choose **File > Save as > JPEG picture** and name it `logo.jpg`.

### Make a sound with Audacity (free)

1. Open your sound in [Audacity](https://www.audacityteam.org/) and trim it to a few seconds.
2. Choose **File > Export Audio**.
3. Set the format to **WAV**, channels to **Mono**, sample rate to **24000 Hz** and encoding to **Signed 16-bit PCM**.
4. Save it as `logo.wav`.

### Or use FFmpeg

This makes a logo for an upright 2.8" screen. For the 3.5" screen, change both `240:320` to `320:480`.

```text
ffmpeg -i my-picture.png -vf "scale=240:320:force_original_aspect_ratio=decrease,pad=240:320:(ow-iw)/2:(oh-ih)/2:black,format=yuvj420p" -frames:v 1 -update 1 -q:v 3 logo.jpg
```

This makes a sound of up to 5 seconds:

```text
ffmpeg -i my-sound.mp3 -t 5 -ac 1 -ar 24000 -c:a pcm_s16le logo.wav
```

## Go back to the built-in logo and chime

Open the upload address again and tap **Go back to built-in logo and chime**, then restart the radio. On the 3.5" version, also remove the `Logo` folder from the SD card.

## If it does not work

| Problem | Try this |
| --- | --- |
| The built-in logo still shows | Save the picture again as a standard JPG, not a progressive one |
| Black bars around the logo | Make the picture the exact size for your screen |
| The built-in chime still plays | Check that the sound was uploaded and is a real WAV file |
| The sound is cut off | Shorten it to under 8 seconds |
| The upload page will not open | Check both devices are on the same Wi-Fi, and use `http://`, not `https://` |
| "Couldn't save - memory full?" | Use smaller files |

Only use pictures and sounds you have permission to use, especially if you share your version.
