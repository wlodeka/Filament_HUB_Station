# Troubleshooting

## Wi-Fi and WebPanel

Use the device IP from the LCD if `fhs-pro.local` cannot be resolved. Check that the browser and station are on the same LAN and that client isolation is disabled. A configured custom hostname or disabled mDNS changes name availability. Also check the WebPanel access gate and its password before diagnosing a route failure.

## Scale, NFC and analyzer

| Symptom | Check |
|---|---|
| Peripheral missing | Verify power and a common ground, SDA on GPIO17, SCL on GPIO18, and 3.3 V logic. Correct addresses are PN532 `0x24`, NAU7802 `0x2A`, AS7341 `0x39`. Use the on-device or WebPanel diagnostic scan. |
| Scale drifts or refuses a write | Check the mechanical mounting, empty tare and calibration factor, live tag and weight, and stored empty-spool mass. Compare a known reference mass. |
| NFC unreadable or unlinked | Check I²C mode, placement and backend connectivity. Inspect reader output before linking the intended inventory record. A recognized tag can still lack a unique eligible spool link. |
| Color measurement unavailable | Check detector presence, closed chamber, valid empty/white/black references and the current optical profile. The raw diagnostic view reports the last session and channel levels. |
| Assign unavailable | Check [mode and addresses](U1_INTEGRATION.md), the active spool and channel. For NFC check the unique tag link and, on PAXX12, RFID External. For ID check the preview and mapping. |

## OTA

Verify the release SHA-256, GUITION target and application-only filename. Use the IP, keep power and Wi-Fi stable and keep the tab open through verification. If the browser loses the connection, use the displayed link to check the running version. If transfer progress halts, note the approximate point and inspect the station's logs for the processed bytes, socket state and write or verification error. When an older partition layout is too small, use the compatible USB package after backing up configuration.

## Logs and resets

Open **System → Logs** for session and retained logs, or attach a serial monitor at **115200 baud** with the correct USB port. Save the log externally so a reboot does not erase the host's record. Look for firmware/board identification, `GUITION status`, I²C probe results, heap and PSRAM values, and OTA events. The boot log and analyzer diagnostics can report the last reset reason or context. Remove Wi-Fi names, IP addresses, spool records, tag UIDs and local file paths before sharing diagnostic captures.
