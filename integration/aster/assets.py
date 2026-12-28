#!/usr/bin/env python3
"""Prepare an independent copy of an Aster app. No changes to H5, JS or CSS."""
import argparse
import html
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

CJK = "NotoSansCJKsc-Regular.otf"
LATIN = "NotoSans-Regular.ttf"
LICENSES = {CJK:"noto-cjk-LICENSE.txt", LATIN:"noto-fonts-LICENSE.txt"}
SOURCE = {".html",".htm",".js",".mjs",".css",".json",".txt",".svg"}
ESCAPE = re.compile(r"\\(?:u\{([\da-fA-F]{1,6})\}|u([\da-fA-F]{4})|x([\da-fA-F]{2}))")
PAIR = re.compile(r"\\u([dD][89aAbB][\da-fA-F]{2})\\u([dD][c-fC-F][\da-fA-F]{2})")
CSS = re.compile(r"\\([\da-fA-F]{1,6})\s?")


def points(text):
    # Keep both literals and decoded strings. A conservative set is intentional.
    yield from map(ord, text)
    yield from map(ord, html.unescape(text))
    for hi,lo in PAIR.findall(text):
        yield 0x10000 + ((int(hi,16)-0xd800)<<10) + int(lo,16)-0xdc00
    for m in ESCAPE.finditer(text):
        yield int(m.group(m.lastindex),16)
    for escape in CSS.findall(text):
        yield int(escape,16)


def repertoire(app, extra):
    chars = set(range(32,127))
    chars.update((0xa0, 0x2026, 0xfffd))
    for path in app.rglob("*"):
        if path.is_file() and path.suffix.lower() in SOURCE and not path.name.endswith("LICENSE.txt"):
            chars.update(points(path.read_text(encoding="utf-8")))
    for path in extra:
        chars.update(points(path.read_text(encoding="utf-8")))
    return sorted(n for n in chars if 32<=n<=0x10ffff and not 0xd800<=n<=0xdfff)


def subset(src, dst, options):
    # Preserve layout features and attribution. Only swap a successful, nonempty output.
    with tempfile.TemporaryDirectory(dir=dst.parent) as tmp:
        result = Path(tmp)/dst.name
        subprocess.run(["hb-subset",src,*options,"--layout-features=*","--name-IDs=*",
                        "--output-file="+str(result)],check=True)
        if result.stat().st_size == 0:
            raise RuntimeError(f"Empty subset: {src}")
        result.replace(dst)


def font_bytes(app):
    return sum(f.stat().st_size for f in app.rglob("*") if f.suffix.lower() in {".ttf",".otf",".woff",".woff2"})


def prepare(app, dest, fonts, *, compact=False, symbols="", extra=()):
    app, dest = app.resolve(), dest.resolve()
    if dest == app or app in dest.parents or dest.exists():
        raise ValueError("Choose a new destination outside the input tree")
    if symbols and (app/CJK).exists():
        raise ValueError("A CJK resource is already present, do not replace it with a symbol face")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        stage = Path(tmp)/"app"
        shutil.copytree(app,stage)
        if compact:
            coverage = Path(tmp)/"coverage.txt"
            coverage.write_text("\n".join(f"{n:04X}" for n in repertoire(app,extra))+"\n")
            for face in LICENSES:
                if (app/face).is_file():
                    subset(app/face,stage/face,["--unicodes-file="+str(coverage)])
        if symbols:
            if not (app/LATIN).exists():
                # Aster disables its built-in Latin subset when registering a resource face.
                subset(fonts/LATIN,stage/LATIN,["--unicodes=0020-007E,00A0,00B1,00B7,00D7,00F7,2014,2022,2026"])
            subset(fonts/CJK,stage/CJK,["--unicodes="+",".join(f"{ord(c):04X}" for c in sorted(set(symbols)))])
            for symbol in sorted(set(symbols)):
                shaped = json.loads(subprocess.check_output(["hb-shape",stage/CJK,"--no-glyph-names",
                    "--output-format=json","--text="+symbol]))
                if not shaped or any(g["g"]==0 for g in shaped):
                    raise ValueError(f"Missing fallback U+{ord(symbol):04X}")
        for face,license_name in LICENSES.items():
            if (stage/face).is_file() and not (stage/license_name).exists():
                shutil.copyfile(fonts/license_name,stage/license_name)
        stage.rename(dest)
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app",type=Path)
    parser.add_argument("dest",type=Path)
    parser.add_argument("--fonts",required=True,type=Path)
    parser.add_argument("--symbols",default="",help="explicit symbol fallback from Noto Sans CJK SC")
    parser.add_argument("--compact",action="store_true",help="subset bundled Noto Sans faces for a closed corpus")
    parser.add_argument("--extra",action="append",default=[],type=Path,help="include strings from an additional UTF-8 file")
    args = parser.parse_args()
    prepare(args.app,args.dest,args.fonts,compact=args.compact,symbols=args.symbols,extra=args.extra)
    print(f"{args.dest}: font assets {font_bytes(args.app)} -> {font_bytes(args.dest)} B")
