# Installation

Use the [v1.1.1 release](https://github.com/wlodeka/Filament_HUB_Station/releases/tag/v1.1.1) for GUITION JC3248W535. The board-specific identifier is `FILAMENT-HUB:GUITION-JC3248W535:U1`. Verify downloads against `SHA256SUMS.txt` before using them. For example, on Windows use `Get-FileHash .\firmware.bin -Algorithm SHA256`.

After station setup, choose your U1 mode in [English](../stock-bridge/README.md) or [Polish](../stock-bridge/INSTALACJA_PL.md).

## First USB installation

1. Connect the GUITION with a USB data cable and identify its serial port. Close any monitor that is using the port. If automatic bootloader entry fails, follow the BOOT/RESET procedure for your board revision.
2. With esptool 5.x installed, write the combined factory image at address `0x0`. Run the following in the directory containing the extracted USB package and substitute your serial port.

```sh
python -m esptool --chip esp32s3 --port COMx write-flash 0x0 firmware.factory.bin
```

The USB package also provides individual images for programmers that require offsets.

| Address | File |
|---|---|
| `0x0000` | `bootloader.bin` |
| `0x8000` | `partitions.bin` |
| `0xE000` | `boot_app0.bin` |
| `0x10000` | `firmware.bin` |

Use one USB method. The factory image also covers intervening flash regions, so export configuration first when reinstalling an existing station. For ordinary updates use OTA to keep the current partition table and saved settings. [Espressif flashing documentation](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/flashing-firmware.html).

3. Power-cycle if required. English is preselected. Choose Polish if preferred, set the timezone and join Wi-Fi from the touchscreen. Enter the Spoolman address and any configured credentials. Check the IP on the device and open `http://fhs-pro.local/` or the displayed IP on the same LAN.
4. Confirm version v1.1.1 and verify the I²C peripherals. [Calibrate](CALIBRATION.md) before saving weights or relying on measured colors.

## Local OTA

1. Export a [configuration backup](BACKUP_RESTORE.md) when available.
2. Open **System → Firmware & OTA** in the WebPanel using the device IP, enable maintenance access if needed and authenticate if prompted.
3. Select the application-only `firmware.bin`, send it and keep the tab open and the station powered. The browser first transfers the file, then the station finishes verification and restarts.
4. Reopen the WebPanel and confirm the installed version. If the connection drops, check the installed version before trying again. An installation with older, too-small application slots requires the matching USB partition layout.

For rollback, keep a verified application image for the same GUITION edition and read [OTA troubleshooting](TROUBLESHOOTING.md#ota).
