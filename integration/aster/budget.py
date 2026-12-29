#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Measure offline 720p H5 memory pressure. Use release.py for exact pixel parity."""
import argparse
import csv
import os
from pathlib import Path
import re
import sys
import tempfile

from cache_compare import rows
from samples import frame


def test(host, corpus, work, jpeg, audit):
    # The setting applies only to the spawned headless host. Aster can decode
    # a larger local JPEG on demand once the painted size is known.
    env = dict(os.environ, ASTER_IMAGE_INITIAL_MAX_DIM=str(jpeg))
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["scene", "heap_peak", "external_target", "closed_live", "different_bytes"])
    cases = [k for k, row in rows(corpus, "results.csv").items() if row["viewport"] == "1280x720"]
    if not cases:
        raise ValueError("No 720p scenes in the compact sample corpus")
    for key in cases:
        app, page = key.rsplit("-", 1)
        replay = [] if page == "home" else ["--timed-replay", (corpus/(key+".ainp")).resolve(strict=True)]
        expected = (corpus/(key+"-xfont.argb")).read_bytes()
        actual, log = frame(host, corpus/"apps"/app, work/key, (1280, 720), replay,
                            budget="16", env=env, offline=True)
        stats = {k:int(v) for k,v in re.findall(r"\b([a-z_]+)=(\d+)", log)}
        if stats["heap_peak"] > 16*1024*1024 or stats["closed_blocks"] != 1 or \
                stats["closed_live"] != stats["instance_bytes"]:
            raise RuntimeError(f"{key} exceeded the budget or retained memory")
        if audit:
            runs = re.findall(r"xf-run (\d+) (\d+)", log)
            ids = re.findall(r"xf-glyph \d+ (\d+)", log)
            if not runs or not ids or any(int(missing) for _,missing in runs) or "0" in ids:
                raise RuntimeError(f"{key} missing glyphs or missing audit output")
        if len(expected) != len(actual):
            raise ValueError(f"{key} reference frame length differs")
        # JPEG decode size and compositor fallbacks can both change pixels.
        # Publish the actual difference, never mark this as a parity run.
        delta = 0 if actual == expected else sum(a != b for a,b in zip(actual,expected))
        writer.writerow([key, stats["heap_peak"], stats["external_target"], stats["closed_live"], delta])


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("host", type=Path, help="deterministic driver from drivers.py")
    ap.add_argument("corpus", type=Path, help="output of samples.py --compact")
    ap.add_argument("--jpeg", type=int, default=25, help="initial local JPEG dimension in pixels")
    ap.add_argument("--audit", action="store_true", help="require XFONT_AUDIT traces and zero missing glyphs")
    args = ap.parse_args()
    if not 1 <= args.jpeg <= 8192:
        ap.error("--jpeg must be between 1 and 8192")
    with tempfile.TemporaryDirectory(prefix="xf-budget-") as temp:
        test(args.host.resolve(),args.corpus.resolve(),Path(temp),args.jpeg,args.audit)
