# Filament HUB Station PRO

## FHS EASY INSTALL FOR WINDOWS

**FHS PRO â€“ No Coding. No Hassle. Just Print.**

[**Download FHS_Easy_Install.exe for Windows x64**](https://github.com/wlodeka/Filament_HUB_Station/releases/download/v1.1.1/FHS_Easy_Install.exe) Â· [Requirements and safety checks](easy-install/README.md)

1. With the U1 idle, open the installer. Enter your Linux server IP, SSH credentials, U1 IP and FHS PRO IP. Verify the SSH fingerprint before accepting it.
2. Choose **QUICK INSTALL** for a new Spoolman or **BRIDGE ONLY** to keep your existing Spoolman. Select **INSTALL** and review the plan.
3. On **STOCK**, enable automatic accounting only after confirming no other tracker deducts filament for this printer. **PAXX12** uses native accounting without Stock Bridge.
4. Enter the displayed addresses in FHS PRO and verify connectivity on the device.

## FULL DUAL FIRMWARE SUPPORT

![STOCK](https://img.shields.io/badge/STOCK-FULLY_SUPPORTED-2EA44F?style=for-the-badge)
![PAXX12](https://img.shields.io/badge/PAXX12-FULLY_SUPPORTED-0078D4?style=for-the-badge)

### One device. One firmware. Two integration modes.

**No printer firmware modification required.**

### One device. One firmware. Two integration modes.

Full Spoolman integration with both original Snapmaker U1 firmware and PAXX12 extended firmware.

**Keep your original U1 firmware.** STOCK uses a small Docker service on your server. PAXX12 connects directly.

## QUICK USER GUIDE

- [**English – Download PDF**](https://github.com/wlodeka/Filament_HUB_Station/releases/download/v1.1.1/FHS_PRO_Quick_User_Guide_v1.1.1_EN.pdf)
- [**Polski – Pobierz PDF**](https://github.com/wlodeka/Filament_HUB_Station/releases/download/v1.1.1/FHS_PRO_Quick_User_Guide_v1.1.1_PL.pdf)

[Compatibility](#firmware-compatibility) · [Setup in English](stock-bridge/README.md) · [Instalacja po polsku](stock-bridge/INSTALACJA_PL.md)

**Smart filament management, real-world weighing, NFC identification and spectral color analysis — integrated with Spoolman and Snapmaker U1.**

## What is Filament HUB Station PRO?

Filament HUB Station PRO (FHS PRO) is a multifunctional desktop workstation designed to make everyday filament management easier, faster and more reliable.

Managing a growing collection of filament spools can become surprisingly time-consuming. Identical-looking spools may contain different materials, remaining filament quantities are not always accurately reflected in the inventory, and manufacturer-provided color information does not necessarily match the actual filament.

FHS PRO brings these tasks together in one compact device.

Place a spool on the scale, let the station identify its NFC tag, check its actual remaining filament weight, measure its color if necessary, and update the corresponding record in Spoolman.

Assign a spool to any of the four U1 toolheads by NFC or by its Spoolman ID, even while the spool stays in a dryer.

The station combines dedicated hardware, a 3.5-inch touchscreen and a responsive WebPanel in a single, practical filament management solution.

![Assembled FHS PRO with touchscreen, weighing platform and optical chamber](photo/device_fhs_04.jpg)

<p align="center">
  <img src="screenshot/main_page_readme/main_page_03.png" width="48%">
  <img src="screenshot/main_page_readme/main_page_01.png" width="48%">
</p>

![WebPanel Dashboard with the scale, the current spool and U1](screenshot/main_page_readme/main_page_02.png)

## Why measure actual filament weight?

Slicers estimate filament consumption from the generated print job. These estimates are useful for planning, but they are not physical measurements of the filament remaining on a spool.

Over time, differences between estimated consumption and actual material usage can accumulate.

FHS PRO allows the user to correct the remaining filament quantity using a calibrated electronic scale.

The station measures the total spool weight, subtracts the known empty spool weight, displays the actual remaining filament mass and compares it with the value stored in Spoolman.

The inventory can then be updated directly from the touchscreen.

This makes it easier to select suitable spools, check whether enough material is available for a planned print and manage partially used filament without relying solely on calculated consumption.

## Key features

- Electronic filament scale with weight calibration, manual tare and automatic empty-platform zero correction.
- Automatic NFC spool identification.
- Support for original Snapmaker RFID tags and supported NTAG215 tags.
- Direct integration with Spoolman inventory management.
- Registration of new filaments and spools.
- Updating the measured remaining filament weight.
- Recording filament drying information.
- Independent spectral color analyzer based on the AS7341 sensor.
- Optical calibration and adjustable measurement parameters.
- Basic and advanced HSV color correction.
- Manual RGB/HEX color editing.
- Assignment of measured colors to existing inventory records.
- Four-toolhead Snapmaker U1 monitoring and spool assignment with STOCK or PAXX12 firmware.
- Responsive WebPanel and local touchscreen interface.
- English and Polish language support.
- Configuration backup and restore, diagnostics and Wi-Fi firmware updates.

## Filament weighing and NFC identification

The station combines a 2 kg load cell, an Adafruit NAU7802 24-bit ADC and a PN532 NFC reader.

When a registered spool is placed on the weighing platform, FHS PRO retrieves its associated inventory information from Spoolman.

The touchscreen presents the manufacturer, material, filament name, stored color, actual remaining filament weight, inventory weight and the difference between the two values.

The user can update the inventory directly without manually searching for the spool in Spoolman.

The station can also operate as an independent electronic scale.

<p align="center">
  <img src="screenshot/main_page_readme/main_page_03.png" width="48%">
  <img src="screenshot/main_page_readme/main_page_08.png" width="48%">
</p>



![FHS PRO weighs a spool and displays remaining filament mass](photo/measurement_05.jpg)

## Spectral filament color analysis

One of the key extensions introduced by FHS PRO is an integrated spectral color analyzer.

An Adafruit AS7341 sensor measures light from a short filament sample inserted into a dedicated optical chamber inside the enclosure.

The analyzer uses eight visible spectral channels to calculate an approximate RGB and HEX color representation.

A dedicated calibration procedure, adjustable optical parameters, HSV correction and manual color editing allow the user to adapt the result to different filament characteristics.

The measured color can be used when registering a new filament or assigned to an existing filament in Spoolman.

Color measurement is also available independently of NFC identification and weighing.

FHS PRO is designed for practical filament identification and inventory management, rather than laboratory-grade colorimetry. Gloss, translucency, material properties and optical geometry can affect the result.

<p align="center">
  <img src="screenshot/main_page_readme/main_page_04.png" width="48%">
  <img src="screenshot/main_page_readme/main_page_06.png" width="48%">
</p>


![Filament sample measured on the assembled station](photo/measurement_06.jpg)

## Registering a new spool

Adding an unknown spool to the inventory is a guided process.

FHS PRO identifies the NFC tag and allows the user to link an existing spool, copy a spool, create a new spool from an existing filament or register an entirely new filament and spool.

The guided registration process combines filament parameters, optional spectral color measurement, nominal filament weight, empty spool weight and the actual measured weight.

The result is a linked inventory record in Spoolman containing the information needed for future identification and weight updates.

The complete registration workflow is available in the touchscreen interface and through the WebPanel.

## Snapmaker U1 integration

Choose the mode that matches the printer. Stock Bridge tracks filament usage on original U1 firmware. On PAXX12 the native integration handles consumption and the bridge automatically suspends its own accounting. Both modes were tested on a physical U1.

### Firmware compatibility

| Feature | STOCK | PAXX12 |
|---|:---:|:---:|
| Spoolman integration | Yes | Yes |
| External RFID reader | Yes | Yes |
| Spool weighing | Yes | Yes |
| Remaining weight correction | Yes | Yes |
| Color Analyzer | Yes | Yes |
| NFC spool assignment | Yes | Yes |
| Manual assignment by Spoolman ID | Yes | Yes |
| Automatic filament consumption tracking | Yes | Yes |
| Touchscreen and WebPanel | Yes | Yes |
| Stock Bridge required | Yes | No |

You can also use the workstation independently of the printer. See the [U1 guide](docs/U1_INTEGRATION.md) for tag settings, examples and screenshots.

![WebPanel shows Snapmaker U1 status and filament assignments](screenshot/main_page_readme/main_page_05.png)

## Touchscreen and WebPanel

The FHS PRO Signature interface provides a consistent visual experience across the integrated 480 × 320 touchscreen and the responsive WebPanel.

The touchscreen is designed for everyday operations directly at the workstation.

The WebPanel provides convenient access to inventory workflows, printer monitoring, spectral color analysis, device configuration, diagnostics and firmware management from a computer, tablet or smartphone.

Both interfaces support English and Polish.

## Hardware

The current release officially supports the GUITION JC3248W535 ESP32-S3 touchscreen platform.

The principal hardware components are:

- GUITION JC3248W535, 3.5-inch touchscreen.
- PN532 NFC reader.
- Adafruit NAU7802, product ID 4538.
- 2 kg load cell.
- Adafruit AS7341 spectral sensor, product ID 4698.
- Speaker for audible feedback.
- USB-C power connection.
- 3D-printed enclosure and dedicated optical measurement chamber.

Refer to the bill of materials, wiring diagram and hardware documentation for construction details.

![FHS PRO Wiring Diagram](docs/schematics/FHS_PRO_wiring_diagram.png)

## Mechanical construction

The prototype uses an adapted version of the publicly available SpoolmanScale enclosure designed by FormFollowsFunction.

The original enclosure is available on [MakerWorld](https://makerworld.com/en/models/2713675-spoolmanscale).

A minor dimensional adjustment to the load cell mounting is required for the hardware configuration used in this project.

The original enclosure remains subject to its MakerWorld SDFL-C license.

The dedicated AS7341 optical measurement chamber is an original FHS PRO development. Its STL and STEP files are provided separately for users who wish to reproduce the optical assembly.

## Getting started

The project includes firmware installation files, a bill of materials, wiring documentation, calibration instructions and illustrated operating guides.

1. Assemble the documented hardware.
2. Install the GUITION firmware.
3. Configure Wi-Fi and the Spoolman connection.
4. Calibrate the electronic scale.
5. Calibrate the spectral color analyzer.
6. Optionally configure Snapmaker U1 integration.

The station is accessible through its touchscreen and local WebPanel at `http://fhs-pro.local`.

[Download FHS PRO v1.1.1 STABLE](https://github.com/wlodeka/Filament_HUB_Station/releases/tag/v1.1.1)

## Project documentation

- [Bill of materials](BOM/README.md)
- [Hardware and wiring](docs/HARDWARE.md)
- [Firmware installation](docs/INSTALLATION.md)
- [Build from source](docs/BUILD.md)
- [Touchscreen operating guide](docs/DEVICE.md)
- [Registering a spool on the touchscreen](docs/DEVICE_ADD_NEW_SPOOL.md)
- [WebPanel operating guide](docs/WEB_PANEL.md)
- [Registering a spool through the WebPanel](docs/WEB_PANEL_ADD_NEW_SPOOL.md)
- [Scale and optical calibration](docs/CALIBRATION.md)
- [Snapmaker U1 and Spoolman integration](docs/U1_INTEGRATION.md)
- [Backup and restore](docs/BACKUP_RESTORE.md)
- [Troubleshooting](docs/TROUBLESHOOTING.md)

## Project origin and acknowledgements

Filament HUB Station PRO is an independently developed open-source derivative of [SpoolmanScale by Niko11111](https://github.com/Niko11111/SpoolmanScale).

The project builds on its original weighing, NFC and inventory management foundations and extends them with dedicated GUITION hardware support, a redesigned interface, spectral color analysis, optical calibration, additional inventory workflows and advanced Snapmaker U1 integration.

Special thanks to Niko11111 for making SpoolmanScale available to the community.

Special thanks to [paxx12](https://github.com/paxx12) for his outstanding work on the [Snapmaker U1 Extended Firmware](https://github.com/paxx12-snapmaker-u1/SnapmakerU1-Extended-Firmware). Its Spoolman integration and AFC-Lite capabilities made the advanced printer integration of Filament HUB Station PRO possible.

Thanks also to FormFollowsFunction for the original enclosure design.

FHS PRO is an independent community project and is not an official Snapmaker product.

## License

Firmware and WebPanel source code are distributed under GNU GPL-3.0-or-later.
The original FHS PRO AS7341 optical chamber
(STL and STEP files) is licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

Third-party components and mechanical designs retain their applicable licenses.

See LICENSE and THIRD_PARTY_NOTICES.md for details.
