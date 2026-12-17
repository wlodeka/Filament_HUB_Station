"""Send the bundled Linux backend over a verified SSH channel."""
import base64
import hashlib
import json
import logging
import os
from pathlib import Path
import shlex
import socket
import time
import zlib

import paramiko

logging.getLogger("paramiko").addHandler(logging.NullHandler())
logging.getLogger("paramiko").propagate = False


class Stop(Exception):
    pass


def verify_host(server, key, ask):
    saved = Path(os.environ["LOCALAPPDATA"]) / "FHS Easy Install" / "known_hosts"
    trusted = False
    for path in (saved, Path.home() / ".ssh" / "known_hosts"):
        if path.exists():
            keys = paramiko.HostKeys(str(path))
            if keys.lookup(server):
                if not keys.check(server, key):
                    raise Stop("Host key mismatch. Check the server identity before reconnecting.")
                trusted = True
    if trusted:
        return
    fingerprint = base64.b64encode(hashlib.sha256(key.asbytes()).digest()).decode().rstrip("=")
    if not ask("Verify server identity",
               f"{server}   /   {key.get_name()}\n\nSHA256:{fingerprint}\n\n"
               "Compare this fingerprint with a trusted record from the server owner. "
               "Accept only an exact match. The public key will be saved on this PC.",
               "Trust this key"):
        raise Stop("Connection cancelled. No credentials sent.")
    saved.parent.mkdir(parents=True, exist_ok=True)
    with saved.open("a", encoding="ascii") as file:
        file.write(f"{server} {key.get_name()} {key.get_base64()}\n")


# No user input or secrets in the command line. Send code only after sudo has
# finished authenticating and the isolated Python interpreter requests it.
LOADER = r"""
import sys,os,base64,json,zlib,types
if sys.version_info < (3,9) or os.geteuid() != 0:
    print('FHS_REQUIREMENTS')
    sys.exit(1)
os.chdir('/')
print('FHS_SEND',flush=True)
files,argv,approved,packages,sole = json.loads(zlib.decompress(base64.b64decode(sys.stdin.buffer.readline())))
for name in ('planner','install'):
    module = types.ModuleType(name)
    sys.modules[name] = module
    exec(compile(files[name],name+'.py','exec'),module.__dict__)
import planner,install
def progress(value,text):
    print('FHS_PROGRESS '+json.dumps([value,text]),flush=True)
args = planner.parse(argv)
if not approved:
    progress(32,'Checking Linux, Docker, services and ports...')
    result = planner.plan(args)
    target,reason=install.install_target(args)
    if reason:
        result.update(status='Blocked',reason=reason,prerequisites_only=False)
    if result['status']=='Ready' or result['prerequisites_only']:
        progress(45,'Identifying the printer integration...')
        result['integration']=install.environment(args)
        conflict=install.accounting_conflict(result,result['integration'])
        if conflict:
            result.update(status='Blocked',reason=conflict,prerequisites_only=False)
else:
    args.progress=progress
    args.approved_mode=approved
    args.confirm_sole_tracker=sole is True
    args.approve_prerequisites=packages
    progress(62,'Repeating safety checks and preparing dependencies...')
    try:
        result=install.install(args)
    except install.subprocess.CalledProcessError as e:
        result=dict(status='Failed',reason='Command failed: '+str(e.cmd[0])+' (exit '+str(e.returncode)+'). Check permissions and package or registry access.')
    except (OSError,RuntimeError,install.subprocess.TimeoutExpired) as e:
        result=dict(status='Failed',reason=str(e) if isinstance(e,RuntimeError) else 'Server command failed or timed out. Check the server before retrying.')
print('FHS_RESULT '+json.dumps(result),flush=True)
"""


