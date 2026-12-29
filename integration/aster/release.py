#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Replay an audited compact corpus on two hosts without font tracing."""
import argparse
import csv
from pathlib import Path
import re
import sys
import tempfile

from cache_compare import rows
from samples import frame


def replay(control, release, corpus, work):
    table = rows(corpus, "results.csv")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["scene", "control_peak", "release_peak", "peak_delta",
                     "control_live", "release_live", "live_delta", "different_bytes"])
    for key, row in table.items():
        stem, page = key.rsplit("-", 1)
        app = corpus/"apps"/stem
        width, height = map(int, row["viewport"].split("x"))
        if (int(row["missing"]) or int(row["different_bytes"]) or
                not int(row["shaped_runs"]) or not int(row["raster_calls"])):
            raise ValueError(f"{key} did not pass the traced comparison")
        events = [] if page == "home" else ["--timed-replay", str((corpus/(key+".ainp")).resolve(strict=True))]
        expected = (corpus/(key+"-xfont.argb")).read_bytes()
        memory = []
        for name, binary in (("control", control), ("release", release)):
            data, log = frame(binary, app, work/(key+"-"+name), (width, height), events)
            if "xf-run " in log or "xf-glyph " in log:
                raise ValueError(f"{name} must be built without XFONT_AUDIT")
            if data != expected:
                raise ValueError(f"{key} {name} pixels differ from the audited image")
            m = {k: int(v) for k, v in re.findall(r"\b([a-z_]+)=(\d+)", log)}
            if m["closed_live"] != m["instance_bytes"] or m["closed_blocks"] != 1:
                raise ValueError(f"{key} {name} retained memory after closing the document")
            memory.append((m["heap_peak"], m["heap_live"]))
        (pa, la), (pb, lb) = memory
        writer.writerow([key, pa, pb, pb-pa, la, lb, lb-la, 0])


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("control", type=Path)
    ap.add_argument("release", type=Path)
    ap.add_argument("corpus", type=Path, help="output of samples.py --compact")
    ap.add_argument("--out", type=Path, help="keep frames and logs")
    args = ap.parse_args()
    if args.control.samefile(args.release):
        ap.error("pass distinct builds")
    with tempfile.TemporaryDirectory(prefix="xf-release-") as temp:
        work = (args.out or Path(temp)).resolve()
        work.mkdir(parents=True, exist_ok=True)
        replay(args.control.resolve(), args.release.resolve(), args.corpus.resolve(), work)
