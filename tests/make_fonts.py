#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Generate small synthetic, redistributable font fixtures. Requires fontTools."""
import argparse
from pathlib import Path

from fontTools.feaLib.builder import addOpenTypeFeaturesFromString
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont


def box(x, y, width, height):
    pen = TTGlyphPen(None)
    if width:
        pen.moveTo((x, y))
        pen.lineTo((x, y+height))
        pen.lineTo((x+width, y+height))
        pen.lineTo((x+width, y))
        pen.closePath()
    return pen.glyph()


def make(path, full):
    family = "XF"+path.stem.capitalize()
    b = FontBuilder(1000, isTTF=True)
    mapping = {32: "space", 0x65: "e", 0x2764: "heart", 0x1f469: "woman",
               0x1f4bb: "laptop", 0x1f1e8: "regionC", 0x1f1f3: "regionN",
               0x200d: "joiner"}
    uvs = []
    if full:
        # Map é but deliberately omit the separate combining acute accent.
        mapping[0xe9] = "eacute"
        uvs = [(0x2764, 0xfe0f, "variant")]
    names = [".notdef"] + list(mapping.values())
    if full:
        names += ["variant", "technologist", "flag"]
    b.setupGlyphOrder(names)
    b.setupCharacterMap(mapping, uvs=uvs)
    b.setupGlyf({n: box(0, 0, 0 if n in ("space", "joiner") else 100+i*25,
                        100+i*45) for i, n in enumerate(names)})
    b.setupHorizontalMetrics({n: (0 if n=="joiner" else 600, 0) for n in names})
    b.setupHorizontalHeader(ascent=800, descent=-200)
    b.setupNameTable({"familyName": family, "styleName": "Regular", "fullName": family,
                      "psName": family+"-Regular"})
    b.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200)
    b.setupPost()
    b.setupMaxp()
    if full:
        addOpenTypeFeaturesFromString(b.font, """
            feature rlig {
                sub woman joiner laptop by technologist;
                sub regionC regionN by flag;
            } rlig;
        """)
    b.font.recalcTimestamp = False
    b.font["head"].created = b.font["head"].modified = 3800000000
    b.save(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--latin", type=Path, help="Also compress a Noto Sans TTF with Brotli")
    args = parser.parse_args()
    directory = args.directory
    directory.mkdir(parents=True, exist_ok=True)
    make(directory/"base.ttf", False)
    make(directory/"full.ttf", True)
    if args.latin:
        with TTFont(args.latin, recalcTimestamp=False) as font:
            font.flavor = "woff2"
            font.save(directory/"latin.woff2")
