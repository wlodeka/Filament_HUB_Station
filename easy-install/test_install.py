"""Simulated Linux, APT, Docker and network. Writes only under a temporary root."""
import io
from contextlib import redirect_stdout
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import install as i
import planner


def args(mode="quick", approve=False, sole=True):
    opts = [mode, "--install", "--host", "192.0.2.10", "--fhs", "192.0.2.20",
            "--u1", "192.0.2.40"]
    if mode == "bridge-only":
        opts += ["--spoolman", "192.0.2.30"]
    if sole:
        opts.append("--confirm-sole-tracker")
    if approve:
        opts += ["--approve-prerequisites"]
    return planner.parse(opts, install=True)


class Installation(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name, "new")
        self.config = self.root / "compose.yaml"

        def fake(target, **kw):
            mock = patch(target, **kw)
            self.addCleanup(mock.stop)
            return mock.start()

        fake("install.ROOT", new=self.root)
        fake("subprocess.run", side_effect=AssertionError("Unexpected system command"))
        fake("install.urlopen", side_effect=AssertionError("Unexpected download"))
        fake("install.time.sleep")
        self.socket = fake("install.socket.create_connection")
        self.http = fake("http.client.HTTPConnection")
        self.info = dict(moonraker_version="2.2.0", components=[], failed_components=[])
        self.config_keys = {}
        def printer(ip, port, path, limit):
            self.assertEqual((ip, port), ("192.0.2.40", 7125))
            return {"result": {"/server/info": self.info, "/server/config": {"config": self.config_keys},
                               "/printer/objects/list": {"objects": ["print_task_config", "filament_detect"]}}[path]}
        self.printer = fake("planner.read_json", side_effect=printer)
        self.status = dict(environment="stock", online=True, motion_online=True, bridge_online=True, printer_online=True, inventory=True,
                           observe=False, accounting_active=True)
        self.spoolman = fake("planner.spoolman", return_value=True)
        self.ready = dict(status="Ready", prerequisites_only=False)
        self.missing = dict(status="Cannot verify", prerequisites_only=True, host={})
        self.plan = fake("planner.plan", return_value=self.ready)
        self.cmd = fake("install.run", side_effect=self.command)
        self.removed = []
        self.fail_up = False

    def command(self, *cmd, **kw):
        if cmd == ("systemctl", "is-enabled", "docker.service"):
            return "enabled"
        self.assertEqual(cmd[:3], i.DOCKER)
        cfg = json.loads(self.config.read_text())
        if "compose" in cmd:
            self.assertIn(cfg["name"], cmd)
            if "up" in cmd and self.fail_up:
                raise subprocess.CalledProcessError(1, cmd)
            if "exec" in cmd:
                response = self.http.return_value.getresponse.return_value
                response.status = 200
                response.read.return_value = json.dumps(self.status).encode()
                try:
                    output = io.StringIO()
                    with redirect_stdout(output):
                        exec(cmd[-1], {})
                    return output.getvalue().strip()
                except SystemExit:
                    raise subprocess.CalledProcessError(1, cmd)
            return ""
        kind = cmd[3]
        if cmd[4] == "ls":
            label = "io.fhs.bridge" if self.status["environment"] == "native" and "spoolman" in cfg["services"] else i.OWNER
            self.assertEqual(cmd[-1], "label=" + label + "=" + cfg["name"])
            return "new-" + kind
        self.assertEqual(cmd[4], "rm")
        self.removed.append(cmd[-1])

    def test_quick(self):
        result = i.install(args())
        self.assertEqual(result["status"], "Installed")
        self.assertEqual(result["stock_telemetry"], "verified")
        self.assertEqual(result["accounting"], "active")
        self.assertEqual(result["bridge_internal"], "verified")
        self.assertEqual(result["fhs_client"], "unverified")
        cfg = json.loads(self.config.read_text())
        self.assertEqual(len(cfg["volumes"]), 2)
        for service in cfg["services"].values():
            self.assertEqual(service["restart"], "unless-stopped")
            self.assertEqual(service["labels"][i.OWNER], cfg["name"])
            self.assertRegex(service["image"], r"@sha256:[0-9a-f]{64}$")
        env = cfg["services"]["stock-bridge"]["environment"]
        self.assertEqual(env["FHS_SETTLEMENT"], "auto")
        self.assertEqual(env["SPOOLMAN_URL"], "http://spoolman:8000")
        self.spoolman.assert_called_once_with("192.0.2.10", 7912)
        self.assertEqual(i.install(args())["status"], "Blocked")

    def existing_quick(self):
        self.info["moonraker_version"] = "PAXX12"
        i.install(args())
        self.info["moonraker_version"] = "2.2.0"
        original = self.config
        saved = original.read_bytes()
        self.config = self.root.with_name("new-bridge") / "compose.yaml"
        opts = args("bridge-only")
        opts.spoolman = opts.host
        self.cmd.reset_mock()
        return opts, original, saved

    def test_add_bridge_after_native(self):
        opts, original, saved = self.existing_quick()
        result = i.install(opts)
        self.assertEqual(result["configuration"], str(self.config))
        bridge = json.loads(self.config.read_text())
        self.assertNotEqual(bridge["name"], json.loads(saved)["name"])
        self.assertEqual(list(bridge["services"]), ["stock-bridge"])
        self.assertEqual(list(bridge["volumes"]), ["bridge-data"])
        env = bridge["services"]["stock-bridge"]["environment"]
        self.assertEqual(env["FHS_SETTLEMENT"], "auto")
        self.assertEqual(env["SPOOLMAN_URL"], "http://192.0.2.10:7912")
        self.assertEqual(i.install(opts)["status"], "Blocked")
        self.assertEqual(original.read_bytes(), saved)
        self.assertTrue(all(str(original) not in c.args for c in self.cmd.call_args_list))

    def test_add_bridge_failure(self):
        opts, original, saved = self.existing_quick()
        self.fail_up = True
        with self.assertRaises(subprocess.CalledProcessError):
            i.install(opts)
        self.assertEqual(original.read_bytes(), saved)
        self.assertFalse(self.config.parent.exists())
        self.assertEqual(self.removed, ["new-container", "new-network", "new-volume"])

    def test_mismatch_and_unknown_config(self):
        opts, original, saved = self.existing_quick()
        opts.spoolman_port += 1
        self.assertEqual(i.install(opts)["status"], "Blocked")
        opts.spoolman_port -= 1
        original.write_text("{}")
        self.assertEqual(i.install(opts)["status"], "Blocked")
        self.cmd.assert_not_called()

    def test_bridge_only(self):
        self.assertEqual(i.install(args("bridge-only"))["status"], "Installed")
        cfg = json.loads(self.config.read_text())
        self.assertEqual(list(cfg["services"]), ["stock-bridge"])
        self.assertEqual(list(cfg["volumes"]), ["bridge-data"])
        self.spoolman.assert_called_once_with("192.0.2.30", 7912)

    def test_paxx12_quick(self):
        self.info["moonraker_version"] = "v2.2.0-PAXX12"
        result = i.install(args())
        self.assertEqual(result["bridge_internal"], "not required")
        self.assertEqual(list(json.loads(self.config.read_text())["services"]), ["spoolman"])
        self.assertEqual(self.removed, [])
        self.spoolman.assert_called_once()
        self.socket.assert_not_called()

    def test_native_bridge_only(self):
        self.config_keys["spoollink"] = {}
        self.plan.return_value = self.missing
        with patch("install.prerequisites") as packages:
            result = i.install(args("bridge-only", approve=True))
            self.assertEqual(result["status"], "Not required")
            packages.assert_not_called()
        self.cmd.assert_not_called()
        self.assertFalse(self.root.exists())

    def test_late_native(self):
        self.status = dict(environment="native", bridge_online=True, accounting_active=False)
        self.assertEqual(i.install(args())["status"], "Installed")
        config = json.loads(self.config.read_text())
        self.assertEqual(list(config["services"]), ["spoolman"])
        self.assertEqual(list(config["volumes"]), ["spoolman-data"])
        self.assertEqual(self.removed, ["new-container", "new-volume"])

    def test_unknown_firmware(self):
        self.info["moonraker_version"] = "unknown"
        self.assertEqual(i.install(args())["status"], "Cannot verify")
        self.cmd.assert_not_called()

    def test_late_native_bridge_only(self):
        self.status = dict(environment="native", bridge_online=True, accounting_active=False)
        self.assertEqual(i.install(args("bridge-only"))["status"], "Not required")
        self.assertFalse(self.root.exists())
        self.assertEqual(self.removed, ["new-container", "new-network", "new-volume"])

    def test_unverified_telemetry_or_observe_fails(self):
        for key, value in (("motion_online", False), ("observe", True)):
            with patch.dict(self.status, {key: value}), self.assertRaises(RuntimeError):
                i.install(args("bridge-only"))
            self.assertFalse(self.root.exists())

    def test_stock_requires_exclusive_accounting(self):
        self.assertEqual(i.install(args(sole=False))["status"], "Blocked")
        conflict = dict(self.ready, host={"possible_tracker": True})
        self.plan.return_value = conflict
        self.assertEqual(i.install(args("bridge-only"))["status"], "Blocked")
        self.cmd.assert_not_called()
        self.plan.side_effect = [self.ready, conflict]
        with self.assertRaisesRegex(RuntimeError, "tracker"):
            i.install(args())
        self.assertFalse(any("up" in c.args for c in self.cmd.call_args_list))

    def test_native_needs_no_stock_confirmation(self):
        self.config_keys["spoollink"] = {}
        result = i.install(args(sole=False))
        self.assertEqual(result["accounting"], "native")
        self.assertNotIn("stock-bridge", self.config.read_text())

    def test_partial_up(self):
        self.fail_up = True
        with self.assertRaises(subprocess.CalledProcessError):
            i.install(args())
        self.assertEqual(self.removed, ["new-container", "new-network", "new-volume"])
        self.assertFalse(self.root.exists())

    def test_verification_failure(self):
        self.status["accounting_active"] = False
        with self.assertRaises(RuntimeError):
            i.install(args("bridge-only"))
        self.assertEqual(len(self.removed), 3)
        self.assertFalse(self.root.exists())

    def test_preflight_guards(self):
        with patch("install.prerequisites") as packages:
            for status in ("Blocked", "Cannot verify"):
                self.plan.return_value = dict(status=status, prerequisites_only=False)
                self.assertEqual(i.install(args(approve=True))["status"], status)
            self.plan.return_value = self.missing
            self.assertEqual(i.install(args())["status"], "Cannot verify")
            packages.assert_not_called()
            self.plan.side_effect = [self.missing, dict(status="Blocked", prerequisites_only=False)]
            self.assertEqual(i.install(args(approve=True))["status"], "Blocked")
            packages.assert_called_once()
            self.cmd.assert_not_called()

    def test_approved_quick_rechecks_before_deployment(self):
        self.plan.side_effect = [self.missing, self.ready, self.ready]
        with patch("install.prerequisites") as packages:
            self.assertEqual(i.install(args(approve=True))["status"], "Installed")
            packages.assert_called_once()
            self.assertEqual(self.plan.call_count, 3)

    def test_conflict_after_pull(self):
        self.plan.side_effect = [self.ready, dict(status="Blocked", reason="Existing Bridge")]
        with self.assertRaisesRegex(RuntimeError, "Existing Bridge"):
            i.install(args())
        self.assertFalse(self.root.exists())
        self.assertFalse(any("up" in call.args for call in self.cmd.call_args_list))

    def test_incomplete_rollback_keeps_config(self):
        self.fail_up = True
        def fail_remove(*cmd, **kw):
            if "rm" in cmd and "container" in cmd:
                raise PermissionError
            return self.command(*cmd, **kw)
        self.cmd.side_effect = fail_remove
        with self.assertRaisesRegex(RuntimeError, "new-container"):
            i.install(args())
        self.assertTrue(self.config.exists())
        self.assertEqual(self.removed, ["new-network", "new-volume"])

    def test_fresh_engine_packages(self):
        self.cmd.side_effect = ["", "", "0 upgraded, 4 newly installed, 0 to remove,", ""]
        with patch("install.docker_source_present", return_value=True), patch.object(Path, "exists", return_value=False):
            i.prerequisites(dict(docker_cli=False, os="debian", version="12", architecture="arm64"))
        for flag in ("--no-remove", "--no-upgrade", "docker-ce", "docker-compose-plugin"):
            self.assertIn(flag, self.cmd.call_args.args)

    def test_trixie_apt_summary(self):
        self.cmd.side_effect = ["", "", "  Upgrading: 0, Installing: 4, Removing: 0, Not Upgrading: 1", ""]
        with patch("install.docker_source_present", return_value=True), patch.object(Path, "exists", return_value=False):
            i.prerequisites(dict(docker_cli=False, os="debian", version="13", architecture="arm64"))
        self.assertIn("docker-ce", self.cmd.call_args.args)

    def test_apt_formats(self):
        records = "Inst docker-ce:arm64 (1 repo [arm64])\nConf docker-ce:arm64 (1 repo [arm64])"
        for summary in ("0 upgraded, 1 newly installed, 0 to remove and 3 not upgraded.",
                        "Summary:\n  Upgrading: 0, Installing: 1,\n  Removing: 0, Not Upgrading: 3",
                        ""):
            i.check_simulation(summary + "\n" + records, set(), ["docker-ce"])

    def test_apt_unsafe_records(self):
        for record, reason in [("Remv old [1]", "remove old"), ("Purg old", "remove old"),
                               ("Inst old:arm64 (2 repo)", "installed package old"),
                               ("Inst dep [1] (2 repo)", "installed package dep"),
                               ("Summary: Upgrading: 1, Installing: 2, Removing: 0", "upgrade 1"),
                               ("0 upgraded, 1 newly installed, 1 to remove and 0 not upgraded.", "remove 1"),
                               ("unknown", "Cannot verify")]:
            with self.assertRaisesRegex(RuntimeError, reason):
                i.check_simulation(record, {"old"}, ["docker-ce"])

    def test_package_upgrade_refused(self):
        self.cmd.side_effect = ["installed docker.io", "", "1 upgraded, 1 newly installed, 0 to remove,"]
        with self.assertRaisesRegex(RuntimeError, "upgrade 1"):
            i.prerequisites(dict(docker_cli=True, os="ubuntu", version="24.04"))
        self.assertIn("--simulate", self.cmd.call_args.args)


if __name__ == "__main__":
    unittest.main()
