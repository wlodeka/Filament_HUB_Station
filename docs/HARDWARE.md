# Hardware and wiring

The release targets the GUITION JC3248W535. Verify the silkscreen and connector pinout of the actual board before applying power. The signal assignments below come from [the GUITION pin definitions](../src/hardware/pins.h) and [startup code](../src/app/app_boot.cpp). The owner's existing serial capture identified all three peripherals on the shared bus. No voltage or continuity measurement was made for this documentation review.

## External I²C

External bus I²C1 runs at 100 kHz. Wire the three peripherals in parallel with a common ground.

| GUITION net | PN532 | Adafruit NAU7802 | Adafruit AS7341 |
|---|---|---|---|
| GPIO17 | SDA | SDA | SDA |
| GPIO18 | SCL | SCL | SCL |
| GND | GND | GND | GND |
| Verified module supply | Per the exact breakout's power-input specification, with SDA/SCL kept at 3.3 V logic | VIN at 3.3 V | VIN at 3.3 V |
| 7-bit address | `0x24` | `0x2A` | `0x39` |

Select I²C on the PN532 breakout. GPIO15 is an unused IRQ placeholder for the library and needs no reader connection. Leave the optional PN532 reset wire disconnected on an unverified assembly. A verified `RSTPD_N` input can use the firmware's GPIO16 reset path. GPIO14 is the no-wire fallback pin internally. Distinguish the PN532's reset input from a breakout pin labeled as reset out.

Power the GUITION via its board USB input for initial bring-up. If using a panel-mount feed, verify the specific board's 5 V input and regulator current budget before selecting the module supply. Verify that every I²C pull-up returns to 3.3 V, including any pull-ups fitted to the PN532 breakout. Do not feed 5 V onto the data lines. Check connector order and polarity against the actual modules.

## Load cell

| NAU7802 terminal | Bridge wire function |
|---|---|
| `E+` | Excitation positive |
| `E−` | Excitation return |
| `A+` | Differential signal positive |
| `A−` | Differential signal negative |

Connect four separate conductors. Identify them from the load cell's datasheet and measurements. Wire colors vary. `E+` is supplied by the ADC breakout. Keep the beam clear of enclosure contact, align the load on its supported end and avoid forces beyond the cell rating. Calibrate after mounting.

## On-board assignments

| Function | GPIO |
|---|---|
| LCD backlight | 1 |
| LCD QSPI CS, SCK and D0–D3 | 45, 47, 21, 48, 40, 39 |
| Touch SDA, SCL, interrupt | 4, 8, 3 |
| Audio I²S BCLK, LRCLK, DATA | 42, 2, 41 |

## Owner schematic review

- GPIO17/SDA, GPIO18/SCL and the three I²C addresses match the code and the previously recorded bus scan.
- The bridge graphic does not unambiguously connect `A+` and `A−` to the two signal nodes. The terminal drawing also has overlapping lines. Use the four-net table above and check continuity before connecting power.
- The drawing labels a nominal 3.3 V rail and shows 47 µF and 20 nF capacitors. The firmware cannot establish the installed values, regulator headroom or voltage and pull-up configuration of an unspecified PN532 module. Confirm the capacitor placement, electrolytic polarity and actual supplies against the assembly.
- The drawing shows a power-only USB input. USB programming requires a data-capable connection to the GUITION USB interface. The actual panel feed, power wiring and connector order await physical confirmation.

The original illustration remains in the owner's materials. This table is the wiring reference for the release pending a revised drawing and physical photographs. [NAU7802 product and pin guidance](https://www.adafruit.com/product/4538) · [AS7341 pinouts](https://learn.adafruit.com/adafruit-as7341-10-channel-light-color-sensor-breakout/pinouts).