def request(ssh, payload, secret, ask, progress):
    command = "/usr/bin/python3 -I -B -c " + shlex.quote(LOADER)
    if ssh.get_username() != "root":
        command = "sudo -S -p '\nFHS_PASSWORD\n' -- " + command
    with ssh.open_session(timeout=15) as channel:
        channel.set_combine_stderr(True)
        channel.settimeout(45)
        channel.exec_command(command)
        pending = b""
        sent = prompted = False
        deadline = time.monotonic() + 3000
        while time.monotonic() < deadline:
            try:
                chunk = channel.recv(8192)
            except socket.timeout:
                if sent and ssh.is_active():
                    continue
                raise Stop("SSH timed out. Check the server before retrying.")
            if not chunk:
                break
            pending += chunk
            if len(pending) > 131072:
                raise Stop("Unexpected SSH response.")
            while b"\n" in pending:
                line, pending = pending.split(b"\n", 1)
                line = line.strip()
                if line == b"FHS_PASSWORD" and not sent:
                    if prompted:
                        raise Stop("Administrator authentication failed.")
                    if not secret[0]:
                        secret[0] = ask("Administrator access", "Enter the Linux account password for sudo.", "Continue", True)
                    if not secret[0]:
                        raise Stop("Administrator authentication cancelled.")
                    channel.sendall(secret[0].encode() + b"\n")
                    prompted = True
                elif line == b"FHS_SEND" and not sent:
                    channel.sendall(payload + b"\n")
                    channel.shutdown_write()
                    sent = True
                elif line.startswith(b"FHS_PROGRESS ") and sent:
                    progress(*json.loads(line[13:]))
                elif line.startswith(b"FHS_RESULT ") and sent:
                    return json.loads(line[11:])
                elif line == b"FHS_REQUIREMENTS":
                    raise Stop("The server needs Python 3.9 or newer and administrator access.")
    if not sent:
        raise Stop("Check that Python 3.9+ is installed and this account can use sudo without a terminal.")
    raise Stop("Server response interrupted. Check the server before retrying.")


def execute(data, ask, progress):
    server = data["host"]
    progress(8, "Connecting to the SSH server...")
    with socket.create_connection((server, 22), timeout=12) as sock, paramiko.Transport(sock) as ssh:
        ssh.start_client(timeout=15)
        verify_host(server, ssh.get_remote_server_key(), ask)
        progress(18, "Authenticating...")
        ssh.auth_timeout = 25
        if data["key"]:
            try:
                key = paramiko.PKey.from_path(data["key"], password=data["password"].encode() or None)
            except Exception:
                raise Stop("Cannot read the private key. Check its format and passphrase.") from None
            ssh.auth_publickey(data["user"], key)
        else:
            ssh.auth_password(data["user"], data["password"], fallback=False)
        if not ssh.is_authenticated():
            raise Stop("SSH authentication was not completed.")
        ssh.set_keepalive(15)
        secret = [None if data["key"] else data["password"]]
        argv = [data["mode"], "--host", server, "--u1", data["u1"], "--fhs", data["fhs"]]
        if data["mode"] == "bridge-only":
            argv += ["--spoolman", data["spoolman"], "--spoolman-port", data["port"]]
        files = {name: Path(__file__).with_name(name + ".py").read_text(encoding="utf-8")
                 for name in ("planner", "install")}

        def call(mode=None, packages=False, sole=False):
            body = json.dumps([files, argv, mode, packages, sole]).encode()
            return request(ssh, base64.b64encode(zlib.compress(body)), secret, ask, progress)

        progress(25, "Sending the read-only planner...")
        report = call()
        packages = report["prerequisites_only"]
        if report["status"] != "Ready" and not packages:
            raise Stop(report["status"] + ": " + report["reason"])
        mode = report.get("integration")
        if mode not in ("stock", "native"):
            raise Stop("Cannot verify printer integration. Check the U1 address and Moonraker access.")
        if mode == "native" and data["mode"] == "bridge-only":
            return {"status": "Not required", "environment": "native"}
        host = report["host"]
        actions = ["Install Spoolman 0.27.1." if data["mode"] == "quick" else
                   f"Keep Spoolman at {data['spoolman']}:{data['port']} unchanged."]
        if mode == "stock":
            actions.append("Install Stock Bridge 1.1.1 with automatic filament accounting.")
        else:
            actions.append("Native integration detected. Skip Stock Bridge.")
        if packages:
            actions.insert(0, "Authorize APT to install missing Docker / Compose packages and repeat checks.")
        summary = (f"{server}   /   {host['os'].title()} {host['version']}   /   {host['architecture']}\n"
                   f"U1   {data['u1']}     FHS PRO   {data['fhs']}\n\n" + "\n\n".join(actions) +
                   "\n\nUse persistent storage and automatic startup.")
        progress(52, "Waiting for your approval...")
        if not ask("Review installation", summary, "Approve & install"):
            raise Stop("Cancelled. No installation was started.")
        progress(58, "Sending the approved installation plan...")
        sole = False
        if mode == "stock":
            sole = ask("Confirm automatic accounting",
                       "Stock Bridge will deduct filament from Spoolman. Confirm that the printer is idle "
                       "and no other Bridge, automation or service records usage for this U1, including "
                       "on other servers. If unsure, cancel.", "Confirm & enable")
            if not sole:
                raise Stop("Cancelled. No changes were made.")
        return call(mode, packages, sole)
