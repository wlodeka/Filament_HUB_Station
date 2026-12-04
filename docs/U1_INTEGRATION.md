# Snapmaker U1 integration

## Use the matching printer configuration

With Snapmaker factory firmware, use FHS PRO independently for weighing, NFC, color analysis and Spoolman. For the full direct status and Assign workflow use a compatible [paxx12 extended Snapmaker U1 firmware](https://github.com/paxx12-snapmaker-u1/SnapmakerU1-Extended-Firmware). Follow the upstream release instructions for the printer and consult its [Firmware Config guide](https://github.com/paxx12-snapmaker-u1/SnapmakerU1-Extended-Firmware/blob/develop/docs/firmware_config.md) for your version. Printer installation is separate from FHS PRO installation.

1. Configure FHS PRO to use your [Spoolman](https://github.com/Donkie/Spoolman) server. Configure the printer's Spoolman integration and SpoolLink to use that same server. Use the expected `extra.card_uids` tag storage format. Archive or correct only by the normal Spoolman workflow if duplicate associations exist.
2. Enable the compatible AFC-Lite four-head mapping. Check the E0–E3 cards and their T mappings. The physical toolhead is selected by its E channel.
3. Select **RFID External** in the printer's Firmware Config when using FHS as the reader for Assign. Verify the mode, Klipper readiness and online state in the FHS WebPanel.
4. Save the Moonraker origin in FHS PRO under **Snapmaker U1**, for example `http://printer.local:7125`, and test the address. Enable the optional Assign feature if you need it.

## Assign from FHS PRO

1. Let the printer reach a confirmed standby state. Keep the spool and tag in place through confirmation. A supported read must be fresh and resolve unambiguously to the active linked spool.
2. On the GUITION, open **Snapmaker U1**, choose the intended head and verify the E/T mapping and spool in the confirmation. Confirm once.
3. Check the success/readback message and the updated toolhead and filament display. If the result is uncertain, check the current mapping on U1 and in Spoolman before another request.

Supported Assign examples are positively recognized original Snapmaker MIFARE Classic tags with **four-byte UIDs** and compatible NTAG215 tags with **seven-byte UIDs**. The reader sends the actual UID bytes in their original order, including leading zeroes, under the RFID External `CARD_UID` contract. FHS does not add filament payload fields to that request. The printer resolves the association.

Assign requires fresh printer/RFID snapshots, verified RFID External, compatible AFC-Lite and E/T mapping, a current reader candidate and a one-to-one inventory link. An unrecognized or stale candidate, an ambiguous or archived association, a changed tag, an incompatible configuration or a busy printer stops the operation. Confirmation and post-write readback are part of the workflow. The station cannot prevent a print from starting between validation and a printer request.

For factory tag linking use the existing UID association. Keep the tag's physical contents intact. Assign on the printer and **Assign color** on the inventory filament are separate operations.
