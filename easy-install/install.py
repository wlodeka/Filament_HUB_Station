"""FHS Easy Install - local backend."""
import copy
import http.client
import json
import os
from pathlib import Path
import re
import secrets
import socket
import subprocess
import sys
import tempfile
import time
from urllib.request import urlopen

import planner

ROOT = Path("/opt/fhs-easy-install")
DOCKER = ("docker", "--host", "unix:///var/run/docker.sock")
BRIDGE = "ghcr.io/wlodeka/fhs-stock-bridge:v1.1.1@sha256:9f2f7e158e6aff79fccdf453a839c4b5902c2851ed062c4d1a946102e25dc485"
SPOOLMAN = "ghcr.io/donkie/spoolman:0.27.1@sha256:1ebb4f6a62c2e72a07f18b07ebfdbd96322f5bc2eb72570af3088f68d7c393b1"
OWNER = "io.fhs.install"
KEY = "9DC858229FC7DD38854AE2D88D81803C0EBFCD88"


def run(*cmd, timeout=30):
    env = {k: v for k, v in os.environ.items() if not k.startswith("COMPOSE_")}
    env.update(LC_ALL="C", DEBIAN_FRONTEND="noninteractive", NEEDRESTART_MODE="l")
    try:
        return subprocess.run(cmd, check=True, timeout=timeout, env=env, cwd="/",
                              stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True).stdout.strip()
    except subprocess.CalledProcessError as exc:
        if cmd[0] != "apt-get":
            raise
        detail = (exc.stderr or exc.stdout or "").strip().splitlines()
        reason = " ".join(detail[-3:]) or f"exit code {exc.returncode}"
        reason = re.sub(r"https?://\S+", "[repository]", reason)
        step = "simulation" if "--simulate" in cmd else "update" if "update" in cmd else "installation"
        raise RuntimeError(f"APT {step} failed: {reason[:350]}") from exc


def docker_source_present():
    directory = Path("/etc/apt/sources.list.d")
    paths = [Path("/etc/apt/sources.list"), *directory.glob("*.list"), *directory.glob("*.sources")]
    return any(p.exists() and "https://download.docker.com/linux/" in p.read_text() for p in paths)


def check_simulation(preview, installed, packages):
    # Inspect transactions first: --no-upgrade alone does not cover dependencies.
    new = set()
    for line in preview.splitlines():
        parts = line.split()
        if not parts or parts[0] not in ("Inst", "Conf", "Remv", "Purg"):
            continue
        if len(parts) < 2:
            raise RuntimeError("Incomplete APT simulation record: " + line[:120])
        action, name = parts[:2]
        package = name.split(":")[0]
        if action in ("Remv", "Purg"):
            raise RuntimeError(f"APT would remove {name}. Installation blocked.")
        if package in installed or (len(parts) > 2 and parts[2].startswith("[")):
            raise RuntimeError(f"APT would change installed package {name}. Installation blocked.")
        if action == "Inst":
            new.add(package)
        elif package not in new:
            raise RuntimeError(f"APT would configure an existing package: {name}.")

    text = " ".join(preview.split())
    modern = re.search(r"\bUpgrading:\s*(\d+)\s*,\s*Installing:\s*(\d+)\s*,\s*Removing:\s*(\d+)\b", text)
    classic = re.search(r"\b(\d+) upgraded,\s*(\d+) newly installed,\s*(\d+) to remove\b", text)
    summary = modern or classic
    if re.search(r"\b[1-9]\d* (?:downgraded|reinstalled|not fully installed or removed)\b|"
                 r"(?:Downgrading|Reinstalling):\s*[1-9]", text):
        raise RuntimeError("APT reports a downgrade, reinstall or unfinished package operation.")
    if summary:
        upgrades, additions, removals = map(int, summary.groups())
        if upgrades or removals:
            raise RuntimeError(f"APT would upgrade {upgrades} and remove {removals} package(s).")
        if additions < len(set(packages) - installed):
            raise RuntimeError(f"APT reports only {additions} new packages. Check the requested packages.")
        if new and additions != len(new):
            raise RuntimeError(f"APT lists {len(new)} new packages but reports {additions}.")
    elif not new or re.search(r"\b(?:upgraded|Upgrading|Removing|to remove|downgraded|Downgrading|reinstalled)\b", text):
        raise RuntimeError("Cannot verify APT package changes. " + text[:180])
    if new:
        missing = set(packages) - new - installed
        if missing:
            raise RuntimeError("APT did not plan installation of: " + ", ".join(sorted(missing)))


