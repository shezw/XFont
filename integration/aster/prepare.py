#!/usr/bin/env python3
# XFont | integration/aster/prepare.py | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Prepare a private Aster source tree for the optional browser integration."""
import argparse
import shutil
import subprocess
import tempfile
from pathlib import Path


def prepare(src, dest, *, keep_canvas_tests=False):
    src, dest = src.resolve(), dest.resolve()
    if not (src / "src/text/layout.c").is_file():
        raise ValueError("Pass the Aster checkout as the first argument")
    if dest.exists() or src in dest.parents:
        raise ValueError("Choose a new build directory outside the Aster source tree")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        out = Path(tmp) / "source"
        out.mkdir()
        for name in ("cmake", "host", "include", "licenses", "platform", "runtime",
                     "src", "tests", "tools", "examples", "Playground/Cairo/tools"):
            shutil.copytree(src/name, out/name, ignore=shutil.ignore_patterns("__pycache__", "aster_cache"))
        for name in ("CMakeLists.txt", "LICENSE", "README.md"):
            shutil.copy2(src/name, out/name)
        extras = Path(__file__).resolve().with_name("overlay")
        if extras.is_dir():
            for h in sorted(extras.rglob("*.h")):
                target = out / h.relative_to(extras)
                if target.exists():
                    raise ValueError(f"Upstream already provides {target.name}")
                shutil.copyfile(h, target)
        for patch in sorted(Path(__file__).resolve().with_name("patches").glob("*.patch")):
            if keep_canvas_tests and patch.name == "canvas-events.patch":
                continue
            subprocess.run(["patch", "-p1", "-F0", "-i", str(patch)], cwd=out, check=True,
                           stdin=subprocess.DEVNULL)
        out.rename(dest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("aster", type=Path)
    parser.add_argument("dest", type=Path)
    parser.add_argument("--keep-canvas-tests", action="store_true",
                        help="keep Aster's original repeated-eval Canvas loops for testing the script engine")
    args = parser.parse_args()
    prepare(args.aster, args.dest, keep_canvas_tests=args.keep_canvas_tests)
