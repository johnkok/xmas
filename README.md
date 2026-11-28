# ESP-WROVER Christmas LED Panels

Firmware for an ESP-WROVER-DEV/ESP32 driving three chained 8×32 WS2812B panels. It provides illuminated-tree, walking-Santa, Santa-sleigh, detailed reindeer-flight, neon-greeting, and automatic-show animations plus a mobile-friendly control page hosted directly by the ESP32.

## Hardware

- ESP-WROVER-DEV module (the PlatformIO target is `esp-wrover-kit`)
- 3 × 8×32 WS2812B panels, chained data-out to data-in
- Regulated 5 V power supply sized for the panels (the firmware defaults to a 5 A power limit)
- 330–470 Ω resistor in series with the data line
- 1000 µF capacitor across 5 V and ground near the first panel
- Preferably a 74AHCT125/74HCT245 3.3 V-to-5 V data level shifter

Default connection:

| ESP32 | LED panels |
| --- | --- |
| GPIO 13 | DIN on panel 1 (through resistor/level shifter) |
| GND | Power-supply and panel GND |

Do **not** power 768 LEDs from the ESP32 board. Power the panels directly from the external 5 V supply, inject power at multiple points, fuse the supply, and connect all grounds together. At unrestricted full white, 768 LEDs can theoretically require about 46 A; size wiring and supply for the brightness/current limit you intend to use.

## Panel layout

The physical display is three vertical 8×32 panels mounted side-by-side. The default 270-degree artwork rotation provides a 32×24 logical canvas:

```text
[ panel 1 ] -> [ panel 2 ] -> [ panel 3 ]
[   8×32  ]    [   8×32  ]    [   8×32  ]
```

Each panel is assumed to start in its top-left corner and use serpentine rows. Edit `DISPLAY_ROTATION`, `DATA_PIN`, `SERPENTINE_ROWS`, `PANEL_ORDER_REVERSED`, `PANEL_FLIP_X`, or `PANEL_FLIP_Y` in `include/config.h` if the artwork orientation or wiring differs.

## Build and upload

Install [PlatformIO](https://platformio.org/), connect the board, then run:

```bash
cp include/config.example.h include/config.h
cp platformio.example.ini platformio.ini
pio run
pio run --target upload
pio device monitor
```

If your exact board uses another upload profile, change `board` in `platformio.ini`; `esp-wrover-kit` enables the WROVER module and PSRAM configuration.

## Over-the-air updates

The first upload must be performed over USB. After the device has joined Wi-Fi, upload subsequent firmware builds with:

```bash
pio run -e esp-wrover-kit-ota --target upload
```

The OTA environment connects to `xmas-lights.local` on port 3232. If mDNS is unavailable on your computer, replace `upload_port` in `platformio.ini` with the IP address printed in the serial monitor.

Before deployment, set the same private password in `OTA_PASSWORD` in `include/config.h` and the `--auth` value in `platformio.ini`. Both local files are ignored by Git. A failed OTA update leaves USB upload available for recovery.

## First-time setup (Wi-Fi station mode)

1. Set `WIFI_SSID` and `WIFI_PASSWORD` in `include/config.h`.
2. Optionally adjust `LED_INTENSITY_DEFAULT` and `LED_INTENSITY_MAX`. Values use FastLED's 1–255 scale.
3. Build, upload, and open the serial monitor.
4. Use the IP printed in the monitor or open `http://xmas-lights.local` on a device that supports mDNS.
5. Select an animation, LED intensity, and speed. Network credentials can subsequently be changed from the web page.

The device runs only as a Wi-Fi station and does not create its own access point. Display and web-supplied Wi-Fi settings are stored in ESP32 non-volatile memory. If saved credentials become invalid, update the defaults in `config.h`, erase the device's NVS/flash, and upload again.

## Daily schedule

The web page can enable a persistent daily LED on/off schedule. Overnight schedules are supported—for example, 17:00 to 01:00. Wi-Fi, the web interface, and OTA remain active while the LEDs are scheduled off. If the clock has not synchronized yet, the display remains on.

Time is synchronized from NTP. `TIMEZONE` in `include/config.h` defaults to Eastern European winter/summer time; change its POSIX timezone string if the controller is installed elsewhere. Equal on and off times mean the display stays on for the full day.

## Configuration and security

The web interface is intended for a trusted local network and does not provide authentication or TLS. Do not expose it directly to the internet. Avoid committing real Wi-Fi credentials to a public repository.