def prerequisites(host):
    rows = run("dpkg-query", "-W", "-f=" + r"${db:Status-Status} ${Package}\n")
    installed = {r.split()[1] for r in rows.splitlines() if r.startswith("installed ")}
    engine = not host["docker_cli"]
    if engine and (installed & {"docker.io", "docker-ce", "docker-ce-cli", "containerd",
                                "containerd.io", "runc", "podman-docker"}
                   or any(Path(p).exists() for p in ("/var/lib/docker", "/run/docker.sock",
                                                    "/etc/docker/daemon.json", "/var/lib/containerd"))):
        raise RuntimeError("Existing runtime or Docker data requires manual review")
    if installed & {"docker-compose-plugin", "docker-compose-v2", "docker-compose"}:
        raise RuntimeError("Existing Compose installation requires manual review")
    distro = "ubuntu" if host["os"] == "ubuntu" else "debian"
    suite = planner.RELEASES[host["os"]][host["version"]]
    apt = ["apt-get", "-o", "APT::Update::Error-Mode=any"]
    with tempfile.TemporaryDirectory() as tmp:
        if not engine and "docker.io" in installed and suite != "bookworm":
            packages = ["docker-compose-v2" if distro == "ubuntu" else "docker-compose"]
        else:
            if not engine and not installed.intersection({"docker-ce-cli", "docker.io"}):
                raise RuntimeError("Unknown Docker package source")
            packages = ["docker-compose-plugin"]
            if engine:
                packages += ["docker-ce", "docker-ce-cli", "containerd.io"]
        if "docker-compose-plugin" in packages and not docker_source_present():
            # Use an ephemeral source, restricted to Docker's signing fingerprint.
            repo = f"https://download.docker.com/linux/{distro}"
            key = Path(tmp, "docker.asc")
            with urlopen(repo + "/gpg", timeout=15) as response:
                key.write_bytes(response.read(65536))
            sources = Path(tmp, "sources.list")
            original = Path("/etc/apt/sources.list")
            sources.write_text((original.read_text() if original.exists() else "") +
                               f"\ndeb [arch={host['architecture']} signed-by={key},{KEY}] "
                               f"{repo} {suite} stable\n")
            key.chmod(0o644)
            sources.chmod(0o644)
            Path(tmp).chmod(0o755)
            apt += ["-o", f"Dir::Etc::sourcelist={sources}"]
        run(*apt, "update", timeout=300)
        install = [*apt, "--no-remove", "--no-upgrade", "--no-install-recommends",
                   "install", *packages]
        preview = run(*install, "--simulate")
        check_simulation(preview, installed, packages)
        run(*install, "-y", timeout=600)


def environment(args):
    # Match the firmware evidence accepted by Stock Bridge v1.1.1.
    def get(path):
        return planner.read_json(args.u1, args.u1_port, path, 524288)["result"]

    try:
        info = get("/server/info")
        cfg = get("/server/config")["config"]
        objects = get("/printer/objects/list")["objects"]
        version = info["moonraker_version"]
        groups = [info["components"], info["failed_components"], objects]
        if (not isinstance(cfg, dict) or not isinstance(version, str) or
                not all(isinstance(group, list) and all(isinstance(x, str) and x.strip()
                        for x in group) for group in groups)):
            return None
        names = [*cfg, *groups[0], *groups[1], *objects]
        if "paxx12" in version.lower() or any(
                n.strip().lower().startswith(("spoolman", "spoollink", "afc", "paxx12"))
                for n in names):
            return "native"
        if version.removeprefix("v") == "2.2.0" and {"print_task_config", "filament_detect"} <= set(objects):
            return "stock"
    except (OSError, ValueError, TypeError, KeyError, RecursionError, http.client.HTTPException):
        pass
    return None


def accounting_conflict(report, mode):
    if mode == "stock" and report.get("host", {}).get("possible_tracker"):
        return "Another filament tracker may be installed. Resolve it before enabling STOCK accounting."


