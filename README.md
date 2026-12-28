# ESP32-S3 5" Weather Station (800x480)

Touchscreen weather clock for a 5" 800x480 ESP32-S3 RGB display board. Shows time, date, temperature, conditions, feels-like, humidity and wind for any city, with a webcam picture as the background for places that have a camera (Kiruna, Greeley, Pikes Peak, Colorado Springs by default).

This is the 5" sibling of the ES3C28P and ESP32-32E versions.

## Status: written for the Elecrow CrowPanel 5.0" class, not yet tested on hardware

The code was written without being compiled or run on a real board. The pin and timing values come from the Arduino_GFX library's own configuration for the Elecrow 5.0" (800x480) board. If your board is a different brand, the pins in the **BOARD SETTINGS** block at the top of `src/ESP32S3_5in_Weather_Station.ino` may need changing. Please report back what works and what doesn't.

## Hardware

- ESP32-S3 with **8 MB octal PSRAM** and 4 MB flash (the picture buffers need the PSRAM)
- 5" 800x480 parallel-RGB display, GT911 capacitive touch
- USB data cable, 2.4 GHz Wi-Fi

An HDMI display cannot be used: an ESP32 has no HDMI output.

## Build and flash

Run these from the root of this repo (the folder that holds `platformio.ini`):

```
pip install platformio esptool
pio run
pio run -t upload --upload-port /dev/ttyUSB0
pio device monitor
```

Use your own port name (on Windows something like `COM5`). If the upload will not start, hold BOOT while tapping RESET, then retry. The first build downloads the toolchain and libraries, so it takes a few minutes.

**Before you flash.** Open `src/ESP32S3_5in_Weather_Station.ino` and look at `CAMS_REPO` near the top. It names the GitHub repo that holds the shared place and camera list (see **Shared place and camera list** below). It is already set for this project's owner. If you fork this, change it to `your-user/weather-cams`; while it still says `YOUR-GITHUB-USER` the device just uses the built-in list and each camera's own address.

**Check it worked.** In the serial monitor (`pio device monitor`) look for `PSRAM: 8388608 bytes` (or similar), `GT911 touch: found`, and after Wi-Fi connects `Config downloaded` and `Config applied`. A black screen or `PSRAM: 0` means the PSRAM settings in `platformio.ini` do not match your board.

## First-time setup

Tap **SET**, then **Wi-Fi networks**, pick your 2.4 GHz network and type the password. Then use **Fam places**, **Fav places**, **Ski resorts** or **Choose city**, **Units**, and **Cycle places** (steps through Off, 1, 3, 5, 10 minutes). Settings survive power loss.

## How the screen works

- The home screen is drawn at the full 800x480.
- Settings, keyboards and menus were designed for 320x240 and are drawn at 2x in the middle of the screen.
- Camera pictures are scaled to cover the whole screen (the overflow is cropped, no bars) and kept in PSRAM, one per camera. Switching places shows that place's last picture immediately while a new one downloads. They are lost at power-off.
- The bottom panel is the camera picture at half brightness, so it looks translucent.

## Display and clock

Settings -> **Display & clock** (or the **CLOCK** button on the home screen):

- **Clock mode**: a dark, simple clock with the time, date, temperature and conditions. Tap the top-left corner to leave; tap anywhere else to step through brightness.
- **Brightness**: Bright, Medium, Low, Night. Low and Night also dim the text; Night uses red only so it is easy on the eyes in a dark room.
- **Auto night**: while the clock is showing, it switches to Night between local sunset and sunrise.
- **Flip screen**: for a device mounted upside down. Picture and touch both turn 180 degrees and the setting is remembered. (The board has no accelerometer that this code reads, so this is a manual switch.)
- **Clock weather**: either the selected place or a US **ZIP code**. The clock then shows that place's local time, temperature, conditions and sunset. ZIP lookup uses Zippopotam.us, with Open-Meteo geocoding as a backup.

Backlight dimming uses PWM on GPIO 2. If your board revision has an I2C backlight controller instead, the backlight will not change, but Low and Night still dim the text.

## Troubleshooting

- **Connected to Wi-Fi but no internet (guest, captive-portal or blocked network).** The buttons stay usable: downloads only start when the screen has been idle for 3 s, use short timeouts, and back off (30 s up to 16 min) after failing. The footer shows "Wi-Fi connected, but no internet". A tap also interrupts a background Wi-Fi connection attempt, so Settings → Wi-Fi is always reachable to pick another network.
- **Pictures stop loading (plain blue or black) after the device has run a while.** The serial monitor prints `Camera failed (...)` with free memory figures. The firmware reserves its big picture buffers once at boot to avoid memory fragmentation, and restarts itself after several memory or connection failures in a row. If it happens anyway, copy those serial lines.

**Screen stays black.** Check the serial monitor for `gfx->begin() failed` and the `PSRAM:` line (it should show about 8 MB; if it shows 0, the `qio_opi` memory type in `platformio.ini` is wrong for your board). If the screen is lit but blank, the backlight pin (`LCD_BL`, 2) may differ on your board revision.

**The whole picture moves down and the CLOCK and REFRESH buttons wrap to the top.** The firmware does four things to prevent this: the build platform is pinned to Arduino core 3 (the display library silently drops the bounce buffer on other versions), automatic cycling no longer writes to flash, the picture is pushed to the screen about 3 times a second instead of on every loop, and `src/panel_resync.h` restarts the picture stream after camera loads and saved settings, which puts a shifted picture right again. Needs a long run on real hardware to confirm.

**Picture shifts, flickers or has noise.** The panel timing is too fast or wrong for the board. In the `Arduino_ESP32RGBPanel` call lower `16000000` to `12000000`, or try the other pixel-clock edge (`1` to `0`). Some board revisions use a different PCLK pin; check your board's documentation.

