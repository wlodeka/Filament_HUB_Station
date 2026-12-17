"""Fixture-only tests. No host commands, Docker access or network."""
import json
import unittest
from unittest.mock import patch

import planner as p


class PlannerTests(unittest.TestCase):
    def setUp(self):
        def fake(target, **kw):
            mock = patch(target, **kw)
            self.addCleanup(mock.stop)
            return mock.start()

        self.host = "192.0.2.10"
        self.endpoint = "unix:///var/run/docker.sock"
        self.rows = ""
        self.units = "ssh.service enabled"
        self.arch = "arm64"
        self.processes = "python3 planner.py quick --spoolman-port 7912"
        self.docker = fake("planner.shutil.which", return_value="/usr/bin/docker")
        fake("planner.os.getenv", return_value=None)
        fake("planner.platform.system", return_value="Linux")
        self.release = {"ID": "debian", "VERSION_ID": "12"}
        fake("planner.Path.read_text", side_effect=lambda:
             'ID=' + self.release["ID"] + '\nVERSION_ID="' + self.release["VERSION_ID"] + '"\n')
        fake("planner.local_ips", return_value={self.host})
        self.ports = fake("planner.listeners", return_value=set())
        self.run = fake("planner.run", side_effect=self.command)
        fake("planner.signal")
        self.http = fake("planner.http.client.HTTPConnection")
        self.response = self.http.return_value.getresponse.return_value
        self.response.status = 200
        self.response.read.return_value = b'{"version":"0.27.1","db_type":"sqlite"}'

    def command(self, *args):
        if args[0] == "dpkg":
            return self.arch
        if args[0] == "ps":
            return self.processes
        if args[0] == "systemctl":
            return self.units
        if args == ("docker", "context", "inspect"):
            return json.dumps([{"Name": "default", "Endpoints": {"docker": {"Host": self.endpoint}}}])
        if args == ("docker", "compose", "version", "--short"):
            return "2.39.0"
        if args[:5] == ("docker", "--host", "unix:///var/run/docker.sock", "ps", "-a"):
            return self.rows
        self.fail(args)

    def report(self, mode="quick", *extra):
        args = [mode, "--host", self.host, "--u1", "192.0.2.40", "--fhs", "192.0.2.20"]
        if mode == "bridge-only":
            args.extend(["--spoolman", self.host])
        return p.plan(p.parse(args + list(extra)))

    def container(self, image, ports=""):
        self.rows = json.dumps(dict(Image=image, Names="custom", Labels="", Command="",
                                    Ports=ports, State="exited"))

    def test_clean_quick(self):
        for self.arch in ("arm64", "amd64"):
            self.assertEqual(self.report()["status"], "Ready")
        self.http.assert_not_called()

    def test_existing_spoolman(self):
        self.container("ghcr.io/donkie/spoolman:latest")
        self.assertEqual(self.report()["status"], "Blocked")

    def test_existing_native_service(self):
        self.units = "spoolman.service disabled"
        self.assertEqual(self.report()["status"], "Blocked")
        self.units = "ssh.service enabled"
        self.processes = "python /opt/fhs-stock-bridge/bridge.py"
        self.assertEqual(self.report("bridge-only")["status"], "Blocked")

    def test_bridge_only(self):
        self.container("donkie/spoolman")
        self.ports.return_value = {7912}
        self.assertEqual(self.report("bridge-only")["status"], "Ready")
        self.http.assert_called_once_with(self.host, 7912, timeout=3)
        self.http.return_value.request.assert_called_once_with(
            "GET", "/api/v1/info", headers={"Connection": "close"})
        self.response.read.assert_called_once_with(16385)

    def test_unreachable(self):
        self.http.return_value.request.side_effect = TimeoutError
        self.assertEqual(self.report("bridge-only")["status"], "Cannot verify")

    def test_wrong_service_or_redirect(self):
        for status, body in [(302, b""), (200, b'{"version":"1"}'), (200, b"x"*16385)]:
            self.response.status = status
            self.response.read.return_value = body
            self.assertEqual(self.report("bridge-only")["status"], "Cannot verify")

    def test_second_bridge(self):
        self.container("ghcr.io/wlodeka/fhs-stock-bridge:v1.1.1")
        for mode in ("quick", "bridge-only"):
            self.assertEqual(self.report(mode)["status"], "Blocked")
        self.http.assert_not_called()

    def test_ports(self):
        self.ports.return_value = {7912}
        self.assertEqual(self.report()["status"], "Blocked")
        self.assertEqual(self.report("quick", "--spoolman-port", "8095")["status"], "Blocked")
        self.container("other", "0.0.0.0:8094-8096->80-82/tcp")
        self.assertEqual(self.report("bridge-only")["status"], "Blocked")

    def test_unknown_default_listener(self):
        self.ports.return_value = {8095}
        self.assertEqual(self.report("quick", "--bridge-port", "8200")["status"], "Cannot verify")

    def test_docker_access_denied(self):
        command = self.command
        def denied(*args):
            if "ps" in args and args[0] == "docker":
                raise PermissionError
            return command(*args)
        self.run.side_effect = denied
        self.assertEqual(self.report()["status"], "Cannot verify")

    def test_supported_versions(self):
        for distro, version in (("raspbian", "12"), ("debian", "13"), ("ubuntu", "24.04")):
            self.release.update(ID=distro, VERSION_ID=version)
            self.assertEqual(self.report()["status"], "Ready")
        self.release.update(ID="debian", VERSION_ID="10")
        self.assertEqual(self.report()["status"], "Blocked")

    def test_architecture(self):
        self.arch = "armhf"
        self.assertEqual(self.report()["status"], "Blocked")

    def test_trixie_before_and_after_docker(self):
        for distro in ("debian", "raspbian"):
            self.release.update(ID=distro, VERSION_ID="13")
            self.docker.return_value = None
            self.units = "ssh.service enabled"
            result = self.report()
            self.assertEqual(result["host"]["version"], "13")
            self.assertTrue(result["prerequisites_only"])
            self.units = "spoolman.service enabled"
            self.assertEqual(self.report()["status"], "Blocked")
            self.units = "ssh.service enabled"
            self.docker.return_value = "/usr/bin/docker"
            self.assertEqual(self.report()["status"], "Ready")
            self.container("donkie/spoolman")
            self.assertEqual(self.report()["status"], "Blocked")
            self.rows = ""

    def test_tracker_detection(self):
        self.container("local/filament-tracker")
        self.assertTrue(self.report("bridge-only")["host"]["possible_tracker"])

    def test_missing_docker(self):
        self.docker.return_value = None
        result = self.report()
        self.assertEqual(result["status"], "Cannot verify")
        self.assertIn("Docker", result["proposed_actions"][0])

    def test_remote_context(self):
        self.endpoint = "ssh://example.invalid"
        self.assertEqual(self.report()["status"], "Cannot verify")

    def test_incomplete_inventory(self):
        self.rows = "invalid"
        self.assertEqual(self.report()["status"], "Cannot verify")
        self.rows = ""
        self.ports.side_effect = PermissionError
        self.assertEqual(self.report()["status"], "Cannot verify")


if __name__ == "__main__":
    unittest.main()
