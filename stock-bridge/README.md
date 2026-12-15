# FHS PRO v1.1.1 · Snapmaker U1 setup

[Polski](INSTALACJA_PL.md) · [Release files](https://github.com/wlodeka/Filament_HUB_Station/releases/tag/v1.1.1)

Use the same GUITION firmware for both modes. Connect FHS PRO to Wi-Fi and set the Spoolman address. For an existing GUITION, export settings and use **Firmware & OTA → firmware.bin**. Keep the station powered through restart.

## PAXX12 · direct connection

1. Use the same Spoolman server in FHS and in the printer's SpoolLink configuration. Set **Spoolman Tag Storage → Card UIDs**. Spoolman native tags have not been verified.
2. Check AFC-Lite mapping. For NFC assignment select **RFID External** in Firmware Config.
3. In the FHS WebPanel open **Snapmaker U1**, enable integration, choose **PAXX12**, enter Moonraker (e.g. `http://printer.local:7125`), enable PAXX12 Assign and save. Check the four heads. No extra container is required.

## STOCK · original U1 firmware

Keep the printer firmware unchanged. The verified profile is U1 2.2.0.262 Public Beta with Moonraker 2.2.0. Install Stock Bridge once on an ARM64 or AMD64 Docker server that can reach the U1 and Spoolman. Use a trusted LAN. Keep port 8095 private. Avoid shared proxies. Run one instance per printer and keep the named data volume.

Download and unpack `stock-bridge-v1.1.1.zip`. Use the following three settings. Replace all examples with your own addresses.

| Setting | Enter |
|---|---|
| U1_URL | U1 Moonraker URL including port, e.g. `http://printer.local:7125` |
| SPOOLMAN_URL | Same URL as FHS, e.g. `http://inventory.local:7912` |
| FHS_CLIENT_IPS | Fixed GUITION IP without port. Add the administrator IP after a comma to see diagnostics. |

**Compose** — In the extracted stock-bridge folder copy `.env.example` to `.env`, edit the three values and run `docker compose up -d`. Optionally set FHS_LISTEN_IP to the server's LAN address. Use U1_API_KEY only if required. If the bridge needs an alternate route to the same inventory, FHS_SPOOLMAN_URL must match the address seen by FHS.

**Portainer** — On Docker Standalone choose **Stacks → Add stack → Web editor**. Paste portainer.yaml, set the three environment variables above and choose **Deploy the stack**. Both methods use `ghcr.io/wlodeka/fhs-stock-bridge:v1.1.1`, volume stock-bridge-data and automatic restart unless manually stopped.

In FHS open **Snapmaker U1**, enable integration, select **STOCK**, enter the Bridge URL (e.g. `http://bridge.local:8095`) and save. From an allowed computer open that address followed by `/v1/diagnostics`. Look for environment=stock, motion_online=true, inventory=true and accounting_active=true.

## Assign and switch

On GUITION tap ID on a head, or select a spool by ID on the main screen and tap Assign. In WebPanel use Assign by ID. Check the head, ID and filament before confirming. Neither a tag nor weighing is required. For NFC use a unique active Card UIDs link and keep the tag on the reader. Check the printer before retrying an uncertain assignment.

When the printer firmware changes, select the matching mode in FHS. Both addresses are saved. Leave the container running. No terminal or .env changes are needed. Native accounting suspends Bridge accounting (environment=native, accounting_active=false). When detection is inconclusive or U1 is offline, the bridge waits. Only verified STOCK resumes accounting. Do not run a second usage tracker.

## Update an existing installation

Wait until printing and settlement finish. Keep the existing project name, directory, .env, endpoints and volume. Never use `down -v`. Keep your previous version. For the standard Compose installation place the ZIP next to the running installation's compose.yaml and run from there on Linux with unzip installed.

```sh
umask 022
unzip -jo stock-bridge-v1.1.1.zip stock-bridge/update.sh -d . &&
sh ./update.sh
```

The script backs up settings and SQLite, checks integrity, restores umask 022 and sets application files to 0644. Stop on any error. Preserve custom Compose options via COMPOSE_PROJECT_NAME and COMPOSE_FILE. For Portainer, back up the stack and data volume while stopped, update the image in the **same stack**, retain variables and volume, then redeploy. Check history and channels in STOCK. The previous enabled setting works automatically. Explicit observe remains diagnostic only.

## Limits

The stock version check is a compatibility gate, not hardware attestation. The bridge requires the configured Moonraker version, the stock printer objects and proof that no native Spoolman/SpoolLink component or AFC objects are present. It checks again before writes. Do not run any other usage accounting integration for that printer while enabled.

Trap queues are independent physical extruders. Signed movement is counted in the observed print intervals. A disconnect, printer restart, bridge restart, uncertain interval or discontinuous position can require manual reconciliation. The stock streams do not supply a durable segment sequence or explicit per-segment print ownership. A reconnect keeps the session and matches replayed motion against per-head history. The bridge cannot reconstruct missing motion absent from the replay or reliably classify all manual movement that overlaps print-state transitions. Keep manual filament handling outside active prints and let terminal motion drain. A poll and native metadata command also cannot atomically lock the printer against a concurrent print start.

Local tests: python -m pip install -r requirements.txt, then python -m unittest -v in this directory.
