# Operation

## Get online

Use the GUITION setup screens to choose English or Polish, set the timezone and join Wi-Fi. Under **Settings → Connectivity**, configure Spoolman and check the connection. Use the same LAN for the browser, FHS PRO and Spoolman. Open `http://fhs-pro.local/` or the device IP. You can enable or restrict WebPanel functions on the device. Configure a WebPanel password before enabling access to backup and restore.

## GUITION touchscreen

| Screen | What you can do |
|---|---|
| **Spool** | Check scale and inventory weights, tag identification, filament details and spool status. Use **Update Weight**, **Dried today**, **Tare** and the available spool actions. |
| **Snapmaker U1** | Check online, print and NFC candidate status, active toolhead and the four toolhead cards. Use guarded [Assign](U1_INTEGRATION.md). |
| **Color** | Measure, edit or assign an RGB/HEX result. In the new-spool wizard use **Use color** to return the result to the form. |
| **Settings** | Connectivity, spools and scale, display brightness and sleep, system and language, and analyzer calibration, optical parameters and correction. |

### Weigh a recognized spool

1. Use a tared, calibrated scale. Lift the spool off the platform before taring.
2. Place the spool on the tray and present its tag to the reader. Confirm the recognized Spoolman record and check the stored empty-spool weight. Compare gross, net and inventory values.
3. Use **Update Weight** only for the intended spool and inspect the feedback. The firmware checks the tag and weighing context. A tag on its own can identify a Spoolman record while the tray is empty. Identification by itself does not make an inventory weight write valid.
4. If you only need a live weight, use the scale without committing an inventory update. Optional automatic weight behavior uses the configured mode and weighing safeguards.

### Create or link a spool

For an unknown tag the touchscreen can offer **Link existing spool**, **Copy spool**, **New spool**, **New filament & spool**, or **Just weigh**, depending on the available context. Link to the intended record or create a new record from the appropriate template. Use the analyzer during the wizard to supply an optional color. Confirm the manufacturer, material, filament details and weights on the review screen before committing. A filament's nominal weight describes its rated full contents. The empty-spool weight describes the reel, not the weight currently on the tray.

## WebPanel

| Area | Workflows |
|---|---|
| **Dashboard** | Live mass, AS7341 health, last color, calibration, Wi-Fi, NFC, Spoolman, current spool and U1. When a transient U1 response fails, the last complete snapshot remains visible. An offline state marks it as last known data. |
| **Filaments & NFC** | Browse spool records, link or write a suitable writable NFC tag, create a spool from an existing or new filament, and use drying actions. Review the intended spool and tag format before writing. A recognized factory tag can be linked by UID without rewriting it. |
| **Snapmaker U1** | See printer, Spoolman, RFID External, AFC-Lite and mapping status. Save and test the Moonraker origin here. Choose STOCK with the Bridge address or PAXX12 with Moonraker. Confirm manual ID assignment here or on GUITION. |
| **Color Analyzer** | Measure, edit and copy HEX, calibrate, adjust optical parameters and HSV corrections, and inspect raw diagnostics. Use **Assign color** for the recognized spool or select an existing spool from the Spoolman inventory. |
| **Settings** | Language, hostname, access and connectivity, Spoolman, and NFC options. A saved language change applies after restart. |
| **System** | Session and retained logs, display captures, local firmware OTA, and configuration backup/restore. |

### Assign a measured color

Measure with a valid optical calibration, then review the resulting HEX and edit if needed. Choose either the recognized spool or a record from the inventory. Review the manufacturer, filament, material and old/new color on the confirmation screen. A successful color edit updates the linked **filament** record, so other spools using that filament share the new color. A multicolor filament may be excluded from this operation. This action is separate from Assign to a U1 toolhead.

### Tags and destructive actions

Use a supported writable tag for tag-writing operations. NTAG215 is suitable for the documented workflows. A factory Snapmaker MIFARE Classic tag can be used by positive identification and UID linking. Keep factory tag contents intact. Tag erase, inventory updates and restores are explicit operations. Review their target before confirming.