def compose(args, project, native=False):
    quick = args.mode == "quick"
    public = f"http://{args.host if quick else args.spoolman}:{args.spoolman_port}"
    labels = {OWNER: project}
    bridge = {
        "image": BRIDGE, "restart": "unless-stopped", "labels": labels,
        "read_only": True, "cap_drop": ["ALL"], "init": True,
        "security_opt": ["no-new-privileges:true"],
        "ports": [f"{args.host}:{args.bridge_port}:8095"],
        "volumes": ["bridge-data:/data"],
        "environment": {
            "U1_URL": f"http://{args.u1}:{args.u1_port}",
            "SPOOLMAN_URL": "http://spoolman:8000" if quick else public,
            "FHS_SPOOLMAN_URL": public, "FHS_SETTLEMENT": "auto",
            "FHS_CLIENT_IPS": f"{args.fhs},127.0.0.1",
        },
    }
    services = {"stock-bridge": bridge}
    volumes = {"bridge-data": {"labels": labels}}
    if quick:
        services["spoolman"] = {
            "image": SPOOLMAN, "restart": "unless-stopped", "labels": labels,
            "ports": [f"{args.host}:{args.spoolman_port}:8000"],
            "volumes": ["spoolman-data:/home/app/.local/share/spoolman"],
        }
        volumes["spoolman-data"] = {"labels": labels}
        bridge["depends_on"] = ["spoolman"]
    if native:
        del services["stock-bridge"], volumes["bridge-data"]
    else:
        bridge_labels = {**labels, "io.fhs.bridge": project}
        bridge["labels"] = volumes["bridge-data"]["labels"] = bridge_labels
    return {"name": project, "services": services, "volumes": volumes,
            "networks": {"default": {"labels": labels}}}


def install_target(args):
    separate = ROOT.with_name(ROOT.name + "-bridge")
    if separate.exists() or separate.is_symlink():
        return None, "A separate Bridge installation directory already exists."
    if ROOT.is_symlink():
        return None, "The installation directory is a symbolic link."
    if not ROOT.exists():
        return ROOT, None
    if args.mode != "bridge-only":
        return None, "An FHS installation directory already exists."
    # Only accept a native QUICK configuration at the supplied endpoint.
    config = ROOT / "compose.yaml"
    try:
        if not config.is_symlink() and config.is_file() and args.spoolman == args.host:
            current = json.loads(config.read_text(encoding="utf-8"))
            project = current["name"]
            quick = copy.copy(args)
            quick.mode = "quick"
            if (re.fullmatch(r"fhs-[0-9a-f]{24}", project) and
                    current == compose(quick, project, native=True)):
                return separate, None
    except (OSError, ValueError, TypeError, KeyError, RecursionError):
        pass
    return None, "Existing installation is not a matching Spoolman-only QUICK installation. Check the IP and port."


def rollback(project, bridge_only=False):
    # Never use down/prune. Only resources bearing this attempt's random label qualify.
    errors = []
    label = "io.fhs.bridge" if bridge_only else OWNER
    kinds = ("container", "volume") if bridge_only else ("container", "network", "volume")
    for kind in kinds:
        try:
            flags = ["-aq", "--no-trunc"] if kind == "container" else ["-q"]
            ids = run(*DOCKER, kind, "ls", *flags, "--filter", f"label={label}={project}")
        except (OSError, subprocess.SubprocessError):
            errors.append(kind)
            continue
        for item in ids.splitlines():
            try:
                force = ["-f"] if kind == "container" else []
                run(*DOCKER, kind, "rm", *force, item)
            except (OSError, subprocess.SubprocessError):
                errors.append(item)
    return errors


# Check the actual Bridge-to-inventory path without expanding LAN access.
PROBE = """import http.client,json
c = http.client.HTTPConnection('127.0.0.1', 8095, timeout=3)
c.request('GET', '/v1/status?schema=2')
r = c.getresponse()
s = json.loads(r.read(16384))
if r.status != 200 or s.get("bridge_online") is not True:
    raise SystemExit(1)
if s.get("environment") == "native" and s.get("accounting_active") is False:
    print("native")
elif s.get("environment") == "stock" and s.get("observe") is False and all(
        s.get(k) is True for k in ("online", "printer_online", "inventory", "motion_online", "accounting_active")):
    print("verified")
else:
    raise SystemExit(1)
"""


def verify(args, cli, native):
    for attempt in range(20):
        try:
            state = "native" if native else run(
                *cli, "exec", "-T", "stock-bridge", "python", "-c", PROBE, timeout=7)
            if state == "verified":
                with socket.create_connection((args.host, args.bridge_port), timeout=2):
                    pass
            elif state != "native":
                raise RuntimeError("Unexpected Bridge response")
            if planner.spoolman(args.spoolman or args.host, args.spoolman_port):
                return state
        except (OSError, subprocess.SubprocessError, ValueError, http.client.HTTPException):
            pass
        time.sleep(2)
    raise RuntimeError("Could not verify services, live STOCK telemetry or active accounting")


