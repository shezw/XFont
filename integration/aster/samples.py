#!/usr/bin/env python3
"""Headless differential test for XFont and Aster. Inputs are never modified."""
import argparse
import csv
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile

from assets import font_bytes, prepare

SYMBOLS = {"coffee-machine":"−", "effects-showcase":"←→"}
# Coordinates are CSS pixels at 1x. Each interaction starts from a fresh process.
TABS = {
    "coffee-machine": [("craft", 500,32), ("profiles",607,32), ("beans",708,32), ("care",820,32)],
    "chinese-kiosk": [("menu", 500,32), ("combos",607,32), ("cart",708,32), ("member",820,32)],
    "music-player": [("library",120,260), ("saved",200,260)],
}


def click(path, x, y):
    records = bytearray()
    for kind, buttons in [(0, 1), (2, 0)]:
        event = bytearray(156)
        struct.pack_into("<4sIIIQQIIi", event, 0, b"AIN1", len(event), kind, 0, 0, 91, 0, buttons, 0)
        struct.pack_into("<fffff", event, 44, x, y, 0, 0, 0.5 if buttons else 0)
        records.extend(event)
    path.write_bytes(records)
    return ["--timed-replay", str(path)]


def frame(binary, app, output, dims, replay, *, budget=None, env=None, offline=False, reserved=0):
    if budget is None:
        budget = "8" if dims == (240, 280) else "unlimited"
    target = output.with_suffix(".argb")
    cmd = [binary, "--app", app, "--backend", "roman", "--headless", "--frames", "12" if replay else "1",
           "--budget-mib", budget, "--viewport", "%dx%d" % dims, "--dump", target, *replay]
    if offline:
        cmd.append("--deny-network")
    if reserved:
        cmd.extend(["--reserved", str(reserved)])
    proc = subprocess.run(cmd, cwd=output.parent, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace", timeout=40)
    log = proc.stdout
    output.with_suffix(".log").write_text(log)
    if proc.returncode or "status=ok exceptions=0" not in log:
        raise RuntimeError(f"{output.name} failed ({proc.returncode}): {log[-350:]}")
    data = target.read_bytes()
    if len(data) != dims[0]*dims[1]*4:
        raise RuntimeError(f"Bad frame size at {output}")
    return data, log


def suite(args, stage):
    for name in [*TABS, "effects-showcase"]:
        variants = ["react", "vue"] if name in TABS else [""]
        if name == "music-player":
            variants.append("react-hd")
        for variant in variants:
            stem = name + ("-"+variant if variant else "")
            app = args.apps/name
            if variant:
                app = app/"dist"/variant
            dims = (1280,720)
            if name == "music-player":
                dims = (1920,1080) if variant == "react-hd" else (240,280)
            symbols = SYMBOLS.get(name,"")
            baseline = prepare(app, stage/stem, args.fonts, symbols=symbols) if symbols else app
            live = baseline
            if args.compact:
                live = prepare(app,args.out/"apps"/stem,args.fonts,compact=True,symbols=symbols)
                args.sizes.append([stem,font_bytes(app),font_bytes(baseline),font_bytes(live)])
                print(stem, "font bytes", font_bytes(baseline), "->", font_bytes(live))
            steps = [("home",0,0)]
            if variant in ("react","vue"):
                steps += TABS[name]
            for page, x, y in steps:
                key = stem+"-"+page
                replay = click(args.out/(key+".ainp"), x, y) if x else []
                base, base_log = frame(args.control, baseline, args.out/(key+"-control"), dims, replay)
                actual, log = frame(args.xfont, live, args.out/(key+"-xfont"), dims, replay)
                runs = re.findall(r"xf-run (\d+) (\d+)", log)
                masks = re.findall(r"xf-glyph (\d+) (\d+) (\d+) (\d+) (\d+) (\d+)", log)
                missing = re.findall(r"xf-missing (U\+[0-9A-F]+)", log)
                if missing or not runs or not masks or any(int(n) for _,n in runs) or any(int(g[1])==0 for g in masks):
                    raise RuntimeError(f"{key}: empty trace or missing glyph {missing}")
                if x and len(runs) <= home_runs:
                    raise RuntimeError(f"{key}: no new text after tap")
                if not x:
                    home_runs = len(runs)
                if base != actual:
                    diff = sum(a != b for a,b in zip(base,actual))
                    raise RuntimeError(f"{key}: {diff} different channel bytes")
                def peak(report):
                    return int(re.search(r"heap_peak=(\d+)",report).group(1))
                args.peaks.append([key,peak(base_log),peak(log),peak(base_log)-peak(log)])
                if shutil.which("ffmpeg"):
                    subprocess.run(["ffmpeg","-v","error","-y","-f","rawvideo","-pix_fmt","bgra",
                                    "-s","%dx%d" % dims,"-i",args.out/(key+"-xfont.argb"),
                                    "-frames:v","1",args.out/(key+".png")],check=True)
                print(f"{key}: {len(runs)} runs, {len(masks)} masks, identical",flush=True)
                yield [key,"%dx%d" % dims,len(runs),len(masks),0,0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ["apps","control","xfont","fonts","out"]:
        parser.add_argument("--"+flag, type=lambda name:Path(name).resolve(), required=True)
    parser.add_argument("--compact", action="store_true", help="compare full fonts with subsets and keep deployable copies in OUT/apps")
    args = parser.parse_args()
    args.sizes = []
    args.peaks = []
    if args.control.samefile(args.xfont):
        parser.error("provide separate control and XFont binaries")
    args.out.mkdir(exist_ok=True,parents=True)
    with tempfile.TemporaryDirectory(dir=args.out) as temp:
        rows = list(suite(args,Path(temp)))
    with (args.out/"results.csv").open("w",newline="") as f:
        w = csv.writer(f,lineterminator="\n")
        w.writerow(["scene","viewport","shaped_runs","raster_calls","missing","different_bytes"])
        w.writerows(rows)
    with (args.out/"heap.csv").open("w",newline="") as f:
        w = csv.writer(f,lineterminator="\n")
        w.writerow(["scene","control_heap_peak","xfont_heap_peak","bytes_saved"])
        w.writerows(args.peaks)
    if args.sizes:
        with (args.out/"sizes.csv").open("w",newline="") as f:
            w = csv.writer(f,lineterminator="\n")
            w.writerow(["app","original_bytes","with_fallback_bytes","compact_bytes"])
            w.writerows(args.sizes)


if __name__=="__main__":
    main()
