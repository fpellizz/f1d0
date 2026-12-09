# Running F1d0 on a Li-ion / LiPo battery

> **Status: design notes, not built or tested yet.** Values marked *unverified* come from distributor data or general knowledge; check the datasheets of the exact modules you buy.

## Summary

The Waveshare ESP32-C6-LCD-1.47 has **no battery connector, no charger and no battery-sense circuit**, but a single-cell battery can be added with an external module. Recommended options, best first:

1. **Charger + 5 V boost module** (IP5306 "power bank" type) into the `5V` pin **through a Schottky diode**. Keeps 5 V for the optional radar and a future audio amplifier.
2. **TP4056 (with protection) + MT3608 boost** to 5 V, same wiring. Cheaper, but no real power path and limited current.
3. **Cell into the LDO input** (3.0-4.2 V on the 5 V rail, with a power-path circuit). Most efficient, but **the 5 V radar will not work**.
4. **A USB power bank** on the board's USB-C. No wiring, but no battery level reading and some power banks switch off at low load.

## What is on the board

From the [official schematic](https://files.waveshare.com/wiki/ESP32-C6-LCD-1.47/ESP32-C6-LCD-1.47_schemetics.pdf):

- **USB-C VBUS is wired straight to the `5V` header pin** (only a 2.2 µF capacitor, no diode, no fuse). Powering the `5V` pin while USB is plugged in puts two sources in parallel and back-feeds the PC or charger: **always use a diode**.
- **LDO ME6217C33M5G**: `5V` rail to `3V3`, 800 mA max, about 180 mV dropout at 300 mA (*unverified*, distributor data). The display backlight runs from `3V3`.
- The `3V3` pin is the LDO output: do not feed a battery there.

## Option 1 wiring (recommended)

![Battery wiring diagram](schema-battery.png)

```
protected LiPo ── BAT  [charger + 5 V boost module]  OUT 5V ──►|── board 5V pin
                                                          (SS34 Schottky)
                ── GND ─────────────────────────────────────────── board GND
```

- Charge through the **module's** USB port; the board's USB-C stays for flashing and the serial monitor.
- The diode drops about 0.3 V: the board gets about 4.7 V, enough for the LDO and the radar (radar minimum voltage *unverified*).
- IP5306-type modules can switch off below about 45-50 mA of load (*unverified*); F1d0 draws more than that.

## Battery level

- Free pin: **GPIO3 = ADC1 channel 3** on the ESP32-C6.
- Divider **100 kΩ / 100 kΩ** from the protected cell `BAT+` (before the boost and the diode) to GPIO3, plus **100 nF** from GPIO3 to GND: 4.2 V becomes 2.1 V, within the 0-3.3 V range of `ADC_ATTEN_DB_12`. Drain about 21 µA (1 MΩ / 1 MΩ: about 2 µA).
- Firmware (not written yet): `adc_oneshot` with curve-fitting calibration, averaged over about a minute, voltage-to-percent table. The reading is not reliable while charging: use the module's charge-status pin on another GPIO if you want a "charging" icon.

## Expected runtime

Estimates, *not measured* (Wi-Fi + BLE always on, display on):

| Cell (≈85 % usable) | Boost, no radar (≈190 mA) | Boost, with radar (≈320 mA) | Direct to LDO (≈120 mA) |
|---|---|---|---|
| 1000 mAh | ~4.5 h | ~2.5 h | ~7 h |
| 2000 mAh | ~9 h | ~5.5 h | ~14 h |

Firmware changes that would extend it: Wi-Fi `WIFI_PS_MAX_MODEM` with a longer listen interval, automatic light sleep (`CONFIG_PM_ENABLE`), CPU at 80 MHz, a lower BLE scan duty cycle, backlight fully off while sleeping, LED off on battery, and a low-battery warning followed by deep sleep below about 3.3 V.

## Safety

- Use **protected cells only** (built-in PCM or a DW01 + 8205 board), never bare cells.
- JST-PH battery plugs have no standard polarity: check with a multimeter before connecting.
- Charge current at most 1C, better 0.5C (TP4056: 1 A with R_PROG 1.2 kΩ; about 2 kΩ gives about 580 mA for 500-600 mAh cells).
- Never connect the cell directly to the `5V` or `3V3` pins.
- Do not charge below 0 °C or above 45 °C; keep the cell away from heat and pressure inside the enclosure.

## Sources

- [Waveshare wiki](https://www.waveshare.com/wiki/ESP32-C6-LCD-1.47) and [schematic](https://files.waveshare.com/wiki/ESP32-C6-LCD-1.47/ESP32-C6-LCD-1.47_schemetics.pdf)
- [ESP32-C6 datasheet](https://www.espressif.com/sites/default/files/documentation/esp32-c6_datasheet_en.pdf) (ADC range, power consumption)
- ME6217C33M5G dropout: distributor data ([LCSC](https://www.lcsc.com/product-detail/C427602.html))
