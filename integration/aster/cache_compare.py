#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Compare two samples.py runs. Verify scene identities and all rendered bytes."""
import argparse
import csv
import sys
from pathlib import Path


def rows(root, file):
    with (root/file).open(encoding="utf8") as source:
        data = list(csv.DictReader(source))
    result = {row["scene"]: row for row in data}
    if not result or len(result)!=len(data):
        raise ValueError(f"Missing or duplicate scenes in {root/file}")
    return result


def compare(before, after):
    a, b = (rows(root,"results.csv") for root in (before,after))
    x, y = (rows(root,"heap.csv") for root in (before,after))
    if not (a.keys()==b.keys()==x.keys()==y.keys()):
        raise ValueError("Inconsistent scene sets")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["scene","before_runs","after_runs","before_rasters","after_rasters",
                     "before_heap_peak","after_heap_peak","missing","different_bytes"])
    for key, previous in a.items():
        current = b[key]
        if current["viewport"]!=previous["viewport"] or any(
            int(row[field]) for row in (previous,current) for field in ("missing","different_bytes")
        ):
            raise ValueError(f"Scene mismatch or missing glyphs in {key}")
        name = key+"-xfont.argb"
        p, q = (root/name for root in (before,after))
        width, height = map(int,current["viewport"].split("x"))
        if p.stat().st_size!=width*height*4 or p.read_bytes()!=q.read_bytes():
            raise ValueError(f"Pixel difference in {key}")
        writer.writerow([key,previous["shaped_runs"],current["shaped_runs"],previous["raster_calls"],
                         current["raster_calls"],x[key]["xfont_heap_peak"],y[key]["xfont_heap_peak"],0,0])


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before",type=Path)
    parser.add_argument("after",type=Path)
    args=parser.parse_args()
    compare(args.before,args.after)
