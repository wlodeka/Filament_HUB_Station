# Changelog

## v1.1.1 STABLE

- One GUITION firmware for original Snapmaker U1 firmware with Stock Bridge and direct PAXX12 integration.
- Assign an active Spoolman spool by ID on the touchscreen or WebPanel. NFC assignment remains available.
- Stock Bridge tracks usage per physical head, preserves its SQLite history and suspends accounting when native integration is detected. Uncertain results stay available for review.
- Both connection addresses are retained. See [English setup](stock-bridge/README.md) or [Instalacja PL](stock-bridge/INSTALACJA_PL.md).

## v1.1.0 STABLE

The owner accepted beta.15 after physical testing on GUITION JC3248W535. This stable build changes the version identifier and packages the same firmware behavior, interface and hardware profile.

- GUITION touchscreen and responsive Signature WebPanel, with English first and Polish available.
- Spoolman spool identification, weighing, Create/Link wizard and guarded color assignment.
- AS7341 optical references, editable measured RGB/HEX, basic and advanced HSV correction, and sensor diagnostics.
- Versioned configuration backup and restore for supported settings and calibrations.
- Snapmaker U1 / paxx12 integration with live four-head status, RFID External checks and Assign for positively recognized four-byte original Snapmaker tags and seven-byte NTAG215 tags.
- `fhs-pro.local` as the factory WebPanel address, with direct IP access available.
- Diagnostic logging for interrupted OTA transfer and commit after complete multipart reception.
