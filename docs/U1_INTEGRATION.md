# Snapmaker U1 and Spoolman Integration

Filament HUB Station PRO connects the physical filament inventory with the digital inventory in Spoolman and the filament assignments used by Snapmaker U1.

Actual remaining filament weight is measured independently of slicer consumption estimates. NFC identification allows the correct inventory record to be located without manually searching the database.

With Stock Bridge or the native PAXX12 integration, FHS PRO can monitor the printer's four toolheads and assign recognized spools using an external NFC reader.

Both original Snapmaker RFID tags and supported NTAG215 tags are supported in the documented assignment workflow.

This makes filament management particularly convenient when using an external filament dryer or storage system.

The following screenshots demonstrate the integration between FHS PRO, Spoolman and the Snapmaker U1 filament management interface.

![The Snapmaker U1 touchscreen shows material and color for four slots.](../screenshot/integration_u1_spoolman/integration_01.png)

The Snapmaker U1 touchscreen shows material and color for four slots.

![The paxx12 Filament Manager shows the corresponding filament and spool records.](../screenshot/integration_u1_spoolman/integration_02.png)

The paxx12 Filament Manager shows the corresponding filament and spool records.

![The FHS PRO WebPanel shows mapping, RFID External and the Assign result.](../screenshot/integration_u1_spoolman/integration_03.png)

The FHS PRO WebPanel shows mapping, RFID External and the Assign result.

![Spoolman shows the linked spool and its remaining filament mass.](../screenshot/integration_u1_spoolman/integration_04.png)

Spoolman shows the linked spool and its remaining filament mass.

## Choose your connection

[English setup](../stock-bridge/README.md) · [Instalacja po polsku](../stock-bridge/INSTALACJA_PL.md)

Keep the original printer firmware for STOCK. For a direct connection use compatible [PAXX12 extended firmware](https://github.com/paxx12-snapmaker-u1/SnapmakerU1-Extended-Firmware) with SpoolLink and AFC-Lite. See the [Firmware Config guide](https://github.com/paxx12-snapmaker-u1/SnapmakerU1-Extended-Firmware/blob/develop/docs/firmware_config.md) for RFID External. Special thanks to paxx12 for making this integration possible.

## Assign from FHS PRO

1. Check the physical head E0–E3 and the displayed tool mapping. Use **ID** on that head, or **Assign by ID** in the WebPanel. Verify the spool details before confirming. Alternatively, select a spool by ID on the main screen and tap **Assign** on a head.
2. For NFC keep the tag on the reader and tap **Assign** on the desired head. Use a unique active Card UIDs link. Supported examples include four-byte Snapmaker MIFARE Classic and seven-byte NTAG215 UIDs. Keep factory tag contents intact.
3. Check the result on U1. If uncertain, inspect the mapping before retrying. The printer can refuse an operation, including during a print or pause. Assigning a head is independent of weighing or assigning a measured color.