def outcome(state, config=None):
    native = state == "native"
    result = {"status": "Installed" if config else "Not required",
              "environment": "native" if native else "stock",
              "spoolman": "verified", "bridge_internal": "not required" if native else "verified",
              "stock_telemetry": "not applicable" if native else state,
              "fhs_client": "unverified", "accounting": "native" if native else "active"}
    if config:
        result["configuration"] = str(config)
    return result


def deploy(args, mode, target):
    progress = getattr(args, "progress", lambda *_: None)
    project = "fhs-" + secrets.token_hex(12)
    config = target / "compose.yaml"
    cli = (*DOCKER, "compose", "--project-name", project, "--file", str(config))
    target.mkdir(mode=0o700)
    started = False
    try:
        with config.open("x") as file:
            json.dump(compose(args, project, mode == "native"), file, indent=2)
        run(*cli, "config", "--quiet")
        progress(72, "Downloading pinned service images...")
        run(*cli, "pull", timeout=600)
        # Recheck after potentially slow pulls, before creating any services.
        fresh = planner.plan(args)
        if fresh["status"] != "Ready":
            raise RuntimeError(fresh["reason"])
        conflict = accounting_conflict(fresh, mode)
        if conflict:
            raise RuntimeError(conflict)
        if environment(args) != mode:
            raise RuntimeError("Printer integration changed or could not be verified")
        progress(84, "Starting services with persistent storage...")
        started = True
        run(*cli, "up", "-d", "--no-recreate", "--pull", "never", timeout=180)
        progress(92, "Verifying service connectivity...")
        state = verify(args, cli, mode == "native")
    except (Exception, KeyboardInterrupt) as exc:
        errors = rollback(project) if started else []
        if errors:
            raise RuntimeError(f"Check remaining {', '.join(errors)} resources for {project}") from exc
        config.unlink(missing_ok=True)
        target.rmdir()
        raise

    # Late native detection must never roll back a verified Spoolman.
    if state == "native" and mode == "stock":
        quick = args.mode == "quick"
        errors = rollback(project, bridge_only=quick)
        if errors:
            raise RuntimeError(f"Check remaining Bridge resources for {project}")
        if not quick:
            config.unlink()
            target.rmdir()
            return outcome(state)
        temporary = target / "spoolman.tmp"
        with temporary.open("x") as file:
            json.dump(compose(args, project, native=True), file, indent=2)
        temporary.replace(config)
    return outcome(state, config)


def install(args):
    target, reason = install_target(args)
    if reason:
        return {"status": "Blocked", "reason": reason}
    report = planner.plan(args)
    if report["status"] != "Ready" and not report["prerequisites_only"]:
        return report
    mode = environment(args)
    if not mode:
        return {"status": "Cannot verify", "reason": "Unknown printer integration"}
    if mode != getattr(args, "approved_mode", mode):
        return {"status": "Cannot verify", "reason": "Printer integration changed. Review a new plan."}
    if mode == "native" and args.mode == "bridge-only":
        return outcome(mode)
    if mode == "stock" and not getattr(args, "confirm_sole_tracker", False):
        return {"status": "Blocked", "reason": "Confirm Stock Bridge is the only usage tracker."}
    conflict = accounting_conflict(report, mode)
    if conflict:
        return {"status": "Blocked", "reason": conflict}
    if report["prerequisites_only"] and args.approve_prerequisites:
        prerequisites(report["host"])
        report = planner.plan(args)
        conflict = accounting_conflict(report, mode)
        if conflict:
            return {"status": "Blocked", "reason": conflict}
    if report["status"] != "Ready":
        return report
    try:
        enabled = run("systemctl", "is-enabled", "docker.service") == "enabled"
    except (OSError, subprocess.SubprocessError):
        enabled = False
    if not enabled:
        return {"status": "Cannot verify", "reason": "Docker startup is not enabled"}
    return deploy(args, mode, target)


if __name__ == "__main__":
    options = planner.parse(sys.argv[1:], install=True)
    try:
        if os.geteuid() != 0:
            raise RuntimeError("Installation requires local administrator privileges")
        result = install(options)
    except (subprocess.SubprocessError, OSError, RuntimeError, KeyboardInterrupt) as error:
        result = {"status": "Failed", "reason": str(error) or "Interrupted"}
    print(json.dumps(result, indent=2))
    sys.exit(0 if result["status"] in ("Installed", "Not required") else 1)
