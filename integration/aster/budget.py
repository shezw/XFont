#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Replay offline 720p H5 under pressure and optionally compare the same-budget host."""
import argparse
import csv
import os
from pathlib import Path
import re
import sys
import tempfile

from cache_compare import rows
from samples import frame


BUDGET = 16 * 1024 * 1024


def jpeg_limit(value):
    if value == "default":
        return None
    if not value.isdecimal() or not 1 <= int(value) <= 8192:
        raise argparse.ArgumentTypeError("choose 'default' or a dimension between 1 and 8192")
    return int(value)


def render(host, app, target, replay, env, reserved):
    pixels, log = frame(host, app, target, (1280, 720), replay, budget="16", env=env,
                        offline=True, reserved=reserved)
    stats = {k: int(v) for k, v in re.findall(r"\b([a-z_]+)=(\d+)", log)}
    if stats.get("reserved") != reserved or stats.get("frames") != (12 if replay else 1):
        raise RuntimeError(f"{target.name} used the wrong reserve or frame count")
    if stats["heap_peak"] > BUDGET-reserved or stats["closed_blocks"] != 1 or \
            stats["closed_live"] != stats["instance_bytes"]:
        raise RuntimeError(f"{target.name} exceeded the budget or retained memory")
    return pixels, log, stats


def glyphs(log, name):
    runs = re.findall(r"xf-run (\d+) (\d+)", log)
    # Evicting a mask can change how often we see it. Compare the set of
    # (font, glyph, size, bold, width, height) records within each scene.
    masks = set(re.findall(r"xf-glyph (\d+) (\d+) (\d+) (\d+) (\d+) (\d+)", log))
    if ("xf-missing " in log or not runs or not masks or
            any(int(n) for _, n in runs) or any(m[1] == "0" for m in masks)):
        raise RuntimeError(f"{name} missing glyphs or missing audit output")
    return masks


def test(host, corpus, work, jpeg, audit, control=None, reserved=0):
    # The setting applies only to the spawned headless host. Aster can decode
    # a larger local JPEG on demand once the painted size is known.
    env = os.environ.copy()
    if jpeg is None:
        env.pop("ASTER_IMAGE_INITIAL_MAX_DIM", None)
    else:
        env["ASTER_IMAGE_INITIAL_MAX_DIM"] = str(jpeg)
    writer = csv.writer(sys.stdout, lineterminator="\n")
    columns = ["scene", "heap_peak", "external_target", "closed_live", "different_bytes"]
    if audit:
        columns.append("distinct_masks")
    if control:
        columns += ["control_peak", "control_different_bytes"]
    if reserved:
        columns += ["reserved", "remaining"]
    writer.writerow(columns)
    cases = [k for k, row in rows(corpus, "results.csv").items() if row["viewport"] == "1280x720"]
    if not cases:
        raise ValueError("No 720p scenes in the compact sample corpus")
    for key in cases:
        app, page = key.rsplit("-", 1)
        replay = [] if page == "home" else ["--timed-replay", (corpus/(key+".ainp")).resolve(strict=True)]
        expected = (corpus/(key+"-xfont.argb")).read_bytes()
        actual, log, stats = render(host, corpus/"apps"/app, work/key, replay, env, reserved)
        extra = []
        if audit:
            seen = glyphs(log, key)
            reference = glyphs((corpus/(key+"-xfont.log")).read_text(), key+"-reference")
            if seen != reference:
                raise RuntimeError(f"{key} lost {len(reference-seen)} masks, added {len(seen-reference)}")
            extra.append(len(seen))
        if control:
            base, native_log, original = render(control, corpus/"apps"/app, work/(key+"-control"), replay, env, reserved)
            if "xf-run " in native_log or "xf-glyph " in native_log:
                raise RuntimeError(f"{key} control emitted XFont traces")
            if base != actual:
                count = sum(a != b for a, b in zip(base, actual))
                raise RuntimeError(f"{key} differs from same-budget control in {count} channel bytes")
            extra += [original["heap_peak"], 0]
        if reserved:
            extra += [reserved, BUDGET-reserved-stats["heap_peak"]]
        if len(expected) != len(actual):
            raise ValueError(f"{key} reference frame length differs")
        # JPEG decode size and compositor fallbacks can both change pixels.
        # Keep this measurement separate from the same-budget comparison.
        delta = 0 if actual == expected else sum(a != b for a, b in zip(actual, expected))
        writer.writerow([key, stats["heap_peak"], stats["external_target"], stats["closed_live"], delta, *extra])


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("host", type=Path, help="deterministic driver from drivers.py")
    ap.add_argument("corpus", type=Path, help="output of samples.py --compact")
    ap.add_argument("--jpeg", type=jpeg_limit, default=25,
                    help="initial local JPEG dimension in pixels, or 'default' to use the host policy")
    ap.add_argument("--reserved", type=int, default=0, help="bytes to reserve within the 16 MiB instance limit")
    ap.add_argument("--audit", action="store_true", help="compare XFONT_AUDIT glyph records against the corpus")
    ap.add_argument("--control", type=Path, help="also require exact pixel equality at the same budget and JPEG size")
    args = ap.parse_args()
    if not 0 <= args.reserved < BUDGET:
        ap.error("reserve must be non-negative and less than 16 MiB")
    if args.control and args.host.samefile(args.control):
        ap.error("pass distinct drivers")
    with tempfile.TemporaryDirectory(prefix="xf-budget-") as temp:
        test(args.host.resolve(), args.corpus.resolve(), Path(temp), args.jpeg, args.audit,
             args.control.resolve() if args.control else None, args.reserved)
