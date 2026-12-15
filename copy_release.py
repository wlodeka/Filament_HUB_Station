import os
import re
import shutil
import json

Import("env")

def copy_release_files(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    project_dir = env.subst("$PROJECT_DIR")
    src_dir = os.path.join(project_dir, "src")

    profile = env.subst("$PIOENV")
    edition = profile in ("wt32-u1-edition", "guition-u1-edition")
    version_define = "FHS_EDITION_VERSION" if edition else "FW_VERSION"
    version = "unknown"
    for version_file in ["app_config.h", "main.cpp"]:
        path = os.path.join(src_dir, version_file)
        if not os.path.exists(path):
            continue
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            for line in f:
                m = re.search(rf'#define {version_define}\s+"([^"]+)"', line)
                if m:
                    version = m.group(1)
                    break
        if version != "unknown":
            break

    print(f"copy_release: version = {version}")

    if edition:
        if not re.fullmatch(r"v\d+\.\d+\.\d+(?:-(?:beta|rc)\.\d+)?", version):
            raise ValueError(f"Invalid Edition release version: {version}")
        release_dir = os.path.join(project_dir, "releases", profile, version)
        os.makedirs(release_dir, exist_ok=True)
        for filename in ("firmware.bin", "firmware.factory.bin", "bootloader.bin", "partitions.bin"):
            shutil.copy2(os.path.join(build_dir, filename), release_dir)
        arduino = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
        shutil.copy2(os.path.join(arduino, "tools", "partitions", "boot_app0.bin"), release_dir)
        with open(os.path.join(release_dir, "build.json"), "w", encoding="utf-8") as f:
            json.dump({"product": "FILAMENT HUB STATION", "version": version,
                       "profile": profile, "ota_image": "firmware.bin"}, f, indent=2)
            f.write("\n")
        return

    if profile == "guition-jc3248w535":
        release_dir = os.path.join(project_dir, "releases", "guition-jc3248w535",
                                   version + "-u1-webpanel-preview")
        os.makedirs(release_dir, exist_ok=True)
        for src_name, dst_name in (
            ("bootloader.bin", "bootloader.bin"),
            ("partitions.bin", "partitions.bin"),
            ("firmware.bin", "SpoolmanScale_GUITION_" + version + ".bin"),
            ("firmware.factory.bin", "SpoolmanScale_GUITION_" + version + "_factory.bin"),
        ):
            shutil.copy2(os.path.join(build_dir, src_name), os.path.join(release_dir, dst_name))
        platform = env.PioPlatform()
        arduino = platform.get_package_dir("framework-arduinoespressif32")
        shutil.copy2(os.path.join(arduino, "tools", "partitions", "boot_app0.bin"), release_dir)
        print(f"copy_release: GUITION images -> {release_dir}")
        return

    # Ordnerstruktur anlegen
    release_base    = os.path.join(project_dir, "releases", version)
    webflasher_dir  = os.path.join(release_base, "webflasher")
    ota_github_dir  = os.path.join(release_base, "ota_github")
    ota_browser_dir = os.path.join(release_base, "ota_browser")
    source_dir      = os.path.join(release_base, "source")

    for d in [webflasher_dir, ota_github_dir, ota_browser_dir, source_dir]:
        os.makedirs(d, exist_ok=True)

    # Webflasher - alle drei Binaries
    for src_name, dst_name in [
        ("bootloader.bin", "bootloader.bin"),
        ("partitions.bin", "partitions.bin"),
        ("firmware.bin",   "SpoolmanScale.bin"),
    ]:
        src = os.path.join(build_dir, src_name)
        dst = os.path.join(webflasher_dir, dst_name)
        if os.path.exists(src):
            shutil.copy2(src, dst)
            print(f"copy_release: -> webflasher/{dst_name}")
        else:
            print(f"copy_release: WARNING {src_name} not found at {src}")

    firmware_bin = os.path.join(build_dir, "firmware.bin")

    # OTA GitHub
    if os.path.exists(firmware_bin):
        shutil.copy2(firmware_bin, os.path.join(ota_github_dir, "SpoolmanScale.bin"))
        print(f"copy_release: -> ota_github/SpoolmanScale.bin")

    # OTA Browser (mit Versionsnummer)
    browser_filename = f"SpoolmanScale_{version}.bin"
    if os.path.exists(firmware_bin):
        shutil.copy2(firmware_bin, os.path.join(ota_browser_dir, browser_filename))
        print(f"copy_release: -> ota_browser/{browser_filename}")

    # Quellcode
    if os.path.exists(src_dir):
        for name in os.listdir(source_dir):
            path = os.path.join(source_dir, name)
            if os.path.isdir(path):
                shutil.rmtree(path)
            else:
                os.remove(path)
        shutil.copytree(src_dir, source_dir, dirs_exist_ok=True, ignore=shutil.ignore_patterns("__pycache__", ".DS_Store"))
        print("copy_release: -> source/")

    # Build-Scripts + Config
    for f in ["platformio.ini", "copy_release.py", "partitions.csv"]:
        src = os.path.join(project_dir, f)
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(source_dir, f))
            print(f"copy_release: -> source/{f}")

    # manifest.json updaten + in Release-Ordner kopieren
    manifest_path = os.path.join(project_dir, "manifest.json")
    if os.path.exists(manifest_path):
        with open(manifest_path, "r") as f:
            manifest = json.load(f)
        manifest["version"] = version
        with open(manifest_path, "w") as f:
            json.dump(manifest, f, indent=2)
        shutil.copy2(manifest_path, os.path.join(release_base, "manifest.json"))
        print(f"copy_release: manifest.json version -> {version}")

    print(f"copy_release: done -> releases/{version}/")

env.AddPostAction("buildprog", copy_release_files)
