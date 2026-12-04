# Backup & Restore

Use **System → Backup & Restore** in the WebPanel. The device requires maintenance access and a non-empty WebPanel password set on the display. Use the tool on a trusted LAN.

## Export

Download the JSON backup and keep it in a private location. It carries supported settings and versioned calibration sections. Sections cover device settings, scale calibration, optics and HSV, NFC, filament-manager configuration, Snapmaker U1, drying reminders, and display/audio/language settings. The optical section includes supported references, the active profile and both correction layers.

Passwords, access keys and tokens are excluded. Addresses and Wi-Fi network names can still identify your installation, so treat the file as private. This export is a configuration backup. Spoolman inventory and the printer's own settings have separate backup mechanisms.

## Restore

1. Upload the JSON file for validation. Review the preview and select the sections to restore. For example, select **Optics and HSV** and leave connectivity unchanged when transferring just the optical setup.
2. Confirm the selection and let the station restart. Restore can be blocked while the scale, color analyzer, OTA, NFC or printer assignment is busy.
3. Reconnect using the resulting device address and inspect the restore result. Verify scale and optical calibration with references, and check the server destinations and peripheral status.

Restore protects credentials already bound to a server from being carried over to a different address. Leave that manager section unselected when the preview or validation rejects its destination. On a replacement station, enter its Wi-Fi, WebPanel and backend credentials through settings as needed.
