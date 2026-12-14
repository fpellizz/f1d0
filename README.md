# F1d0 🟣

A tiny desktop buddy / virtual pet firmware for the **ESP32-C6**. F1d0 is a (purple by default) creature that lives on a 1.47" display. It has needs (energy, affection, fun), moods, a personality drawn at birth, memories, a diary and autonomous little scenes (yawning, chasing a fly, reading a book, rolling around). It notices when your phone is around (BLE or Wi-Fi) and reacts when you come back. You look after it with the BOOT button or with a small web app (Italian / English) served by the board itself.

<p align="center">
  <img src="docs/img/device-love.png" width="560" alt="F1d0 with heart eyes after being petted">
</p>

## Downloads

| | |
|---|---|
| 🟣 **Firmware** | [latest release](https://github.com/fpellizz/f1d0/releases/latest): `f1d0-vX.Y.Z-esp32c6-8MB.bin` / `-4MB.bin` (see [Or flash a prebuilt image](#or-flash-a-prebuilt-image)) |
| 📱 **Android app** | [**Download the Android app**](https://github.com/fpellizz/f1d0/releases/download/app-v0.1.0/f1d0-app-v0.1.0.apk) (v0.1.0, Android 12+, [release notes](https://github.com/fpellizz/f1d0/releases/tag/app-v0.1.0)). Once installed it updates itself from the releases tagged `app-vX.Y.Z` |

## On the device

| Surprised | Idle | In love |
|:---:|:---:|:---:|
| <img src="docs/img/device-surprised.png" width="260" alt="Surprised face"> | <img src="docs/img/device-idle.png" width="260" alt="Idle face"> | <img src="docs/img/device-love.png" width="260" alt="Heart eyes"> |

## Web app

| Pet | Memories | Settings | Info |
|:---:|:---:|:---:|:---:|
| <img src="docs/img/web-home.png" width="200"> | <img src="docs/img/web-memories.png" width="200"> | <img src="docs/img/web-settings.png" width="200"> | <img src="docs/img/web-info.png" width="200"> |

## Android app

| Home | Play and cuddles | Moods | Animations |
|:---:|:---:|:---:|:---:|
| <img src="docs/img/app-home.png" width="200" alt="App home: the pet, its mood and needs"> | <img src="docs/img/app-play.png" width="200" alt="Play and cuddles"> | <img src="docs/img/app-moods.png" width="200" alt="Moods"> | <img src="docs/img/app-scenes.png" width="200" alt="Animations"> |

| Settings | Memories | Info |
|:---:|:---:|:---:|
| <img src="docs/img/app-settings.png" width="200" alt="Settings"> | <img src="docs/img/app-memories.png" width="200" alt="Memories and diary"> | <img src="docs/img/app-info.png" width="200" alt="Info and update"> |

## Features

- 🎭 **Face and moods**: animated eyes with blinks, glances and eyelids; 9 moods (`idle`, `happy`, `surprised`, `sleepy`, `angry`, `sad`, `wink`, `suspicious`, `love`).
- 🎬 **Autonomous scenes**: yawn, stretch, look around, chase a fly, nod off on its feet, get dizzy after playing, sneeze when it starts raining, roll across the screen, read a book, hiccup, shiver in the cold, throw confetti for milestones, sip a drink through a straw (and burp), blow a soap bubble, glance at the button hoping for a pet, peek-a-boo when your phone arrives, and the occasional rainbow toot (counted on the stats card); "Z" floating up while it sleeps.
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
- 🏐 **Play together**: a double press on one pet invites its friends nearby to play too; from the web app you can throw a **ball** that bounces from one screen to the other (tell each pet on which side its friend sits).
- 🔔 **Phone notifications**: mail, messages and incoming calls turn the eyes into envelopes, chat bubbles or a ringing handset. Popular apps get their own evocative icon (WhatsApp, Telegram, Instagram, Messenger, Facebook, Signal, SMS, Gmail, Outlook: generic shapes in the app's colours, not the logos); unknown apps show a bubble in the pet's colour. Sent by the Android app over Bluetooth, or with `POST /api/notify` (e.g. from an automation app). At night only the LED blinks; a button press silences it.
- 📲 **Android companion app** ([`android/`](android/README.md), APK in the releases tagged `app-vX.Y.Z`, updates itself from GitHub): dashboard with the pet, cuddles and games, moods, scenes, settings and notification forwarding. It talks to the board over a Bluetooth service for status, commands and phone notifications. Pairing starts from a QR code (on the display or from the web app), is confirmed by comparing a 6-digit code on the display with the BOOT button, and ends with a one-time proof of the QR secret; the app then gets a token that also works on the HTTP API (`X-F1d0-App`). Up to 2 apps.
- 🌍 **Display language**: Italian or English on the device too.
- 🩺 **Wi-Fi health check**: if the router stops answering pings the pet rejoins the network, and restarts if that does not help.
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

> The Waveshare documentation states 4 MB flash and Octal PSRAM. That is not true for the unit tested here (8 MB flash, no PSRAM). Some units may really have 4 MB: see [Which image for which board](#which-image-for-which-board).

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

### Which image for which board

The board's flash size decides which build to use. Check it first with [esptool](https://github.com/espressif/esptool):

```bash
esptool --chip esp32c6 -p /dev/ttyACM0 flash-id     # look for "Detected flash size"
```

| Flash | Release asset | Build | Partitions |
|---|---|---|---|
| 8 MB | `f1d0-vX.Y.Z-esp32c6-8MB.bin` | default (`idf.py build`) | two 3 MB OTA slots + 1.9 MB `storage` |
| 4 MB | `f1d0-vX.Y.Z-esp32c6-4MB.bin` | 4 MB variant (below) | two 1.94 MB OTA slots, no `storage` |

Do not flash the 8 MB image on a 4 MB board (the second OTA slot would lie beyond the end of the flash) or the other way round (it works, but leaves 4 MB unused and OTA would then look for the 4 MB asset).

**Building the 4 MB variant.** `firmware/sdkconfig.defaults.4mb` and `firmware/partitions-4mb.csv` are an overlay on the default configuration; the 8 MB build is unaffected. Use a separate build directory and sdkconfig so the two variants never mix:

```bash
cd firmware
idf.py -B build-4mb -D SDKCONFIG=build-4mb/sdkconfig \
       -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.4mb" build
idf.py -B build-4mb -D SDKCONFIG=build-4mb/sdkconfig -p /dev/ttyACM0 flash monitor
```

An existing `build-4mb/sdkconfig` is not regenerated when the overlay changes: delete it (or use a new directory) after editing `sdkconfig.defaults.4mb`.

To fit two OTA slots in 4 MB the variant trades some size for headroom: `-Os` instead of `-O2`-style speed optimization, silent assertions, log level WARN (no `INFO` lines on the serial console), unused LVGL widgets removed, TLS client only. The image is about 1.98 MB for a 1.94 MB slot, so there is little room left for new features; the firmware prints a "nearly full" warning at build time. OTA works the same way: the board downloads the asset with its own flash size in the name.

### Or flash a prebuilt image

Each [release](https://github.com/fpellizz/f1d0/releases) has a full flash image (bootloader + partition table + app) per flash size (see above); no ESP-IDF needed, only [esptool](https://github.com/espressif/esptool):

```bash
esptool --chip esp32c6 -p /dev/ttyACM0 write-flash 0x0 f1d0-vX.Y.Z-esp32c6-8MB.bin   # or ...-4MB.bin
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
| Hold 10 s | QR codes (Wi-Fi setup, if the AP is active, then the web page, then the companion app pairing code, which opens a 3-minute pairing window); any press closes them |

- **Phone via BLE**: web app, "Pair" (2-minute window); from the phone connect to `F1d0` with a BLE app (nRF Connect, LightBlue) and read the protected characteristic; the phone then asks to bond. After that the phone counts as "near" for 10 minutes after every sighting.
- **Phone via Wi-Fi**: open the web app from the phone on your home network and tap "this is my phone".
- **Night window**: configurable in the web app (default 23:00-07:00); it sleeps and only the button wakes it for a minute.
- With no presence detected for 5 minutes it gets sleepy and dims the backlight.
- Texts shown on the device itself are in Italian or English (ASCII-only: the fonts have no accents). The display language follows the language chosen in the web app (Settings), is stored on the board (`lang` in `/api/config`: `it` or `en`) and applies immediately, no reboot.

## Web API

Served on port 80. Every `POST` must send the header `X-F1d0: 1` (anti-CSRF: a cross-site form cannot add a custom header).

A paired companion app may also send `X-F1d0-App: <token>` (32 hex characters, received over Bluetooth) on any `/api/*` request, `/api/notify` included: a valid token is accepted wherever the notify token is, a wrong one is refused with `403`, and requests without it work as before. The board is also advertised over mDNS as `_f1d0._tcp` (TXT `id`, `name`, `v`) so the app can find it.

| Method | Endpoint | Purpose |
|---|---|---|
| GET | `/api/status` | Current state (mood, needs, network, settings; `app` = paired apps and pairing QR state) |
| GET | `/api/version` | Firmware version and system info |
| GET | `/api/diary` | Diary entries |
| GET | `/api/scan` | Wi-Fi scan |
| GET / POST | `/api/networks` | List / manage saved Wi-Fi networks |
| GET / POST | `/api/friends` | Other F1d0 nearby and friends / introduce (`add=<id>`), forget (`remove=<id>`), set the friend's side (`side=<id>:l\|r`), throw the ball (`ball=<id>`) |
| GET / POST | `/api/notify` | Notification counters / show a notification (`type=mail\|message\|call\|call_end`, optional `from`, `app`, `token`) |
| GET / POST | `/api/ota` | Update status / upload an image (`application/octet-stream`) or download a release (`tag=vX.Y.Z`) |
| POST | `/api/mood` | Force a mood |
| POST | `/api/info` | Show the info screen |
| POST | `/api/act` | Care actions (pet, play, scenes) |
| POST | `/api/config` | Display, LED, night window, location, timezone, network, display language (`lang=it\|en`), pet gender (`sex=m\|f`, empty = unset) |
| POST | `/api/ble` | BLE pairing window |
| POST | `/api/phone` | Register the requesting phone for Wi-Fi presence |
| GET / POST | `/api/app` | Paired companion apps / show the pairing QR (`action=pair`, 3-minute window), unpair (`action=remove&i=<n>`, also deletes its Bluetooth bond) |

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
| `firmware/main/ble_presence.c`, `phone_wifi.c` | Phone presence (BLE, Wi-Fi ARP), BLE advertising and pairing |
| `firmware/main/ble_app.c` | Companion app GATT service, QR pairing, app tokens |
| `firmware/main/friends.c`, `ball.c` | Friends beacon, play together, ball game |
| `firmware/main/notify.c` | Phone notifications queue |
| `firmware/main/netwatch.c` | Wi-Fi health check |
| `firmware/main/radar.c` | HLK-LD2410C driver (disabled by default) |
| `firmware/partitions.csv` | Partition table (8 MB) |
| `firmware/partitions-4mb.csv`, `firmware/sdkconfig.defaults.4mb` | 4 MB variant: partition table and size-trimming overlay |
| `android/` | Android companion app (Kotlin, Jetpack Compose): see [android/README.md](android/README.md) |
| `docs/app/` | App UX, architecture and Bluetooth protocol notes, mockup and illustrations |
| `docs/` | Wiring diagram, battery notes and images |

## Roadmap

- [ ] Audio (I2S amplifier + microphone): sounds and voices for the pet
- [ ] Enable and validate the mmWave radar with the real sensor
- [ ] Battery power with a level indicator ([design notes](docs/battery.md))
- [x] More scenes: a bubble, peeking at the button, a cuckoo when the phone arrives
- [x] Friends: play together, a ball passing from one screen to the other
- [x] Android companion app (Bluetooth notifications, QR pairing)

## Notes and limitations

- **No PSRAM**: LVGL runs with a 64 KB pool. Avoid object rotation/scale transforms (each allocates an ARGB layer from the pool and can exhaust it, hanging the LVGL task); animate position/size instead.
- The web app is served over **plain HTTP** with no authentication beyond the anti-CSRF header. Keep the device on a trusted network.
- **2.4 GHz Wi-Fi only.** Wi-Fi power save is off (the boards run on USB): modem sleep lost the link on some routers.
- **OTA rollback** needs the bootloader of v0.9.0 or later: a board first flashed with an older image still updates over the air, but without rollback until it is flashed once over USB.
- An OTA upload takes about 40-60 s (the BLE scan is paused meanwhile).

## License

Released under the [Apache License 2.0](LICENSE).

## Credits

Built with [ESP-IDF](https://github.com/espressif/esp-idf) and [LVGL](https://lvgl.io/). Author: Fabio Pellizzaro.
