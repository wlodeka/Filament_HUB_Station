"""Verify Polish glyph coverage and vertical fit for the Edition LCD fonts."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from gen_fr_fonts import FONTS, codepoints, read_font


class PolishGlyphs(unittest.TestCase):
    def test_polish_supplements(self):
        needed = set(map(ord, "ąćęłńóśźżĄĆĘŁŃÓŚŹŻ"))
        for size in (10, 12, 14, 16, 18, 20, 24, 28):
            with self.subTest(size=size):
                host = read_font(FONTS / f"lv_font_montserrat_ext_{size}.c")
                supplement = read_font(FONTS / f"lv_font_pl_{size}.c")
                self.assertIn(f".fallback = &lv_font_pl_{size}", host["src"])
                punctuation = set(map(ord,"–—")) if size in (16,28) else set()
                self.assertEqual(set(codepoints(supplement).values()), needed | punctuation)
                for glyph in supplement["glyphs"]:
                    self.assertLessEqual(glyph["ofs_y"] + glyph["box_h"],
                                         host["line_height"] - host["base_line"])
                    self.assertGreaterEqual(glyph["ofs_y"], -host["base_line"])


if __name__ == "__main__":
    unittest.main()
