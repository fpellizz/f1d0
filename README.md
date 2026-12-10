# F1d0 🟣

A tiny desktop buddy / virtual pet firmware for the **ESP32-C6**. F1d0 is a (purple by default) creature that lives on a 1.47" display. It has needs (energy, affection, fun), moods, a personality drawn at birth, memories, a diary and autonomous little scenes (yawning, chasing a fly, reading a book, rolling around). It notices when your phone is around (BLE or Wi-Fi) and reacts when you come back. You look after it with the BOOT button or with a small web app (Italian / English) served by the board itself.

<p align="center">
  <img src="docs/img/device-love.png" width="560" alt="F1d0 with heart eyes after being petted">
</p>

## On the device

| Surprised | Idle | In love |
|:---:|:---:|:---:|
| <img src="docs/img/device-surprised.png" width="260" alt="Surprised face"> | <img src="docs/img/device-idle.png" width="260" alt="Idle face"> | <img src="docs/img/device-love.png" width="260" alt="Heart eyes"> |

## Web app

| Pet | Memories | Settings | Info |
|:---:|:---:|:---:|:---:|
| <img src="docs/img/web-home.png" width="200"> | <img src="docs/img/web-memories.png" width="200"> | <img src="docs/img/web-settings.png" width="200"> | <img src="docs/img/web-info.png" width="200"> |

## Features

