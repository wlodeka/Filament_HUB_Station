# Scale and optical calibration

## Scale

1. Mount the load cell and tray so they can deflect freely without touching the case. Place the scale on a rigid, level surface.
2. In **Settings → Spools & Scale**, open the scale calibration controls. Empty the tray, wait for a stable reading and perform tare as directed.
3. Place a known reference mass near the expected working range and enter its measured mass in grams. Confirm the calibration. Check the empty reading and a second known mass before writing to Spoolman.
4. Repeat calibration after changing the load cell or its mechanical mounting. Tare alone adjusts the zero point. A changed calibration factor changes the scale.

### Auto-tare

Auto-tare is optional and disabled by default. It requires a working, calibrated scale, eight samples in the filter window, a filtered magnitude of **0.5–5.0 g** and a peak-to-peak spread of **at most 1.0 g**. The qualifying state must persist for **3 seconds**. Successful corrections are at least **60 seconds** apart.

A present tag, manually adopted or active spool, calibration screen, confirmation dialog, tare entry or active spool-weight scope blocks auto-tare. Empty-tray detection is inferred from weight and context. A stable very light object in the eligible range can look like drift when none of the blocking conditions apply.

## AS7341 optical references

1. Secure the analyzer and block external light. Use a consistent straight section of filament at the same distance and orientation as the references.
2. Open **Color Analyzer → Calibrate optics** on the LCD or WebPanel. Capture the three prompts in order with the chamber closed: **empty**, **white reference**, then **black reference**.
3. Complete the reference workflow and check that calibration reports valid. Repeat if a reference was misplaced, ambient light entered the chamber or the sensor settings or mechanical arrangement changed.
4. Insert the sample, close the chamber and select **Measure color**. Review the swatch and RGB/HEX. For a difficult sample, repeat with the same placement and compare readings before accepting an edit.

Optical settings include the illumination and exposure parameters used by the AS7341. Changing them requires fresh references. Basic HSV correction adjusts the overall rendered hue, saturation and value. Advanced correction can apply adjustments to ranges of hue. Tune against known examples and use reset controls to restore defaults. A manual HEX edit is recorded separately from the measured color. Use the raw diagnostics to inspect channel readings, calibration state and clipping information.

## What the result means

The reported color is an approximate RGB/HEX representation derived from eight visible-band readings of reflected light. The result is intended for inventory swatches and relative comparisons under the same setup. Illumination, sample placement, surface finish, filament curvature and translucency can change the result. Metallic, glitter, translucent, gradient and multicolor filaments are especially sensitive. No laboratory color accuracy, absolute calibration to a color standard or perceptual error tolerance is claimed.
