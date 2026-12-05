# Bill of materials

Quantities describe the GUITION build. Prices are reference figures for this build in USD before shipping and taxes. Module prices and availability vary by supplier.

| Qty | Item | Specification and reference | Unit price |
|---:|---|---|---:|
| 1 | GUITION controller/display | JC3248W535, 3.5 in, ESP32-S3, 480 × 320. Match the exact board marking when ordering. [GUITION board specifications](https://www.guition.com/icms/upload/fb081940d6fc11f09850077a33e1404f/FTPData/UEditor/file/2026121/1768961095054/JC3248W535%20Specifications-EN.pdf) | $36.90 |
| 1 | Scale ADC | [Adafruit NAU7802, product 4538](https://www.adafruit.com/product/4538) | $5.95 |
| 1 | Spectral sensor | [Adafruit AS7341, product 4698](https://www.adafruit.com/product/4698) | $11.95 |
| 1 | NFC reader | PN532 at 13.56 MHz, breakout with an I²C mode and verified 3.3 V logic. [Library and hardware reference](https://github.com/adafruit/Adafruit-PN532). | $5–6 |
| 1 | Load cell | 2 kg bridge type, 13 × 13 × 75 mm, 10 mm screw spacing, specified input resistance 1115 Ω and nominal unloaded output resistance 1000 Ω | $4-5 |
| 3 | Sensor cables | 4-pin JST SH STEMMA QT leads. Use a breakout or adapter that matches the actual pin order. [Adafruit cable examples](https://www.adafruit.com/product/4210) | $4 |
| 1 | Panel-mount USB-C socket/extension | 10 mm mounting specification from the owner. For programming, provide a USB data path to the GUITION. | $0.5 |
| 2 | Countersunk screws | M4 × 15 mm | $0.5 |
| 2 | Socket-head screws | M4 × 25 mm | $0.5 |
| 11 | Small screws | M2.5 × 8 mm, with 10 mm mentioned as an assembly option. Check depth before installation. | $0.5 |
| As required | Enclosure and filament guides | PETG or PLA+ 2.0, with quantity determined by the slicer. [Original SpoolmanScale model by FormFollowsFunction](https://makerworld.com/en/models/2713675-spoolmanscale). Adjust the load-cell mounting dimensions for the beam listed above. | Depends on filament used |

[AS7341 optical chamber files](../docs/mechanical/optical_chamber/README.md)

See the [hardware guide](../docs/HARDWARE.md) for voltage, wiring and mechanical checks.
