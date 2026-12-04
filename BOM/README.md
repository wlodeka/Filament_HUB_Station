# Bill of materials

Quantities describe the owner's GUITION build. Reference prices are vendor listings in USD checked on 4 December 2026, before shipping and taxes. The owner supplied part specifications and quantities. A full purchase total and prices for the remaining items are pending.

| Qty | Item | Specification and reference | Unit price |
|---:|---|---|---:|
| 1 | GUITION controller/display | JC3248W535, 3.5 in, ESP32-S3, 480 × 320. Match the exact board marking when ordering. [GUITION board specifications](https://www.guition.com/icms/upload/fb081940d6fc11f09850077a33e1404f/FTPData/UEditor/file/2026121/1768961095054/JC3248W535%20Specifications-EN.pdf) | $36,90 |
| 1 | Scale ADC | [Adafruit NAU7802, product 4538](https://www.adafruit.com/product/4538) | $5.95 |
| 1 | Spectral sensor | [Adafruit AS7341, product 4698](https://www.adafruit.com/product/4698) | $11.95 |
| 1 | NFC reader | PN532 at 13.56 MHz, breakout with an I²C mode and verified 3.3 V logic. [Library and hardware reference](https://github.com/adafruit/Adafruit-PN532). [Elechouse V4 price reference](https://www.elechouse.com/shop/), with exact installed variant to be confirmed. | $4.95 reference |
| 1 | Load cell | 2 kg bridge type, 13 × 13 × 75 mm, 10 mm screw spacing, specified input resistance 1115 Ω and nominal unloaded output resistance 1000 Ω | — |
| 3 | Sensor cables | 4-pin JST SH STEMMA QT leads. Use a breakout or adapter that matches the actual pin order. [Adafruit cable examples](https://www.adafruit.com/product/4210) | — |
| 1 | Panel-mount USB-C socket/extension | 10 mm mounting specification from the owner. For programming, provide a USB data path to the GUITION. | — |
| 2 | Countersunk screws | M4 × 15 mm | — |
| 2 | Socket-head screws | M4 × 25 mm | — |
| 11 | Small screws | M2.5 × 8 mm, with 10 mm mentioned as an assembly option. Check depth before installation. | — |
| As required | Enclosure and filament guides | Owner's modified enclosure. PETG or PLA+ 2.0, with quantity determined by the slicer. [Original SpoolmanScale model](https://makerworld.com/pl/models/2713675-spoolmanscale#profileId-3005075) | — |

The two priced Adafruit boards total **$24.90**. The casing STEP/STL files are held pending documented permission to redistribute the remix.

See the [hardware guide](../docs/HARDWARE.md) for voltage, wiring and mechanical checks.