**Colors are wrong.** Swap `false /* useBigEndian */` to `true`.

**Taps do nothing.** The serial monitor prints `GT911 touch: found (address 0x..)` or `NOT FOUND`. If not found, check `TOUCH_SDA`/`TOUCH_SCL` (19/20) and whether your board needs `TOUCH_RST`/`TOUCH_INT` pins.

**Taps land in the wrong place.** Set `TOUCH_SWAP_XY`, `TOUCH_FLIP_X` or `TOUCH_FLIP_Y` to 1.

**Footer shows `Cam: ...`.** `HTTP 404` means a wrong address or offline camera; `not a JPEG` or `decode failed (progressive?)` means the address is not a baseline JPEG; `empty reply from camera` means the camera returned nothing, try again later; `no memory ...` means PSRAM is full.

**No sound, no SD card.** Neither is used by this version.

## Place categories, cycling and cameras

Settings has three place lists (a fourth, **Other**, is under Choose city and holds anything you add to the `other` group): **Fam places** (Kiruna, Greeley, Pikes Peak, Colorado Springs), **Fav places** (Crested Butte Town, Telluride Town, Bar Harbor, Cloudcroft, Santa Fe, Point Reyes, Portland ME, Vancouver, Mount Washington) and **Ski resorts** (Monarch, Breckenridge, Keystone, Crested Butte, Telluride). The **Cycle group** button picks which list the automatic cycling steps through (Fam / Fav / Ski); the interval button works as before.

**Choose city** has these buttons:
- **Enter city name:** searches our own places first (all three lists, with their cameras), then the worldwide city search.
- **Browse all places:** every place from all three lists, four per page.
- **Other places:** the `other` group from the config file.
- **Set camera URL:** type a camera address for the place that is showing now. It must start with `http://` or `https://` and point to a baseline JPEG. Clearing the text and pressing OK removes it. The keyboard has three symbol pages (`123`, `#+=`) for the punctuation URLs need. Picking a different place clears the custom address.

Resort and favorite temperatures use an approximate elevation (the `elev` values in `config/cams.json`).

### Camera notes

The camera addresses came from public webcam listing pages and **most were never test-downloaded** (the runner tells you which work, see below). Check one on your computer with `curl -sL "ADDRESS" -o test.jpg && file test.jpg`; it should say baseline JPEG. If a camera fails on the device, the footer says why.

- **Vancouver** uses the City of Vancouver traffic camera at Granville and West Georgia (looking north), an official still image.
- **Bar Harbor** uses the Jordan Pond camera in Acadia National Park (not downtown; Geddy's harbor cam is video only).
- **Point Reyes** uses the National Park Service beach camera; **Mount Washington** uses the Camnet (hazecam.net) view from North Conway, a low-resolution still; **Crested Butte Town** tries the Elk Avenue camera first (a guessed snapshot address, may not work) and falls back to the CDOT Highway 135 camera just south of town. **Telluride Town** uses the CDOT Lawson Hill camera on Highway 145 looking north toward town.
- **Santa Fe** uses the Railyard camera (Barker Realty) (the BrownRice `barkerrealty1` stream, confirmed to be the same camera as the Railyard page).
- **Portland ME** uses the Maine Turnpike Exit 47 camera (a highway view).
- **Cloudcroft** has no camera yet. It shows a plain background until a source is added to the shared config (see below) or you use **Set camera URL**.
- These notes describe the starting list; the live list is `config/cams.json` in the weather-cams repo, which may differ.

To find a still-image address in your browser: open the camera page, press F12, open the **Network** tab, reload, and look for a request ending in `.jpg` that changes over time. Right-click it and copy the link, then test it with the `curl` command above.

## Shared place and camera list

Places and camera feeds live in a **separate small repo, `weather-cams`** (folder `weather-cams/` next to this one in the download), in one file, `config/cams.json`, with groups `fam`, `fav`, `ski` and `other`. Every device reads it from GitHub, so fixing a dead camera means editing one line, once; the same list can serve other boards too. A built-in copy (`src/defaults.h`) is used when a device is offline.

**One-time setup** (details and limits are in the weather-cams README)
1. Create a **public** GitHub repo named `weather-cams` from that folder and run its **Mirror cameras** workflow.
2. In `src/ESP32S3_5in_Weather_Station.ino` set `CAMS_REPO` to `your-user/weather-cams`, then flash each device (USB, once).

A device downloads the mirrored picture for its place first and, if that fails, the place's own direct still address. Place and camera changes reach devices within 6 hours, or at once when you press REFRESH. To refresh the offline copy after editing the list: `python tools/gen_defaults.py path/to/weather-cams/config/cams.json`.

**Build check.** `.github/workflows/build-5in.yml` compiles this project on every push, so build errors show up on GitHub. It is optional.

**Missing and blank pictures.** Cycling shows only places that have a good picture. The device loads the next picture first and then changes the screen, and passes over places with no camera, no picture, or one the repo rejected as blank (all black, blue or gray; see `status.json` on the `cams` branch, read every 10 minutes and on REFRESH). When a good picture comes back, so does the place. Any place can still be opened by hand to see its weather.

## Adding a webcam

Edit `config/cams.json` (see **Shared place and camera list**). To give just one device a private camera, use **Set camera URL** on the device.

## Security notes

The Wi-Fi password is stored on the board in plain text. Weather and camera connections do not verify server certificates (public data only), so a person on your network could feed the board fake data. Use a guest network if that matters.

## Libraries and credits

GFX Library for Arduino (display and fonts handling), ArduinoJson, TJpg_Decoder. Weather and city search: Open-Meteo. The FreeSans fonts are from Adafruit GFX (GNU FreeFont).