- 🎭 **Face and moods**: animated eyes with blinks, glances and eyelids; 9 moods (`idle`, `happy`, `surprised`, `sleepy`, `angry`, `sad`, `wink`, `suspicious`, `love`).
- 🎬 **Autonomous scenes**: yawn, stretch, look around, chase a fly, nod off on its feet, get dizzy after playing, sneeze when it starts raining, roll across the screen, read a book, hiccup, shiver in the cold, throw confetti for milestones, sip a drink through a straw (and burp), and the occasional rainbow toot (counted on the stats card); "Z" floating up while it sleeps.
- 🔋 **Needs and naps**: energy, affection and fun drift over time and are saved to flash (time spent powered off is accounted for after the next clock sync). When tired it takes naps.
- 🎲 **Personality**: vivacity, affection, sleepiness and curiosity are drawn at birth and bias everything it does.
- 🌱 **Age stages**: baby, young, adult.
- 🧠 **Memories and milestones**: birth, pets, games, flies caught, returns, longest absence; milestones are celebrated with a rainbow.
- 📖 **Diary**: the last 24 entries, persisted in NVS.
- 📱 **Phone presence**: BLE (bonding + IRK resolution of the private address) and Wi-Fi (ARP probing of the phone's MAC).
- 💡 **RGB LED** mirroring the mood.
- ⛅ **Weather** from [Open-Meteo](https://open-meteo.com/) (HTTPS, no API key) and **clock** via SNTP.
- 📶 **Setup access point** with a captive DNS and on-screen **QR codes** (Wi-Fi join + web page).
- 🔐 **Saved Wi-Fi networks**: passwords are encrypted at rest with AES-256-GCM. This protects against someone reading a dump of the flash; it does **not** protect against someone who physically holds the board, since the key lives on the same device.
- 🐱 **Pick its animal** for the web app (kitten, puppy, chick, koala, monkey, bunny, panda, hamster, fox, bear cub, penguin, piglet); the face follows the mood.
- 👯 **Friends**: two or more F1d0 in the same room find each other over Bluetooth. Introduce them from the web app (Settings → Friends) and they greet each other when they meet (the first time with hearts and a rainbow, and a diary entry), keep each other company, and catch each other's yawns, sneezes, toots, hiccups, drinks and confetti parties.
- 🎨 **Pick its colour**: ten swatches or any custom colour (too dark ones are brightened); eyes, mouth, LED and the web app accent follow it.
- 🌐 **Web app** with 4 tabs (Pet, Memories, Settings, Info), Italian / English (from the browser language, switchable in Settings), and an add-to-home-screen shortcut.
- ⬆️ **Firmware updates from the web app**: upload a `.bin` (app-only or the full release image) or let F1d0 download the latest GitHub release itself. The new firmware is installed only after you press the BOOT button on the board within 30 s, and if it fails to start the previous one comes back (rollback). Settings, memories and saved networks are kept.
- 🔘 **Button gestures** (see [Using it](#using-it)).

## Hardware

### Tested hardware

| Part | Details | Status |
|---|---|---|
| Board | [Waveshare ESP32-C6-LCD-1.47](https://www.waveshare.com/wiki/ESP32-C6-LCD-1.47): ESP32-C6FH8 rev v0.2 (Wi-Fi 6, BLE 5, RISC-V 160 MHz), **8 MB embedded flash, no PSRAM**, ST7789 172×320 display, WS2812 RGB LED, BOOT button | Working |
| Radar (optional) | HLK-LD2410C 24 GHz mmWave presence sensor | Driver present, **disabled by default** (`F1D0_HAS_RADAR 0` in `firmware/main/main.c`); not tested with the sensor attached |
| Audio | I2S amplifier + speaker + microphone | Planned |
| Battery (optional) | Single-cell Li-ion / LiPo with an external charger + 5 V boost module; the board has no battery circuit | Design notes only, **not tested**: see [docs/battery.md](docs/battery.md) |

> The Waveshare documentation states 4 MB flash and Octal PSRAM. That is not true for the unit tested here (8 MB flash, no PSRAM).

### Pinout

| Function | GPIO | Notes |
|---|---|---|
| SPI SCLK / MOSI (LCD + SD) | 7 / 6 | shared bus |
| LCD CS / DC / RST | 14 / 15 / 21 | ST7789, 34 px offset on the short side, inverted colours |
| Backlight | 22 | LEDC PWM |
| RGB LED (WS2812) | 8 | strapping pin |
| BOOT button | 9 | strapping pin, active low, used as user input after boot |
| Radar RX / TX / OUT | 2 / 1 / 0 | UART1, 256000 baud; radar VCC on **5 V** |
| I2S BCLK / WS / DOUT / DIN | 18 / 19 / 20 / 23 | reserved for audio, not wired yet |
| Do not use | 4, 5 (SD), 12/13 (USB), 16/17 (UART0 console) | |

The single I2S peripheral of the ESP32-C6 means the microphone and the amplifier will share BCLK/WS (full duplex).

Radar wiring:

![Radar wiring diagram](docs/schema-radar.png)

## Build and flash

**Prerequisites**: [ESP-IDF v6.1.1](https://docs.espressif.com/projects/esp-idf/en/latest/esp32c6/get-started/) installed and a USB cable to the board's USB-Serial/JTAG port.

```bash
git clone https://github.com/fpellizz/f1d0.git
cd f1d0
. $IDF_PATH/export.sh        # activate ESP-IDF
cd firmware
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

- The target (`esp32c6`) is already set in `firmware/sdkconfig.defaults`, so `idf.py set-target esp32c6` is not needed. If you already have a stale `sdkconfig` for another target, delete it first.
- Serial port: `/dev/ttyACM0` on Linux, `/dev/cu.usbmodem*` on macOS, `COMx` on Windows. The port re-enumerates at every reset.
- Linux: add yourself to the `dialout` group (log out/in afterwards), or prefix the command with `sg dialout -c '...'`.
- The firmware version comes from `git describe` at build time: after creating a tag, run `idf.py reconfigure build` and flash again.
- `sdkconfig.defaults` already sets the 8 MB flash size (the IDF default is 2 MB) and the custom partition table:

| Partition | Size |
|---|---|
| `nvs` | 24 KB |
| `otadata` | 8 KB |
| `phy_init` | 4 KB |
| `ota_0`, `ota_1` | 3 MB each (two app slots for OTA updates) |
| `storage` | 1.9 MB |

### Or flash a prebuilt image

Each [release](https://github.com/fpellizz/f1d0/releases) has a full flash image (bootloader + partition table + app) for 8 MB boards; no ESP-IDF needed, only [esptool](https://github.com/espressif/esptool):

```bash
esptool --chip esp32c6 -p /dev/ttyACM0 write-flash 0x0 f1d0-vX.Y.Z-esp32c6-8MB.bin
```

> The full image also covers the NVS area: flashing it **erases settings, the pet's memories and saved Wi-Fi networks**. To update a board and keep them, build from source and run `idf.py flash`, which writes each piece at its own offset and leaves NVS alone.

### Back up the factory firmware (optional)

```bash
esptool -p /dev/ttyACM0 read-flash 0 0x800000 factory.bin   # backup
esptool -p /dev/ttyACM0 write-flash 0 factory.bin           # restore
```

## First setup

1. On first boot (no saved network) F1d0 opens an access point named `F1d0-XXXX` with a **random password generated at every boot**, and cycles on screen: the Wi-Fi QR code (with SSID and password written out), then the web page QR code.
2. Join the AP and open `http://192.168.4.1`. On Android, if the page does not load, turn off mobile data or tap "Sign in to network".
3. Pick your **2.4 GHz** network and enter its password. The device reboots.
4. Open `http://f1d0.local` or the IP address shown on the info screen. The address follows the pet's name: call it «Luna» and it becomes `http://luna.local` (handy with more than one F1d0 on the same network: give each a different name).

If the home network is unreachable for 45 seconds, the setup AP opens again (the QR codes are then shown only on a 10-second button hold).

## Using it

| Gesture | Action |
|---|---|
| Short press | Pet it: heart eyes, then a rainbow |
| Double press | Play (more fun, less energy) |
| Triple press | A surprise: one of its scenes at random (also the 🎲 Surprise button in the web app) |
| Long press (0.7-5 s, on release) | Clock / weather screen |
| Hold 5 s | Stats card (name, age, personality, needs, counters) |
| Hold 10 s | QR codes (Wi-Fi setup, if the AP is active, then the web page); any press closes them |

- **Phone via BLE**: web app, "Pair" (2-minute window); from the phone connect to `F1d0` with a BLE app (nRF Connect, LightBlue) and read the protected characteristic; the phone then asks to bond. After that the phone counts as "near" for 10 minutes after every sighting.
- **Phone via Wi-Fi**: open the web app from the phone on your home network and tap "this is my phone".
- **Night window**: configurable in the web app (default 23:00-07:00); it sleeps and only the button wakes it for a minute.
- With no presence detected for 5 minutes it gets sleepy and dims the backlight.
- Texts shown on the device itself are in Italian (and ASCII-only: the fonts have no accents).

## Web API

Served on port 80. Every `POST` must send the header `X-F1d0: 1` (anti-CSRF: a cross-site form cannot add a custom header).

| Method | Endpoint | Purpose |
|---|---|---|
| GET | `/api/status` | Current state (mood, needs, network, settings) |
| GET | `/api/version` | Firmware version and system info |
| GET | `/api/diary` | Diary entries |
| GET | `/api/scan` | Wi-Fi scan |
| GET / POST | `/api/networks` | List / manage saved Wi-Fi networks |
| GET / POST | `/api/friends` | Other F1d0 nearby and friends / introduce (`add=<id>`) or forget (`remove=<id>`) |
| GET / POST | `/api/ota` | Update status / upload an image (`application/octet-stream`) or download a release (`tag=vX.Y.Z`) |
| POST | `/api/mood` | Force a mood |
| POST | `/api/info` | Show the info screen |
| POST | `/api/act` | Care actions (pet, play, scenes) |
| POST | `/api/config` | Display, LED, night window, location, timezone, network |
| POST | `/api/ble` | BLE pairing window |
| POST | `/api/phone` | Register the requesting phone for Wi-Fi presence |

## Project layout

| Path | Contents |
|---|---|
| `firmware/` | ESP-IDF project (run `idf.py` from here) |
| `firmware/main/board_pins.h` | GPIO map, single source of truth for pins |
| `firmware/main/main.c` | Boot, services start-up, behaviour loop |
| `firmware/main/display.c` | SPI bus, ST7789 panel, backlight, LVGL port |
| `firmware/main/face.c` | Face, moods, scenes |
| `firmware/main/mind.c` | Needs, personality, memories, age, diary |
| `firmware/main/panel.c` | Stats card and QR code screens |
| `firmware/main/rainbow.c` | Rainbow animation |
| `firmware/main/info.c` | Clock / weather / address screen |
| `firmware/main/led.c` | WS2812 LED |
| `firmware/main/button.c` | BOOT button gestures |
| `firmware/main/settings.c` | Persistent settings (NVS) |
| `firmware/main/wifi_vault.c` | Encrypted storage of Wi-Fi passwords |
| `firmware/main/ota.c` | Firmware update (upload, GitHub download, button confirm, rollback) |
| `firmware/main/net.c`, `captive_dns.c` | Wi-Fi station/AP, SNTP, mDNS, captive DNS |
| `firmware/main/web.c`, `web/index.html` | HTTP server and the single-page web app |
| `firmware/main/weather.c` | Open-Meteo client |
| `firmware/main/ble_presence.c`, `phone_wifi.c` | Phone presence (BLE, Wi-Fi ARP) |
| `firmware/main/radar.c` | HLK-LD2410C driver (disabled by default) |
| `firmware/partitions.csv` | Partition table |
| `docs/` | Wiring diagram, battery notes and images |

## Roadmap

- [ ] Audio (I2S amplifier + microphone): sounds and voices for the pet
- [ ] Enable and validate the mmWave radar with the real sensor
- [ ] Battery power with a level indicator ([design notes](docs/battery.md))
- [ ] More scenes: a bubble, peeking at the button, a cuckoo when the phone arrives
- [ ] Friends: play together, a ball passing from one screen to the other

## Notes and limitations

- **No PSRAM**: LVGL runs with a 64 KB pool. Avoid object rotation/scale transforms (each allocates an ARGB layer from the pool and can exhaust it, hanging the LVGL task); animate position/size instead.
- The web app is served over **plain HTTP** with no authentication beyond the anti-CSRF header. Keep the device on a trusted network.
- **2.4 GHz Wi-Fi only.**
- **OTA rollback** needs the bootloader of v0.9.0 or later: a board first flashed with an older image still updates over the air, but without rollback until it is flashed once over USB.
- An OTA upload takes about 40-60 s (the BLE scan is paused meanwhile).

## License

Released under the [Apache License 2.0](LICENSE).

## Credits

Built with [ESP-IDF](https://github.com/espressif/esp-idf) and [LVGL](https://lvgl.io/). Author: Fabio Pellizzaro.
