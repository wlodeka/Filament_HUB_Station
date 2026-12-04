"""Generate the Edition's Polish resources from FHS_TRANSLATION_EN_PL.json."""

import html
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FORMAT = re.compile(r"%(?:%|[-+ #0]*\d*(?:\.\d+)?(?:hh|ll|[hlzjt])?[a-zA-Z])|\$\{[^}]*\}")


def literal(text):
    return json.dumps(text, ensure_ascii=False)


def generate():
    catalog = json.loads((ROOT / "FHS_TRANSLATION_EN_PL.json").read_text(encoding="utf-8"))
    rows = catalog["entries"]
    ids, literals, web = [], {}, {}
    for key, entry in rows.items():
        en, pl = entry["en"], entry["pl"]
        if not pl.strip():
            raise ValueError(f"Missing translation: {key}")
        if FORMAT.findall(en) != FORMAT.findall(pl):
            raise ValueError(f"Changed placeholders: {key}")
        if key.startswith("STR_"):
            ids.append(f"    case {key}: return {literal(pl)};")
        else:
            literals.setdefault(en, pl)
            if key.startswith("src/web/") or key.startswith(("src/services/u1_", "src/services/edition_spools")):
                web.setdefault(html.unescape(en), html.unescape(pl))

    target = ROOT / "src"
    (target / "edition_polish_ids.inc").write_text("\n".join(ids) + "\n", encoding="utf-8")
    (target / "edition_polish_literals.inc").write_text("".join(
        f"  {{{literal(en)}, {literal(pl)}}},\n"
        for en, pl in sorted(literals.items(), key=lambda item: item[0].encode("utf-8"))
        if en != pl
    ), encoding="utf-8")
    js = (ROOT / "tools" / "edition_polish_web.js").read_text(encoding="utf-8")
    table = {en: pl for en, pl in web.items() if en != pl}
    output = js.replace("FHS_POLISH_TABLE", json.dumps(table, ensure_ascii=False, separators=(",", ":")))
    (target / "web" / "edition_polish_web.inc").write_text(
        'R"fhs_locale(' + output + ')fhs_locale"\n', encoding="utf-8")
    print(f"{len(rows)} complete entries, {len(ids)} string IDs, {len(table)} browser translations")


if __name__ == "__main__":
    generate()
