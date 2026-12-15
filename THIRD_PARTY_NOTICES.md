# Third-party notices and source provenance

## SpoolmanScale and FHS PRO

SpoolmanScale was created by Niko11111 and its contributors. The FHS fork is based on [SpoolmanScale v0.8.3, source commit 8fb32b1](https://github.com/Niko11111/SpoolmanScale/commit/8fb32b1238decbf98c7f49e4b69c3a20b95e354d). FHS PRO modifications were developed by wlodeka and project contributors. The firmware retains the upstream GPL-3.0-or-later license and its in-file attribution. The [full license](LICENSE) and corresponding release source are available alongside the firmware.

The clean release snapshot contains the firmware source, fonts/assets embedded in that source, pinned build configuration, partition table, build and installation scripts or instructions, and regression tests. The owner's private development history is separate. For v1.1.1, the GUITION firmware source differs from the hardware-approved build only at `FHS_EDITION_VERSION`. The Stock Bridge container installs [aiohttp](https://github.com/aio-libs/aiohttp) and its dependencies at build time. Their own notices and licenses apply.

| Area | Source comparison |
|---|---|
| Inherited from SpoolmanScale | Scale and tare handling, PN532 and tag infrastructure, Spoolman inventory operations, network/device configuration, local web server and OTA, UI and logging foundations. |
| Introduced in earlier FHS work | GUITION display and touch port, FHS touchscreen/WebPanel workflow, Polish localization and GUITION audio, and Snapmaker U1/Moonraker status and tool integration. |
| Added or expanded in FHS PRO | Signature presentation, AS7341 sensing/optical calibration and HSV corrections, measured color in the spool wizard and guarded color editing, selective NVS configuration backup/restore, U1 dashboard snapshot retention, and four-byte Snapmaker plus seven-byte NTAG215 Assign. |

## Build dependencies

Individual dependencies retain their own licenses. The versions below are the versions used by the GUITION build. See the [build profile](platformio.ini) and [build instructions](docs/BUILD.md) for reproduction.

| Component | Version and upstream source | Terms |
|---|---|---|
| Platform | [pioarduino 55.03.312-1](https://github.com/pioarduino/platform-espressif32/releases/tag/55.03.312-1) | Upstream platform terms. Build tooling is obtained separately. |
| Arduino core | [Arduino-ESP32 3.3.12](https://github.com/espressif/arduino-esp32/tree/3.3.12) | LGPL-2.1-or-later and library-specific terms. [License](licenses/Arduino-ESP32-LGPL-2.1.md) |
| ESP-IDF and precompiled SDK libraries | [ESP-IDF](https://github.com/espressif/esp-idf), build package 5.5.5+sha.b774170ff46 | ESP-IDF Apache-2.0 and individual component notices. See the platform release and SDK package metadata for the corresponding sources and configuration. |
| LVGL | [8.3.11](https://github.com/lvgl/lvgl/tree/v8.3.11) | MIT, with separate bundled-font and component terms. [License](licenses/LVGL-MIT.txt) |
| ArduinoJson | [7.4.3](https://github.com/bblanchon/ArduinoJson/tree/v7.4.3) | MIT. [License](licenses/ArduinoJson-MIT.txt) |
| Arduino_GFX | [1.6.9](https://github.com/moononournation/Arduino_GFX/tree/v1.6.9) | BSD terms in the pinned tag. [License](licenses/Arduino-GFX-BSD.txt) |
| Adafruit PN532 | [1.3.4](https://github.com/adafruit/Adafruit-PN532/tree/1.3.4) | BSD terms. [License](licenses/Adafruit-PN532-BSD.txt) |
| Adafruit NAU7802 | [1.0.8](https://github.com/adafruit/Adafruit_NAU7802/tree/1.0.8) | BSD terms. [License](licenses/Adafruit-NAU7802-BSD.txt) |
| Adafruit BusIO | [1.17.4](https://github.com/adafruit/Adafruit_BusIO) | MIT. [License](licenses/Adafruit-BusIO-MIT.txt) |
| Montserrat | [Montserrat project](https://github.com/JulietaUla/Montserrat), including glyph assets based on the LVGL font | SIL Open Font License 1.1. [Current upstream notice](licenses/Montserrat-OFL-1.1.txt) |

Spoolman, SpoolLink, AFC-Lite and paxx12 firmware are external integrations, with their own sources, credits and distribution terms. Firmware screenshots illustrating a Snapmaker printer interface are visual references to that software.

## Mechanical files

The main enclosure is based on the [SpoolmanScale enclosure by FormFollowsFunction](https://makerworld.com/en/models/2713675-spoolmanscale). The upstream project separates enclosure rights from its software license and identifies the model as MakerWorld Exclusive under Standard Digital File License – Community Use. The load-cell mounting requires a dimensional adjustment for this build.

The [AS7341 optical chamber](docs/mechanical/optical_chamber/README.md) is a separate FHS PRO mechanical design. The firmware GPL-3.0-or-later grant applies to the firmware and WebPanel source.
