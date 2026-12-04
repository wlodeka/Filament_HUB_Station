# Build from source

Check out tag `v1.1.0`. This is the corresponding firmware source snapshot for the release, with the original source layout and build scripts.

Install Python and [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html). Use a separate PlatformIO core directory if you have a custom-built ESP32-S3 SDK for a different board. From the repository root run:

```sh
python -m platformio run -e guition-u1-edition
```

Select the environment explicitly. The source retains inherited build sections so the GUITION profile can reuse their settings. The tested environment is Arduino on the ESP32-S3, pioarduino **55.03.312-1**, Arduino-ESP32 **3.3.12**, 16 MB flash, `qio_opi`, and the repository's `partitions.csv`. The app slots are 6 MiB each. See [platformio.ini](../platformio.ini) for dependency pins and [third-party notices](../THIRD_PARTY_NOTICES.md) for license and source links.

PlatformIO produces `firmware.bin`, `firmware.factory.bin`, the bootloader, and partition table under `.pio/build/guition-u1-edition/` unless you override the build directory. The post-build script makes a versioned copy under `releases/guition-u1-edition/`, including the boot initialization image. The combined and application-only images are for different installation methods.

Run `python scripts/check_web_js.py` and `node test/web_edition_ota_progress.mjs` to check the WebPanel scripts and OTA UI. ESP32 image details can be checked locally with `python -m esptool --chip esp32s3 image-info firmware.bin`. A separate rebuild can differ at byte level because the toolchain embeds build metadata. Verify the distributed image against its release SHA-256 manifest.
