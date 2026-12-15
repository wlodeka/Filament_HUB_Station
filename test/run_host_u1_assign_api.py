"""Compile production Assign routines against an in-process fake HTTP API.

Run in a C++17 environment, including an MSVC developer prompt on Windows:
    python test/run_host_u1_assign_api.py <ArduinoJson src directory>
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def section(source, start, end):
    first = source.index(start)
    return source[first:source.index(end, first)]


def main():
    arduino_json = Path(sys.argv[1]).resolve(strict=True)
    service = (ROOT / "src/services/u1_service.cpp").read_text(encoding="utf-8")
    lcd = (ROOT / "src/ui/u1_view.cpp").read_text(encoding="utf-8")
    snapmaker = (ROOT / "src/snapmaker/snapmaker_scan.cpp").read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="fhs-u1-assign-") as work:
        work = Path(work)
        fragments = {
            "u1_assign_lcd.inc": section(lcd, "int selectedSpoolId()", "void build()"),
            "u1_assign_setup.inc": section(service, "constexpr uint32_t pollMs", "void logAssignMemory"),
            "u1_assign_paths.inc": (
                section(service, "char liveUid[", "int readInventory(")
                + section(service, "int readSpool(", "void workerLoop(")
                + section(service, "bool submitCheck(", "void apply(Answer&")
                + section(service, "void resetSnapshot(uint32_t now) {", "} // namespace")
            ),
            "u1_settings_load.inc": section(service, "bool normalizeOrigin(", "bool testConnection("),
            "u1_assign_public.inc": (section(service, "bool stale(", "const char* linkText(")
                                   + section(service, "void noteTag(", "bool assigning()")
                                   + section(service, "const char* externalRfidStatus()", "} // namespace U1")),
            "snapmaker_assign_probe.inc": section(snapmaker, "bool verifySnapmakerAssignTag(", "SnapmakerScanResult scanSnapmakerTag("),
        }
        for name, code in fragments.items():
            (work / name).write_text(code, encoding="utf-8")
        includes = (work, ROOT / "src", arduino_json)
        sources = (ROOT / "test/host_u1_assign_api.cpp", ROOT / "src/services/tag_uid.cpp")
        if os.name == "nt":
            executable = work / "host_u1_assign_api.exe"
            command = ["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8"]
            command += [f"/I{path}" for path in includes] + [str(path) for path in sources] + [f"/Fe:{executable}"]
        else:
            executable = work / "host_u1_assign_api"
            command = [os.getenv("CXX", "c++"), "-std=c++17"]
            command += [f"-I{path}" for path in includes] + [str(path) for path in sources] + ["-o", str(executable)]
        subprocess.run(command, cwd=work, check=True)
        subprocess.run([executable], cwd=work, check=True)


if __name__ == "__main__":
    main()
