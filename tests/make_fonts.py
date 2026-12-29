#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Generate small synthetic, redistributable font fixtures. Requires fontTools."""
import argparse
from pathlib import Path

from fontTools.feaLib.builder import addOpenTypeFeaturesFromString
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont, TTCollection
from fontTools.designspaceLib import DesignSpaceDocument
from fontTools.varLib import build as build_variable
from color_fonts import make_color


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
            feature smcp { sub e by eacute; } smcp;
            feature rlig {
                sub woman joiner laptop by technologist;
                sub regionC regionN by flag;
            } rlig;
        """)
    b.font.recalcTimestamp = False
    b.font["head"].created = b.font["head"].modified = 3800000000
    b.save(path)


def make_variable(directory):
    doc = DesignSpaceDocument()
    axes = [("Weight", "wght", 100, 400, 900), ("Width", "wdth", 75, 100, 125),
            ("Optical", "opsz", 8, 12, 72)]
    default = {}
    for name, tag, lo, mid, hi in axes:
        default[name] = mid
        doc.addAxisDescriptor(name=name, tag=tag, minimum=lo, default=mid, maximum=hi)
    for i, (axis, value, size, advance, height) in enumerate([
        ("Weight", 400, 200, 500, 500), ("Weight", 100, 80, 400, 500),
        ("Weight", 900, 400, 700, 500), ("Width", 75, 120, 300, 500),
        ("Width", 125, 270, 750, 500), ("Optical", 8, 200, 500, 350),
        ("Optical", 72, 200, 500, 750)
    ]):
        f = TTFont(directory/"base.ttf", recalcTimestamp=False)
        for table in f["cmap"].tables:
            if table.isUnicode():
                table.cmap[ord("0")] = "e"
                table.cmap[ord("x")] = "e"
        f["glyf"]["e"] = box(0, 0, size, height)
        f["hmtx"].metrics["e"] = (advance, 0)
        master = doc.addSourceDescriptor(name="master"+str(i), location={**default, axis:value},
                                         familyName="XFVariable", styleName="Master"+str(i))
        master.font = f
    vf, _, _ = build_variable(doc)
    vf.recalcTimestamp = False
    vf.save(directory/"variable.ttf")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--latin", type=Path, help="Also compress a Noto Sans TTF with Brotli")
    args = parser.parse_args()
    directory = args.directory
    directory.mkdir(parents=True, exist_ok=True)
    make(directory/"base.ttf", False)
    make(directory/"full.ttf", True)
    make_variable(directory)
    make_color(directory, box)
    collection=TTCollection()
    collection.fonts=[TTFont(directory/name, recalcTimestamp=False) for name in ("base.ttf","full.ttf")]
    collection.save(directory/"pair.ttc")
    collection.close()
    if args.latin:
        with TTFont(args.latin, recalcTimestamp=False) as font:
            font.flavor = "woff2"
            font.save(directory/"latin.woff2")
