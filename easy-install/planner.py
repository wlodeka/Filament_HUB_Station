"""Read-only FHS installation planner for Linux."""
import argparse
import http.client
import ipaddress
import json
import os
import platform
import re
import shutil
import signal
import subprocess
import sys
from pathlib import Path


def run(*args):
    return subprocess.run(args, check=True, timeout=5, stdin=subprocess.DEVNULL,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          text=True, env=dict(os.environ, LC_ALL="C")).stdout.strip()


RELEASES = {
    "debian": {"12": "bookworm", "13": "trixie"},
    "raspbian": {"12": "bookworm", "13": "trixie"},
    "ubuntu": {"22.04": "jammy", "24.04": "noble", "26.04": "resolute"},
}


def os_field(key):
    for line in Path("/etc/os-release").read_text().splitlines():
        if line.startswith(key + "="):
            return line.partition("=")[2].strip().strip("\"'")
    raise ValueError()


def local_ips():
    return {entry["local"] for device in json.loads(run("ip", "-j", "-4", "addr", "show"))
            for entry in device["addr_info"] if entry["family"] == "inet"}


def listeners():
    ports = set()
    for name in ("tcp", "tcp6"):
        lines = Path("/proc/net", name).read_text().splitlines()
        if not lines or "local_address" not in lines[0]:
            raise ValueError()
        for row in lines[1:]:
            fields = row.split()
            if fields[3] == "0A":
                ports.add(int(fields[1].split(":")[1], 16))
    return ports


def inventory(endpoint):
    rows = run("docker", "--host", endpoint, "ps", "-a", "--no-trunc", "--format", "{{json .}}")
    names, ports = [], set()
    for line in rows.splitlines():
        item = json.loads(line)
        names.extend([item["Names"], item["Image"], item["Labels"], item["Command"]])
        for low, high in re.findall(r":(\d+)(?:-(\d+))?->[\d-]+/tcp", item["Ports"]):
            ports.update(range(int(low), int(high or low) + 1))
    return "\n".join(names), ports


def timeout(*_):
    raise TimeoutError()


def read_json(ip, port, path, limit):
    # Wall-clock limit also covers a server that trickles individual bytes.
    conn = http.client.HTTPConnection(ip, port, timeout=3)
    previous = signal.signal(signal.SIGALRM, timeout)
    signal.alarm(5)
    try:
        conn.request("GET", path, headers={"Connection": "close"})
        response = conn.getresponse()
        if response.status != 200:
            return None
        body = response.read(limit + 1)
        return json.loads(body) if len(body) <= limit else None
    finally:
        signal.alarm(0)
        signal.signal(signal.SIGALRM, previous)
        conn.close()


def spoolman(ip, port):
    info = read_json(ip, port, "/api/v1/info", 16384)
    return (isinstance(info, dict) and isinstance(info.get("version"), str)
            and bool(info["version"].strip()) and isinstance(info.get("db_type"), str)
            and bool(info["db_type"].strip()))


