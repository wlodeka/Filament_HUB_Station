# Hardware and wiring

The release targets the GUITION JC3248W535. Verify the silkscreen and connector pinout of the actual board before applying power. The signal assignments below come from [the GUITION pin definitions](../src/hardware/pins.h) and [startup code](../src/app/app_boot.cpp). The bus scan on the assembled station identified all three peripherals.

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

## Assembly checks

Use the wiring tables above and check all four load-cell connections before applying power. Confirm regulator headroom and the PN532 breakout's supply and pull-up configuration. Use a data-capable path to the GUITION USB interface for programming.

[NAU7802 product and pin guidance](https://www.adafruit.com/product/4538) · [AS7341 pinouts](https://learn.adafruit.com/adafruit-as7341-10-channel-light-color-sensor-breakout/pinouts).

## Mechanical assembly

The [SpoolmanScale enclosure by FormFollowsFunction](https://makerworld.com/en/models/2713675-spoolmanscale) requires a dimensional adjustment at the load-cell mounting point for the beam in this build. The [AS7341 optical chamber](mechanical/optical_chamber/README.md) has its own STEP and STL files.
