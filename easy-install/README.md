# FHS Easy Install for Windows

FHS PRO - No Coding. No Hassle. Just Print.

[Download the Windows x64 installer](https://github.com/wlodeka/Filament_HUB_Station/releases/download/v1.1.1/FHS_Easy_Install.exe).
No local Python installation is needed. Use a trusted network and an idle printer.
The installer uses SSH on port 22 with a password or private key. Compare the
first host fingerprint with a trusted record. The Linux account needs root or
sudo access. Review the plan before approving changes.

**QUICK INSTALL** creates Spoolman. **BRIDGE ONLY** uses your existing Spoolman IP
and port. After moving from PAXX12 to STOCK on the same host, use BRIDGE ONLY
with the original Spoolman address. It creates a separate project under
`/opt/fhs-easy-install-bridge` and leaves Spoolman untouched.

**STOCK** requires confirmation that no other service deducts filament for this
printer. The installer checks local services, containers and Moonraker. It cannot
rule out external automation on another machine. Cancel if unsure. Existing
Bridges, including observe-mode installations, are never replaced.
**PAXX12** uses native accounting. Configure SpoolLink with the same Spoolman
address as FHS PRO and check it on the printer.

## Linux server requirements

ARM64 or AMD64. Accepted releases are Raspberry Pi OS 64-bit
(Bookworm or Trixie), Debian 12/13 and Ubuntu 22.04/24.04/26.04. Requires
Python 3.9+, systemd, ip, ps and dpkg. RFID MINI is optional.

## Optional command-line use

Replace the example IPv4 addresses with the server, printer and fixed GUITION
addresses. Run one read-only plan on the target Linux host.

```sh
python3 -B easy-install/planner.py quick --host 192.0.2.10 --u1 192.0.2.40 --fhs 192.0.2.20
python3 -B easy-install/planner.py bridge-only --host 192.0.2.10 --u1 192.0.2.40 --fhs 192.0.2.20 --spoolman 192.0.2.30
```

QUICK INSTALL creates Spoolman. Only confirmed STOCK needs a Bridge.
BRIDGE ONLY leaves the supplied
Spoolman unchanged and checks its HTTP /api/v1/info endpoint. Defaults are
`--bridge-port 8095`, `--spoolman-port 7912` and `--u1-port 7125`.

The JSON result is Ready (review only), Blocked or Cannot verify. Check for
hidden installations or other Docker engines separately. Use the local system
Docker context and a trusted LAN.

## Local installation

Only on an approved, idle target, run the chosen command as root replacing
`planner.py` with `install.py --install`. The installer checks Moonraker
using read-only requests before deployment. Unknown firmware stops installation.
For PAXX12/native, QUICK INSTALL keeps Spoolman alone and BRIDGE ONLY returns
`Not required` without installing anything.
For STOCK, add `--confirm-sole-tracker` only after verifying exclusive accounting.
Add `--approve-prerequisites` only to authorize missing Docker or Compose
packages via APT. The backend uses Docker's signed repository or distribution
Compose packages for docker.io. Conflicting runtimes require manual review.

Preflight runs again after prerequisites and image pulls. Only Ready permits
deployment. The installer writes /opt/fhs-easy-install/compose.yaml with
persistent volumes, automatic restart and these SHA-256 pins (Linux ARM64 and AMD64 indexes):

- `ghcr.io/donkie/spoolman:0.27.1@sha256:1ebb4f6a62c2e72a07f18b07ebfdbd96322f5bc2eb72570af3088f68d7c393b1` (QUICK INSTALL only)
- `ghcr.io/wlodeka/fhs-stock-bridge:v1.1.1@sha256:9f2f7e158e6aff79fccdf453a839c4b5902c2851ed062c4d1a946102e25dc485` (STOCK only, FHS_SETTLEMENT=auto)

`Installed` describes deployment only. The backend checks Spoolman over HTTP.
For STOCK, `bridge_internal` covers the local port and Bridge status, including
printer, inventory and active accounting. `stock_telemetry` requires a live motion
stream reported by Bridge. `fhs_client` stays unverified until tested separately
from the actual GUITION. Activation is checked at installation time.
If native integration appears after startup, only the unnecessary Bridge
resources are removed from a verified QUICK installation.

Failure removes only this attempt's labeled containers, network, volumes and
generated configuration. Incomplete cleanup retains the configuration for
review. Approved system packages and image caches remain. Never rerun over an
existing installation. The backend returns JSON and exits 0 only on success.

## Build from source

From the repository root on Windows x64 with Python 3.11, Paramiko 5.1.0 and PyInstaller 6.22.3:

```powershell
python -m PyInstaller --onefile --windowed --name FHS_Easy_Install --icon easy-install/fhs.ico --add-data "easy-install/fhs.ico;." --add-data "easy-install/planner.py;." --add-data "easy-install/install.py;." easy-install/windows.py
```

Fixture tests only: `python3 -B -m unittest discover -s easy-install`.
