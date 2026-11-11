# ESP32 Weather Station with Webcam Backgrounds

A touchscreen weather clock for a 2.8" ESP32 display board. It shows the local time, date, temperature, conditions, feels-like, humidity and wind for any city in the world, and uses a live webcam picture as the background for places that have one. Saved places can be selected with one tap or cycled automatically.

- Weather and city search from [Open-Meteo](https://open-meteo.com/) (free, no account or API key)
- Time from NTP, with the correct local time zone for whichever place is selected
- Webcam backgrounds refreshed every 5 minutes, darkened behind a translucent info panel so the text stays readable
- Saved places, including a mountain summit using weather for its elevation
- Optional automatic cycling through the saved places (Off, 1, 3, 5 or 10 minutes)
- Wi-Fi setup, city search and settings entirely on the touchscreen, no code changes needed
- microSD card support for caching camera pictures (optional but recommended)

Developed and tested on one ESP32-32E 2.8" display board. See [Hardware requirements](#hardware-requirements) for the exact parts and pin assignments, and expect to adjust touch calibration or the display driver on other boards.

## Contents

- [Hardware requirements](#hardware-requirements)
- [How it works](#how-it-works)
- [Installation](#installation)
- [First-time setup on the device](#first-time-setup-on-the-device)
- [Using the screen](#using-the-screen)
- [Configuration](#configuration)
- [Troubleshooting](#troubleshooting)
- [Security and privacy](#security-and-privacy)
- [Data sources and credits](#data-sources-and-credits)

## Hardware requirements

### Board

| Part | Requirement |
|---|---|
| Microcontroller | ESP32-WROOM-32E module (ESP32-D0WD-V3, dual-core 240 MHz, 2.4 GHz Wi-Fi) |
| Flash | 4 MB (the project uses the `no_ota.csv` partition table) |
| RAM | Standard ESP32 SRAM. **No PSRAM is needed or used.** About 100 KB is the largest free block, which shapes the design (see [How it works](#how-it-works)). |
| Display | 2.8" 320x240 SPI TFT. ILI9341 driver by default; ST7789 supported with a build flag. |
| Touch | XPT2046 resistive touch controller (separate pins from the display) |
| Storage (optional) | microSD slot with a **FAT32** card, 32 GB or smaller recommended |
| USB | USB-serial bridge on the board; a USB **data** cable (many cables are charge-only) |

Other things you need:

- A **2.4 GHz** Wi-Fi network. The ESP32 cannot join 5 GHz-only networks.
- A computer to build and flash from (Linux, Raspberry Pi, macOS or Windows) with Python 3.

### Pin assignments

Defined at the top of `src/ESP32_32E_Weather_Station.ino`. These match the common 2.8" ESP32-32E / ESP32-2432S028-style boards; check your board's documentation if you use another.

| Function | Pins |
|---|---|
| Display (SPI, HSPI) | CS 15, DC 2, SCK 14, MOSI 13, MISO 12, backlight 21 |
| Touch (XPT2046) | CS 33, IRQ 36, SCK 25, MOSI 32, MISO 39 |
| microSD (SPI, VSPI) | CS 5, SCK 18, MISO 19, MOSI 23 |

The ESP32 has two usable SPI buses. The display takes one and the SD card takes the other, so the touch controller is read directly through its pins ("bit-banged") rather than through hardware SPI.

## How it works

The board only makes outgoing requests. It does not run a web server, accept connections, or contain over-the-air update code.

| Purpose | Server |
|---|---|
| Weather | `api.open-meteo.com` |
| City search | `geocoding-api.open-meteo.com` |
| Time | `pool.ntp.org`, `time.nist.gov` |
| Webcam pictures | the addresses in the `CAM_SITES` table in the sketch |

Webcam pictures are the hard part on a board with no PSRAM. A single full-HD picture is over 600 KB, far more than the board can hold in memory, so:

- **With an SD card:** each picture is downloaded to the card, then decoded once into a ready-to-show 320x240 file (`camN.rw3`, about 150 KB each), scaled to fill the screen and cropped evenly. The saved picture is only replaced when the new one is complete and valid. Drawing a picture is then a fast read from the card, so selecting a place shows its last picture almost instantly while a fresh one downloads in the background, and redraws after weather updates or menu visits are quick.
- **Without a card:** pictures are decoded while downloading and drawn straight to the screen. This works, but every redraw means downloading again, and touch is ignored for several seconds while it happens.

The bottom info panel is translucent: the picture is darkened to half brightness behind it. A compact 29 KB copy of that area is kept in RAM so the time and weather text can be erased and redrawn cleanly.

## Installation

### 1. Install the build tools (once)

On Linux or Raspberry Pi OS:

```
sudo apt update
sudo apt install python3-venv
python3 -m venv ~/esp
source ~/esp/bin/activate
pip install platformio esptool
```

Run `source ~/esp/bin/activate` in each new terminal before using the tools; the prompt starts with `(esp)` when it is active.

On Linux, add yourself to the serial group so you can use the port, then log out and back in:

```
sudo usermod -aG dialout $USER
```

On macOS and Windows, install Python 3 and run `pip install platformio esptool`. You can also use the PlatformIO extension for VS Code instead of the command line.

### 2. Get the code

```
git clone <this repository's URL>
cd <repository folder>
```

### 3. Compile

```
pio run
```

The first run downloads the toolchain and libraries, so it takes several minutes. It ends with `SUCCESS`. Compiling does not touch the board, so you can do it before connecting anything.

### 4. Prepare the microSD card (optional, recommended)

Format the card as **FAT32** (on Linux: `lsblk` to find it, then `sudo mkfs.vfat -F 32 -n CAMS /dev/sdX1`, replacing `sdX1` carefully; formatting erases the card). Insert it before powering on the board. At boot the serial monitor prints `SD card: ready` or `SD card: not found`.

### 5. Back up the old firmware (optional)

If the board already has software you might want later, save it first (the board must be able to connect; see step 6 if it cannot):

```
esptool --port /dev/ttyUSB0 read-flash 0 0x400000 backup.bin
sha256sum backup.bin
```

### 6. Flash the board

Connect the board with a USB data cable and find its port (`ls /dev/ttyUSB*` on Linux, `ls /dev/cu.usbserial*` on macOS, Device Manager on Windows).

```
esptool --port /dev/ttyUSB0 erase-flash && pio run -t upload --upload-port /dev/ttyUSB0
```

Erasing removes everything on the board, including any saved Wi-Fi password and settings. Skip the `erase-flash` part when you are only updating the code and want to keep your settings.

If the upload cannot connect, hold **BOOT**, tap **RESET** (or EN), release BOOT, and run the command again.

When the upload finishes the board restarts and the home screen appears.

## First-time setup on the device

1. Tap **SET**, then **Wi-Fi networks**. Choose your 2.4 GHz network and type the password with the on-screen keyboard.
2. Tap **SET**, then either **Saved places** for one-tap locations or **Choose city** to search for any city.
3. Tap **SET**, then **Units** to switch between Fahrenheit and Celsius.
4. Tap **SET**, then **Cycle places** to cycle through the saved places automatically. Each tap steps through Off, 1, 3, 5 and 10 minutes.

The Wi-Fi network, place, units and cycle setting are saved on the board and survive power loss.

The first time you select a place that has a camera, expect about 10 seconds while its picture downloads and converts. After that it appears almost immediately.

## Using the screen

- **Top left:** the place name. **Top right:** Wi-Fi signal bars and the **SET** button.
- **Bottom panel:** time and date on the left, temperature and conditions on the right, then feels-like, humidity and wind, and a status line.
- **REFRESH** (bottom right) fetches the weather and the webcam picture now.
- Weather refreshes every 15 minutes; webcam pictures every 5 minutes, only for places with a camera.
- **Cycle places** moves to the next saved place at the chosen interval, only while the home screen is showing and the board is online. With it off, the board stays on whatever place you chose. Picking a place yourself restarts the timer.

## Configuration

Everything below is in `src/ESP32_32E_Weather_Station.ino`.

### Saved places

The `PRESETS` table (the Saved places screen has room for four):

```
{"Name", "Country", latitude, longitude, elevation_in_meters_or_NAN},
```

Give an elevation (for example a mountain summit) to get weather for that height; use `NAN` to let the weather service choose.

### Webcams

The `CAM_SITES` table near the top of the sketch:

```
{"Name", latitude, longitude, radius, "https://address-of-the-picture.jpg", fill, small},
```

- **radius** is in degrees (about 111 km per degree). A selected place uses the nearest camera within its radius.
- **fill** `true` scales the picture to cover the whole screen and crops the overflow evenly. With an SD card every camera is converted this way.
- **small** `true` marks a picture under about 90 KB, which can be kept in RAM when there is no SD card. Large pictures are streamed instead.

The picture address must be a direct link to a **baseline** JPEG (not progressive, not a web page, not a video stream), over `http://` or `https://`. Check with `curl -sL "ADDRESS" -o test.jpg && file test.jpg`; it should say `baseline`. Make sure you are allowed to download the picture automatically (see [Data sources and credits](#data-sources-and-credits)).

A place only gets a camera if it is in this table, so make sure the camera's coordinates match the place you select.

### Cycle intervals

`CYCLE_CHOICES` (minutes, with 0 meaning Off), default `{0, 1, 3, 5, 10}`.

### Display and touch

- **Colors look like a photo negative:** set `LCD_INVERT` to `true`.
- **Screen is upside down:** change `lcd.setRotation(1)` to `3` in `setup()`.
- **Screen is white, garbled or blank:** your board may use an ST7789 controller. In `platformio.ini`, uncomment the `build_flags` and `-DLCD_ST7789` lines. If it stays blank, check the backlight pin (`LCD_BL`).
- **Taps land in the wrong place:** uncomment `//#define TOUCH_DEBUG`, open the serial monitor (`pio device monitor`), tap the four corners, and set `TOUCH_X_MIN/MAX` and `TOUCH_Y_MIN/MAX` from the printed raw values. Swap a min and max to flip an axis. Press firmly; the touch is resistive.

## Troubleshooting

**The serial port does not appear.**
Try a different **data** cable and USB port, and avoid unpowered hubs. `dmesg | tail` shows what the computer detects. Errors like "device descriptor read error -32" or "-71" usually mean the cable, port or power. On a Raspberry Pi, `vcgencmd get_throttled` should print `throttled=0x0`.

**The upload cannot connect.**
Use the BOOT and RESET sequence in step 6. If the board then boots to nothing, try `board_build.flash_mode = qio` in `platformio.ini`.

**`esptool: command not found`.**
The virtual environment is not active. Run `source ~/esp/bin/activate`.

**`Permission denied` on the port (Linux).**
Add yourself to the `dialout` group (step 1), then log out and back in.

**On a Linux desktop the port appears and is immediately taken away.**
`brltty` can grab serial devices. Remove it with `sudo apt remove brltty` and replug.

**`SD card: not found` at boot.**
Check that the card is FAT32 and fully inserted, that it is 32 GB or smaller, and that the SD pins in the sketch match your board.

**The footer shows `Cam: ...` and no new picture.**
The message says why. The previous saved picture stays on screen.
- `HTTP 404` (or another number): the address is wrong or the camera is offline.
- `empty reply from camera`: the camera server answered with no picture, which some do at night. It retries in 5 minutes.
- `not a complete JPEG` or `incomplete download`: the download was cut off or the address is not a JPEG.
- `bad or progressive JPEG`: the picture is progressive or damaged. Use another address.
- `decode error`: the data was corrupt.
- `out of memory`: not enough free RAM at that moment.

**The weather shows "--".**
No internet connection yet. Check the Wi-Fi status in the footer. The board only sees 2.4 GHz networks; tap **RESCAN** in the Wi-Fi list.

**The board keeps restarting.**
Run `pio device monitor --filter esp32_exception_decoder` and reproduce the problem. The decoded backtrace shows the failing line; include it when you report an issue. Normal operation also prints debug lines such as `home() keep=...` and `camera fetch ok`.

## Security and privacy

- The Wi-Fi password is stored on the board in **plain text** in flash. Anyone with physical access and a USB cable can read it. Erase the board before passing it on.
- Weather and webcam connections do **not verify server certificates** (`setInsecure()`). Only public data is exchanged, but someone on your network could in theory feed the board fake weather or pictures. Use a guest network if that matters to you.
- Webcam addresses on plain `http://` can be altered by anyone between the board and the server. The picture goes through a JPEG decoder, so only use addresses you trust.
- If you receive a board that someone else has programmed, do not connect it to your main network until you have erased it and flashed code you have reviewed.
- The project contains no hard-coded Wi-Fi credentials or API keys.

## Data sources and credits

- **Weather data and city search:** [Open-Meteo.com](https://open-meteo.com/), licensed [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Open-Meteo's free service is for non-commercial use; check their terms before any other use.
- **Webcam pictures:** the sample `CAM_SITES` entries point at public webcam images published by third parties. The pictures belong to their owners. Check each site's terms before using an address in your own copy, do not poll more often than every few minutes, and remove or replace any camera you do not have permission to use.
- **Libraries** (downloaded automatically by PlatformIO): Adafruit GFX Library, Adafruit ILI9341, Adafruit ST7735 and ST7789 Library, [ArduinoJson](https://arduinojson.org/) 7, and [TJpg_Decoder](https://github.com/Bodmer/TJpg_Decoder) (built on the TJpgDec decoder by ChaN). The SD and SPI libraries come with the ESP32 Arduino core.