def plan(args):
    blocked, unknown, actions = [], [], []
    host = {}
    quick = args.mode == "quick"
    result = {"mode": "QUICK INSTALL" if quick else "BRIDGE ONLY",
              "host": host, "proposed_actions": actions}

    def check(label, probe, *params):
        try:
            return probe(*params)
        except (OSError, subprocess.SubprocessError, ValueError, KeyError, IndexError,
                TypeError, RecursionError, http.client.HTTPException):
            unknown.append("Cannot check " + label)
            return None

    def detect(text):
        if not text:
            return
        if re.search(r"(?<![a-z0-9])spoolman(?![a-z0-9])", text, re.I):
            host["local_spoolman_detected"] = True
            if quick:
                blocked.append("Existing Spoolman detected")
        if re.search(r"spool[-_ ]?link|(?:spoolman|filament)[-_ ]?(?:tracker|usage|accounting)|"
                     r"moonraker[-_ ]?spoolman", text, re.I):
            host["possible_tracker"] = True
        if re.search(r"stock[-_ ]?bridge|fhs[-_ ]?bridge", text, re.I):
            blocked.append("Existing Stock Bridge detected")
        elif re.search(r"\bbridge\.py\b", text):
            unknown.append("Unidentified bridge.py process or container")

    host["os"] = check("OS", os_field, "ID")
    host["version"] = check("OS version", os_field, "VERSION_ID")
    host["architecture"] = check("architecture", run, "dpkg", "--print-architecture")
    if platform.system() != "Linux" or host["os"] not in (None, "debian", "ubuntu", "raspbian"):
        blocked.append("Unsupported OS")
    elif host["os"] and host["version"] and host["version"] not in RELEASES[host["os"]]:
        blocked.append("Unsupported OS version")
    if not host["os"] or not host["version"]:
        unknown.append("OS release is incomplete")
    if not host["architecture"]:
        unknown.append("Architecture unknown")
    elif host["architecture"] not in ("arm64", "amd64"):
        blocked.append("Unsupported architecture")
    addresses = check("host addresses", local_ips)
    if addresses is not None and args.host not in addresses:
        blocked.append("Host IP is not local")

    ports = check("TCP listeners", listeners)
    if ports is None:
        ports = set()
    processes = check("local processes", run, "ps", "-eo", "args=", "-ww")
    if processes:
        detect(processes.replace("--spoolman", ""))
    else:
        unknown.append("No process inventory")
    units = check("system services", run, "systemctl", "list-unit-files",
                  "--type=service", "--no-legend", "--no-pager")
    if not units:
        unknown.append("No system service inventory")
    detect(units)
    host["docker_cli"] = bool(shutil.which("docker"))
    host["context"] = None
    host["compose"] = None
    host["docker_engine"] = "Unverified"
    missing = []
    if os.getenv("DOCKER_HOST") or os.getenv("DOCKER_CONTEXT"):
        unknown.append("Unset Docker endpoint overrides before planning")
    elif not host["docker_cli"]:
        actions.append("Provide Docker Engine and Compose")
        missing.append("Docker required; container checks will run after approved installation")
    else:
        def context():
            ctx, = json.loads(run("docker", "context", "inspect"))
            if not ctx["Name"]:
                raise ValueError()
            host["context"] = ctx["Name"]
            return ctx["Endpoints"]["docker"]["Host"]

        endpoint = check("active Docker context", context)
        if endpoint not in ("unix:///var/run/docker.sock",
                                                        "unix:///run/docker.sock"):
            unknown.append("Local system Docker context required")
        else:
            try:
                host["compose"] = run("docker", "compose", "version", "--short")
            except subprocess.CalledProcessError:
                pass
            except (OSError, subprocess.TimeoutExpired):
                unknown.append("Cannot check Docker Compose")
            if not host["compose"]:
                missing.append("Compose unavailable")
                actions.append("Provide Docker Compose")
            elif not re.match(r"^v?([2-9]|[1-9][0-9]+)\.", host["compose"]):
                unknown.append("Unsupported Compose version")
            containers = check("Docker containers", inventory, endpoint)
            if containers is not None:
                host["docker_engine"] = "Reachable"
                detect(containers[0])
                ports.update(containers[1])

    inventory_ip = args.host if quick else args.spoolman
    if args.bridge_port == args.spoolman_port and (inventory_ip == args.host or inventory_ip in (addresses or ())):
        blocked.append("Spoolman and Bridge use the same host port")
    for port in [args.bridge_port] + ([args.spoolman_port] if quick else []):
        if port in ports:
            blocked.append(f"TCP port {port} is occupied")
    if args.bridge_port != 8095 and 8095 in ports:
        unknown.append("Identify the service on default Bridge port 8095")
    if quick and args.spoolman_port != 7912 and 7912 in ports:
        unknown.append("Identify the service on default Spoolman port 7912")
    url = f"http://{inventory_ip}:{args.spoolman_port}"
    if quick:
        actions.append(f"Plan new Spoolman at {url}")
    else:
        if not blocked and check("Spoolman endpoint", spoolman, inventory_ip, args.spoolman_port) is False:
            unknown.append("Spoolman endpoint not verified")
        actions.append(f"Use existing Spoolman at {url} unchanged")
    actions.append(f"Only for confirmed STOCK, plan Bridge at http://{args.host}:{args.bridge_port} "
                   f"with U1_URL=http://{args.u1}:{args.u1_port}, SPOOLMAN_URL={url}, "
                   f"FHS_CLIENT_IPS={args.fhs}")
    result["prerequisites_only"] = bool(missing and not blocked and not unknown)
    unknown.extend(missing)
    result["status"] = "Blocked" if blocked else "Cannot verify" if unknown else "Ready"
    result["reason"] = "; ".join(dict.fromkeys(blocked + unknown)) or "Plan ready for review"
    result["notice"] = "No installation performed. Accounting safety has not been assessed."
    return result


def address(value):
    ip = ipaddress.IPv4Address(value)
    if ip.is_unspecified or ip.is_multicast or ip.is_loopback or ip.is_reserved:
        raise argparse.ArgumentTypeError("Expected a unicast LAN IPv4 address")
    return str(ip)


def port(value):
    n = int(value)
    if not 1 <= n <= 65535:
        raise argparse.ArgumentTypeError("Port must be 1 through 65535")
    return n


def parse(argv, install=False):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    if install:
        parser.description = "FHS local installation backend"
        parser.add_argument("--install", action="store_true", required=True)
        parser.add_argument("--approve-prerequisites", action="store_true")
        parser.add_argument("--confirm-sole-tracker", action="store_true",
                            help="Confirm no other system accounts for this printer's filament usage")
    parser.add_argument("mode", choices=["quick", "bridge-only"])
    for name in ("host", "u1", "fhs"):
        parser.add_argument("--" + name, type=address, required=True)
    parser.add_argument("--spoolman", type=address, help="Existing Spoolman IP for bridge-only")
    parser.add_argument("--spoolman-port", type=port, default=7912)
    parser.add_argument("--bridge-port", type=port, default=8095)
    parser.add_argument("--u1-port", type=port, default=7125)
    args = parser.parse_args(argv)
    if (args.mode == "bridge-only") != bool(args.spoolman):
        parser.error("--spoolman is required only in bridge-only mode")
    return args


if __name__ == "__main__":
    report = plan(parse(sys.argv[1:]))
    print(json.dumps(report, indent=2))
    sys.exit({"Ready": 0, "Blocked": 1, "Cannot verify": 2}[report["status"]])
