"""Check Edition LCD text with LVGL itself and the firmware's font files.

Pass the path to the shared library built from host_edition_lcd_text.c,
the font sources and LVGL's lv_font, lv_font_fmt_txt, lv_txt, lv_mem,
lv_utils and lv_printf sources. Build with FILAMENT_HUB_U1 and the project
lv_conf.h.
"""

import argparse
import ctypes
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from fit_check import read_budgets
from lang_fr import probe_text


def substitute(text):
    text = text.replace("HTTP %d", "HTTP 503")
    return re.sub(r"%(?:%|[-+ #0]*\d*(?:\.\d+)?(?:hh|ll|[hlzjt])?[a-zA-Z])",
                  lambda m: {"%": "%", "s": "PLA Test",
                             "f": "1234" if m[0] == "%.0f" else "1234.5"}.get(m[0][-1], "123456"),
                  text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path)
    args = parser.parse_args()
    lvgl = ctypes.CDLL(str(args.library.resolve()))
    lvgl.lcd_line_height.argtypes = [ctypes.c_int]
    lvgl.lcd_has_glyph.argtypes = [ctypes.c_int, ctypes.c_uint32]
    lvgl.lcd_measure.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int,
                                 ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int)]
    lvgl.lcd_measure.restype = None
    entries = json.loads((ROOT / "FHS_TRANSLATION_EN_PL.json").read_text(encoding="utf-8"))["entries"]
    failed = []
    checks = 0

    def check(test, description):
        nonlocal checks
        checks += 1
        if not test:
            failed.append(description)

    def measure(text, size, width=0):
        x, y = ctypes.c_int(), ctypes.c_int()
        lvgl.lcd_measure(size, text.encode("utf-8"), width, ctypes.byref(x), ctypes.byref(y))
        return x.value, y.value

    def fits(text, size, width, lines, description):
        height = lines * lvgl.lcd_line_height(size)
        w, h = measure(probe_text(substitute(text)), size, width if lines > 1 else 0)
        check(w <= width and h <= height, f"{description}: {w}×{h} > {width}×{height}")

    tile_subtitles = {"STR_TILE_DISPLAY_SUB", "STR_TILE_SYSTEM_SUB",
                      "STR_TILE_SCALE_SUB", "STR_TILE_SCALE_SUB_OFF"}
    multi_line = dict.fromkeys(tile_subtitles | {"STR_BTN_EMPTY_SPOOL", "STR_TARE_CHOICE_WEIGH",
                                                 "STR_TARE_CHOICE_TYPE"}, 2)
    multi_line["STR_TARE_ENTER_REST"] = 3
    for row in read_budgets():
        key, mode = row["id"], row["mode"]
        # The Edition catalog deliberately lacks the inactive features.
        if key not in entries or (mode != "NEVER" and not mode.startswith("WRAP:")):
            continue
        lines = multi_line.get(key, 1 if mode == "NEVER" else int(mode[5:]))
        if key == "STR_TAGNEW_FILAMENT_ONLY":
            key = "src/ui/tag_create_popup.cpp#partial"
        for lang in ("en", "pl"):
            fits(entries[key][lang], row["font"], row["budget"], lines, f"{key} {lang}")

    u1_footer = {
        "NFC: Waiting for a spool", "NFC: Reader unavailable", "NFC: Unknown tag", "NFC: Reading tag",
        "NFC: #%d  %s", "Scan a linked spool", "Check the NFC reader", "Link the spool in Filament Hub Station",
        "Keep the tag by the reader", "U1 offline", "Spoolman offline",
        "Spool already assigned", "Assign unavailable for this spool", "Ready to assign",
        "Assign disabled in Settings", "Assigning... E%d", "E%d assigned #%d",
        "E%d: assignment conflict. Check U1.", "E%d: result unknown (%d). Check U1.",
        "SpoolLink / Spoolman is unconfirmed", "Active NFC link is unconfirmed",
        "U1 channels or mapping changed", "Assign network task unavailable",
        "NFC: Spool recognized", "This tag cannot be used for Assign",
    }
    translations = {}
    for key, row in entries.items():
        if not key.startswith("STR_"):
            translations.setdefault(row["en"], row["pl"])
    for en in sorted(u1_footer):
        check(en in translations, f"Missing U1 message: {en}")
        for lang, text in (("en", en), ("pl", translations.get(en, en))):
            fits(text, 16 if en.startswith("NFC:") else 14, 444, 1, f"{en} {lang}")

    source_literals = (ROOT / "src/edition_polish_literals.inc").read_text(encoding="utf-8")
    translations.update(re.findall(r'^\s*\{"([^"\\]+)", "([^"\\]+)"\},', source_literals, re.M))
    for en, width, size, lines in (("Confirm Assign", 156, 16, 1), ("Assign by ID / E%d", 460, 14, 1),
                                   ("Enter Spoolman ID", 148, 14, 3), ("Scan a linked spool or tap ID", 444, 14, 1),
                                   ("Check ID, U1 and Assign settings", 148, 14, 6)):
        for text in (en, translations[en]):
            fits(text, size, width, lines, en)
    for lang in ("en", "pl"):
        tr_optical = lambda en: en if lang == "en" else translations[en]
        for text, size, width in (
            ("Color Analyzer", 14, 140), ("Color Analyzer", 20, 448),
            ("Measure color", 14, 118), ("Capture", 14, 118),
            ("Calibrate", 14, 104), ("Use color", 14, 100),
            ("Color correction", 14, 130), ("Adjust color", 14, 132),
            ("Review color", 14, 130), ("Confirm", 14, 130),
            ("Measure", 14, 94), ("Edit", 14, 78),
            ("Assign color", 14, 132), ("Back", 14, 80),
        ):
            fits(tr_optical(text), size, width, 1, f"{text} {lang}")
        for instruction in ("Empty the chamber and close it.",
                            "Insert white reference filament and close the chamber.",
                            "Insert black reference filament and close the chamber."):
            text = tr_optical("Reference rejected. Check the sample") + "\n" + tr_optical(instruction)
            w, h = measure(text, 14, 448)
            check(w <= 448 and h <= 49, f"Optical instruction and error {lang}: {w}×{h}")
        w, h = measure(tr_optical("This changes the color for all linked spools, including archived spools."), 14, 448)
        check(w <= 448 and h <= 49, f"Shared filament warning {lang}: {w}×{h}")
        display_labels = ("STR_BRIGHT_LABEL", "STR_DIM_LABEL", "STR_SCREENOFF_LABEL",
                          "STR_SLEEP_LABEL", "src/ui/display_screen.cpp#final-screen-off")
        for key in display_labels:
            text = entries[key][lang]
            check(lvgl.lcd_has_glyph(16, ord(text[0])), f"Missing display icon {key}")
            w, h = measure(text, 16)
            check(w <= 464 and h <= 22, f"Display label {key} {lang}: {w}×{h}")
        warning = entries["STR_DIAG_NAU_MISSING_BANNER"][lang] + entries["STR_DIAG_TAP"][lang]
        fits(warning, 14, 440, 1, f"Missing ADC banner {lang}, excluding icon")
        fits(entries["STR_LBL_DIFF_CAP"][lang], 12, 64, 1, f"Weight difference label {lang}")
        fits("—", 28, 194, 1, f"Spoolman weight column {lang}")
        check(lvgl.lcd_has_glyph(28, 0x2014), "LCD weight font must draw an em dash")
        check(lvgl.lcd_has_glyph(16, 0x2013), "LCD temperature font must draw an en dash")
        for key, budget, lines in (("STR_BAG_DESC", 440, 1), ("STR_CAL_TARE_HINT", 440, 1),
                                   ("STR_WHOLE_GRAM", 60, 2), ("STR_BTN_CAL_RESET_SHORT", 60, 2)):
            fits(entries[key][lang], 12, budget, lines, f"{key} {lang}")
        tr = (lambda text: translations[text]) if lang == "pl" else (lambda text: text)
        for state in ("printing", "standby", "paused", "complete", "error"):
            fits(f"U1 {tr('Online')} | {tr(state)} | Spoolman {tr('Offline')}", 12, 462, 1,
                 f"U1 status {state} {lang}")

    settings = (ROOT / "src/ui/settings_screen.cpp").read_text(encoding="utf-8")
    navigation = (ROOT / "src/ui/navigation.cpp").read_text(encoding="utf-8")
    loop = (ROOT / "src/app/app_loop.cpp").read_text(encoding="utf-8")
    color = (ROOT / "src/ui/color_screen.cpp").read_text(encoding="utf-8")
    check("buildSettingsScreen();" in navigation and "openColorSetup(scr_settings)" in settings,
          "Analyzer must be a child of the Settings screen")
    check("Spectrum::tick();" in loop and "settingsColorTick();" in loop and
          "detected != analyzerShown" in settings, "Refresh Settings on probe state transitions")
    for lang in ("en", "pl"):
        for text, size, width in (
            ("Connectivity", 18, 170), ("Spools & Scale", 18, 170), ("Display", 18, 170),
            ("Brightness • Sleep", 12, 170), ("NFC • Drying • Calibration", 12, 170),
            ("NFC • Drying", 12, 170), ("Web • OTA • Language", 12, 170),
            ("Calibration • Optics • Correction", 12, 347), ("Color Correction", 18, 270),
            ("Advanced color correction", 16, 270),
        ):
            fits(text if lang == "en" else translations[text], size, width, 1, f"PRO {text} {lang}")
    check(lvgl.lcd_has_glyph(12, ord("•")), "PRO subtitles require a bullet glyph")
    titles = set()
    for ui_source in (ROOT / "src/ui").glob("*.cpp"):
        titles.update(re.findall(r"buildSubHeader\(\w+,\s*T\((STR_\w+)\)", ui_source.read_text(encoding="utf-8")))
    for key in sorted(titles & entries.keys()):
        for lang in ("en", "pl"):
            text = entries[key][lang]
            width, _ = measure(probe_text(substitute(text)), 18)
            fits(text, 18 if width <= 298 else 16, 298, 1 if width <= 298 else 2, f"Signature header {key} {lang}")
    for lang in ("en", "pl"):
        fits(entries["STR_OTA_BROWSER"][lang], 16, 360, 1, f"Signature OTA title {lang}")
        fits(entries["STR_OTA_BROWSER_SUB"][lang], 14, 360, 2, f"Signature OTA subtitle {lang}")
    check("deferDelete(screen)" in color and "lv_timer_del(timer)" in color and "lv_async_call_cancel" in color,
          "Analyzer must release overlay and timer on return")
    tabs=(ROOT/"src/ui/u1_view.cpp").read_text(encoding="utf-8")
    check("openColorFromHeader(lv_obj_get_parent(colorEntry))" in tabs and
          "closeColorOverlay();" in tabs and '72,tabHeight,editionText("COLOR"),true' in tabs and 198+72<290,
          "GUITION Color tab is clickable and stays left of status")
    check(75+106<=183 and 183+37<=222 and 71+7*13+12<180 and 71+7*16+12<210 and
          "spectralRailWidth=106" in color and "std::max(full,unsigned(r.raw[i]))" in color,
          "LCD channel rails scale to the measured maximum")
    check(3 + lvgl.lcd_line_height(16) <= 26, "First NFC line reaches the second line")
    check(26 + lvgl.lcd_line_height(14) <= 49, "Second NFC line reaches the footer edge")
    check(225 + lvgl.lcd_line_height(14) <= 248, "Percentage reaches the progress bar")
    check(201 + lvgl.lcd_line_height(20) <= 225, "Weight reaches the percentage")
    check(118 // 2 + 27 - lvgl.lcd_line_height(12) >= (118 + lvgl.lcd_line_height(18)) // 2,
          "Settings tile subtitle reaches its title")
    check(118 // 2 + 27 + lvgl.lcd_line_height(12) <= 118, "Settings tile subtitle reaches the edge")
    for size in (10, 12, 14, 16, 18, 20, 24, 28):
        for char in "ąćęłńóśźżĄĆĘŁŃÓŚŹŻ":
            check(lvgl.lcd_has_glyph(size, ord(char)), f"Missing {char} at {size}px")

    for message in failed:
        print(message)
    print(f"LVGL Edition LCD: {checks} checks, {len(failed)} failures")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
