# Filament HUB Station PRO

**A touchscreen filament scale, NFC workstation and optical color analyzer for Spoolman.**

FHS PRO runs on the **GUITION JC3248W535** with a 480 × 320 touchscreen. Its local WebPanel mirrors the main workflows. An optional integration with the Snapmaker U1 shows all four toolheads and can assign a linked spool from the external NFC reader.

[Stable firmware v1.1.0](https://github.com/wlodeka/Filament_HUB_Station/releases/tag/v1.1.0) · [Installation](docs/INSTALLATION.md) · [Bill of materials](BOM/README.md)

![FHS PRO WebPanel Dashboard demonstration](docs/screenshots/web-dashboard.png)

Dashboard demonstration with sample inventory data. [Touchscreen and printer screenshots](docs/screenshots/README.md).

## What it does

- Identify spools by NFC, weigh them and update remaining filament in Spoolman. Use the station as a scale without an inventory write when needed.
- Link a known spool, create a spool from an existing filament, or create a new filament and spool. The wizard can use a measured color.
- Measure filament with an AS7341 and use the approximate RGB/HEX result in Spoolman. The analyzer provides optical calibration, basic and advanced HSV correction and readout diagnostics. See [measurement limits](docs/CALIBRATION.md).
- Read original Snapmaker tags with four-byte UIDs and supported NTAG215 tags with seven-byte UIDs. Assign eligibility is checked separately from NFC recognition.
- Configure and operate the station from the Signature touchscreen and WebPanel. English is preselected and Polish is the second choice.
- Export and restore supported device settings and calibrations from the WebPanel.

## Compatibility

| Setup | Available workflows |
|---|---|
| Standalone or Snapmaker U1 with factory firmware | Weighing, NFC, color analysis and Spoolman workflows remain available on FHS PRO. Full direct printer integration requires the extended firmware below. |
| Snapmaker U1 with compatible paxx12 extended firmware | Moonraker status, SpoolLink inventory information, AFC-Lite tool mapping and guarded Assign to E0–E3 with RFID External. See the [integration guide](docs/U1_INTEGRATION.md). |

Use the GUITION JC3248W535, a local Wi-Fi network and a reachable Spoolman server. The documented station uses a PN532 in I²C mode, an Adafruit NAU7802 with a 2 kg bridge load cell and an Adafruit AS7341. The [hardware guide](docs/HARDWARE.md) records the verified GPIO and wiring information and the checks still needed for the physical assembly.

## Documentation

| Guide | Scope |
|---|---|
| [Hardware](docs/HARDWARE.md) and [BOM](BOM/README.md) | GPIO, I²C, wiring review and parts |
| [Installation](docs/INSTALLATION.md) | First USB programming and local OTA |
| [Operation](docs/OPERATION.md) | Touchscreen, WebPanel, weighing and spool workflows |
| [Calibration](docs/CALIBRATION.md) | Scale and optical references, color correction and limitations |
| [U1 integration](docs/U1_INTEGRATION.md) | Spoolman, SpoolLink, AFC-Lite, RFID External and tag compatibility |
| [Backup & Restore](docs/BACKUP_RESTORE.md) | Portable configuration, calibration and credential handling |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | Peripherals, networking, NFC, OTA and logs |
| [Build](docs/BUILD.md) and [changelog](CHANGELOG.md) | Rebuild the release from source and trace changes |

## Origin and credits

FHS PRO is an independently developed derivative of [SpoolmanScale by Niko11111](https://github.com/Niko11111/SpoolmanScale). It inherits the scale, NFC and inventory foundations, including PN532 and NAU7802 handling, Spoolman workflows, the local web server and firmware update infrastructure. The FHS project adds the GUITION port, English/Polish edition, Signature interface, AS7341 analysis and correction, configuration backup and restore, and the Snapmaker U1 workflow with guarded external-reader Assign. See the [source comparison and notices](THIRD_PARTY_NOTICES.md).

Special thanks to paxx12 for his extended Snapmaker U1 firmware. Its Spoolman integration and AFC-Lite capabilities made the advanced printer integration of Filament HUB Station PRO possible.

This is an independent community project. Snapmaker does not operate or endorse it. Firmware source is distributed under [GPL-3.0-or-later](LICENSE).
